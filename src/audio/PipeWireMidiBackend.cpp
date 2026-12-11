#if defined(__linux__) && defined(DSE_HAS_PIPEWIRE) && DSE_HAS_PIPEWIRE

#include "PipeWireMidiBackend.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <unordered_map>

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wc99-extensions"
#pragma clang diagnostic ignored "-Wc99-designator"
#pragma clang diagnostic ignored "-Wgnu-statement-expression"
#pragma clang diagnostic ignored "-Wgnu-zero-variadic-macro-arguments"
#pragma clang diagnostic ignored "-Wunused-parameter"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#endif

#include <pipewire/filter.h>
#include <pipewire/keys.h>
#include <pipewire/pipewire.h>
#include <pipewire/thread-loop.h>
#include <spa/control/control.h>
#include <spa/control/ump-utils.h>
#include <spa/param/format-utils.h>
#include <spa/param/format.h>
#include <spa/pod/builder.h>
#include <spa/pod/iter.h>
#include <spa/utils/result.h>

#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace ds::audio {

namespace {

std::once_flag g_pwInitOnce;

struct ThreadLoopLock {
    pw_thread_loop* loop{nullptr};
    explicit ThreadLoopLock(pw_thread_loop* l) : loop(l) {
        if (loop) pw_thread_loop_lock(loop);
    }
    ~ThreadLoopLock() {
        if (loop) pw_thread_loop_unlock(loop);
    }
    ThreadLoopLock(const ThreadLoopLock&) = delete;
    ThreadLoopLock& operator=(const ThreadLoopLock&) = delete;
};

bool containsAsciiCaseInsensitive(const char* haystack, const char* needle) {
    if (!haystack || !needle) return false;
    const size_t hlen = std::strlen(haystack);
    const size_t nlen = std::strlen(needle);
    if (nlen == 0) return true;
    if (hlen < nlen) return false;
    for (size_t i = 0; i <= hlen - nlen; ++i) {
        bool match = true;
        for (size_t j = 0; j < nlen; ++j) {
            if (std::tolower(static_cast<unsigned char>(haystack[i + j])) !=
                std::tolower(static_cast<unsigned char>(needle[j]))) {
                match = false;
                break;
            }
        }
        if (match) return true;
    }
    return false;
}

const char* dictLookup(const spa_dict* dict, const char* key) {
    return dict ? spa_dict_lookup(dict, key) : nullptr;
}

struct NodeMeta {
    std::string name;
    std::string description;
    std::string mediaClass;
};

struct RawPortMeta {
    uint32_t portId{0};
    uint32_t nodeId{0};
    std::string direction;
    std::string portName;
    std::string portAlias;
    bool isMidi{false};
};

struct FilterPortData {
    // Reserved for per-port pw_filter user data allocation
    uint32_t reserved{0};
};

} // namespace

struct PipeWireMidiBackend::Impl {
    RawMidiCallback callback{nullptr};
    void* userData{nullptr};
    std::atomic<bool> captureEnabled{false};
    std::atomic<bool> available{false};

    pw_thread_loop* loop{nullptr};
    pw_context* context{nullptr};
    pw_core* core{nullptr};
    spa_hook coreListener{};

    pw_registry* registry{nullptr};
    spa_hook registryListener{};

    pw_filter* filter{nullptr};
    spa_hook filterListener{};
    void* midiInPort{nullptr};

    pw_proxy* activeLinkProxy{nullptr};

    int pendingSyncSeq{0};
    int lastDoneSeq{0};
    bool waitingSync{false};

    mutable std::mutex catalogMutex;
    std::unordered_map<uint32_t, NodeMeta> nodes;
    std::unordered_map<uint32_t, RawPortMeta> ports;

    static void onCoreDone(void* data, uint32_t id, int seq) {
        auto* self = static_cast<Impl*>(data);
        if (id == PW_ID_CORE) {
            self->lastDoneSeq = seq;
            if (self->waitingSync && seq == self->pendingSyncSeq && self->loop) {
                pw_thread_loop_signal(self->loop, false);
            }
        }
    }

    static void onCoreError(void* data, uint32_t id, int seq, int res, const char* message) {
        auto* self = static_cast<Impl*>(data);
        (void)seq;
        if (id == PW_ID_CORE) {
            std::fprintf(stderr, "[PipeWireMidi] core error %d (%s): %s\n",
                         res, spa_strerror(res), message ? message : "");
            if (self->waitingSync && self->loop) {
                pw_thread_loop_signal(self->loop, false);
            }
        }
    }

    static void onRegistryGlobal(void* data,
                                 uint32_t id,
                                 uint32_t /*permissions*/,
                                 const char* type,
                                 uint32_t /*version*/,
                                 const spa_dict* props) {
        auto* self = static_cast<Impl*>(data);
        if (!type || !props) return;

        if (std::strcmp(type, PW_TYPE_INTERFACE_Node) == 0) {
            NodeMeta meta;
            if (const char* s = dictLookup(props, PW_KEY_NODE_NAME)) meta.name = s;
            if (const char* s = dictLookup(props, PW_KEY_NODE_DESCRIPTION)) meta.description = s;
            if (const char* s = dictLookup(props, PW_KEY_MEDIA_CLASS)) meta.mediaClass = s;
            std::lock_guard lk(self->catalogMutex);
            self->nodes[id] = std::move(meta);
        } else if (std::strcmp(type, PW_TYPE_INTERFACE_Port) == 0) {
            const char* nodeStr = dictLookup(props, PW_KEY_NODE_ID);
            const char* dirStr = dictLookup(props, PW_KEY_PORT_DIRECTION);
            const char* dspFmt = dictLookup(props, PW_KEY_FORMAT_DSP);
            if (!nodeStr || !dirStr) return;

            const bool midiFmt = containsAsciiCaseInsensitive(dspFmt, "midi") ||
                                 containsAsciiCaseInsensitive(dspFmt, "ump");
            RawPortMeta meta;
            meta.portId = id;
            meta.nodeId = static_cast<uint32_t>(std::strtoul(nodeStr, nullptr, 10));
            meta.direction = dirStr;
            if (const char* s = dictLookup(props, PW_KEY_PORT_NAME)) meta.portName = s;
            if (const char* s = dictLookup(props, PW_KEY_PORT_ALIAS)) meta.portAlias = s;
            meta.isMidi = midiFmt;

            std::lock_guard lk(self->catalogMutex);
            self->ports[id] = std::move(meta);
        }
    }

    static void onRegistryGlobalRemove(void* data, uint32_t id) {
        auto* self = static_cast<Impl*>(data);
        std::lock_guard lk(self->catalogMutex);
        self->nodes.erase(id);
        self->ports.erase(id);
    }

    static void onFilterProcess(void* data, spa_io_position* /*position*/) {
        auto* self = static_cast<Impl*>(data);
        if (!self || !self->midiInPort) return;

        pw_buffer* buf = pw_filter_dequeue_buffer(self->midiInPort);
        if (!buf) return;

        if (self->captureEnabled.load(std::memory_order_acquire) &&
            self->callback &&
            buf->buffer &&
            buf->buffer->n_datas > 0) {
            const spa_data& d = buf->buffer->datas[0];
            if (d.data && d.chunk && d.chunk->size > 0) {
                void* rawPod = spa_pod_from_data(d.data, d.maxsize, d.chunk->offset, d.chunk->size);
                const auto* pod = static_cast<const spa_pod*>(rawPod);
                if (pod && spa_pod_is_sequence(pod)) {
                    const auto* seq = reinterpret_cast<const spa_pod_sequence*>(pod);
                    spa_pod_control* ctrl = nullptr;
                    SPA_POD_SEQUENCE_FOREACH(seq, ctrl) {
                        const void* bytesPtr = nullptr;
                        uint32_t bytesLen = 0;
                        if (spa_pod_get_bytes(&ctrl->value, &bytesPtr, &bytesLen) < 0 ||
                            !bytesPtr || bytesLen == 0) {
                            continue;
                        }
                        if (ctrl->type == SPA_CONTROL_Midi) {
                            self->callback(static_cast<const uint8_t*>(bytesPtr),
                                           static_cast<size_t>(bytesLen),
                                           self->userData);
                        } else if (ctrl->type == SPA_CONTROL_UMP) {
                            const auto* ump = static_cast<const uint32_t*>(bytesPtr);
                            size_t umpBytes = static_cast<size_t>(bytesLen);
                            uint8_t midiOut[16] = {};
                            uint64_t state = 0;
                            while (umpBytes >= 4) {
                                const int written = spa_ump_to_midi(
                                    &ump, &umpBytes, midiOut, sizeof(midiOut), &state);
                                if (written > 0) {
                                    self->callback(midiOut, static_cast<size_t>(written), self->userData);
                                } else {
                                    break;
                                }
                            }
                        }
                    }
                }
            }
        }

        pw_filter_queue_buffer(self->midiInPort, buf);
    }

    void syncLocked(int maxWaitSec = 1) {
        if (!core || !loop) return;
        waitingSync = true;
        pendingSyncSeq = pw_core_sync(core, PW_ID_CORE, pendingSyncSeq);
        while (lastDoneSeq != pendingSyncSeq) {
            if (pw_thread_loop_timed_wait(loop, maxWaitSec) != 0) {
                break;
            }
        }
        waitingSync = false;
    }

    [[nodiscard]] uint32_t resolveSelfInputPortIdLocked() const {
        if (!filter) return PW_ID_ANY;
        const uint32_t selfNode = pw_filter_get_node_id(filter);
        if (selfNode == SPA_ID_INVALID) return PW_ID_ANY;
        std::lock_guard lk(catalogMutex);
        for (const auto& [pid, p] : ports) {
            if (p.nodeId == selfNode && p.direction == "in") {
                return pid;
            }
        }
        return PW_ID_ANY;
    }
};

PipeWireMidiBackend::PipeWireMidiBackend() : m_impl(std::make_unique<Impl>()) {}

PipeWireMidiBackend::~PipeWireMidiBackend() {
    shutdown();
}

bool PipeWireMidiBackend::initialize(RawMidiCallback callback, void* userData) {
    shutdown();
    if (!callback) return false;

    std::call_once(g_pwInitOnce, []() { pw_init(nullptr, nullptr); });

    m_impl->callback = callback;
    m_impl->userData = userData;
    m_impl->captureEnabled.store(false, std::memory_order_release);

    m_impl->loop = pw_thread_loop_new("dse-pw-midi", nullptr);
    if (!m_impl->loop) {
        return false;
    }

    if (pw_thread_loop_start(m_impl->loop) != 0) {
        pw_thread_loop_destroy(m_impl->loop);
        m_impl->loop = nullptr;
        return false;
    }

    bool ok = false;
    {
        ThreadLoopLock guard(m_impl->loop);
        m_impl->context = pw_context_new(pw_thread_loop_get_loop(m_impl->loop), nullptr, 0);
        if (m_impl->context) {
            m_impl->core = pw_context_connect(m_impl->context, nullptr, 0);
        }
        if (m_impl->core) {
            static constexpr pw_core_events kCoreEvents = {
                PW_VERSION_CORE_EVENTS,
                nullptr, // info
                &Impl::onCoreDone,
                nullptr, // ping
                &Impl::onCoreError,
                nullptr, // remove_id
                nullptr, // bound_id
                nullptr, // add_mem
                nullptr, // remove_mem
                nullptr, // bound_props
            };
            pw_core_add_listener(m_impl->core, &m_impl->coreListener, &kCoreEvents, m_impl.get());

            m_impl->registry = pw_core_get_registry(m_impl->core, PW_VERSION_REGISTRY, 0);
            if (m_impl->registry) {
                static constexpr pw_registry_events kRegistryEvents = {
                    PW_VERSION_REGISTRY_EVENTS,
                    &Impl::onRegistryGlobal,
                    &Impl::onRegistryGlobalRemove,
                };
                pw_registry_add_listener(m_impl->registry, &m_impl->registryListener, &kRegistryEvents, m_impl.get());

                pw_properties* filterProps = pw_properties_new(
                    PW_KEY_MEDIA_TYPE, "Midi",
                    PW_KEY_MEDIA_CATEGORY, "Filter",
                    PW_KEY_MEDIA_ROLE, "DSP",
                    PW_KEY_NODE_NAME, "DecentSamplerEditor",
                    PW_KEY_NODE_DESCRIPTION, "Decent Sampler Editor",
                    PW_KEY_NODE_AUTOCONNECT, "false",
                    nullptr);
                m_impl->filter = pw_filter_new(m_impl->core, "DecentSamplerEditor", filterProps);
            }
        }
        if (m_impl->filter) {
            static constexpr pw_filter_events kFilterEvents = {
                PW_VERSION_FILTER_EVENTS,
                nullptr, // destroy
                nullptr, // state_changed
                nullptr, // io_changed
                nullptr, // param_changed
                nullptr, // add_buffer
                nullptr, // remove_buffer
                &Impl::onFilterProcess,
                nullptr, // drained
                nullptr, // command
            };
            pw_filter_add_listener(m_impl->filter, &m_impl->filterListener, &kFilterEvents, m_impl.get());

            uint8_t podBuf[256] = {};
            spa_pod_builder b{};
            b.data = podBuf;
            b.size = sizeof(podBuf);
            spa_pod_frame f{};
            spa_pod_builder_push_object(&b, &f, SPA_TYPE_OBJECT_Format, SPA_PARAM_EnumFormat);
            spa_pod_builder_prop(&b, SPA_FORMAT_mediaType, 0);
            spa_pod_builder_id(&b, SPA_MEDIA_TYPE_application);
            spa_pod_builder_prop(&b, SPA_FORMAT_mediaSubtype, 0);
            spa_pod_builder_id(&b, SPA_MEDIA_SUBTYPE_control);
            const spa_pod* params[1] = {
                static_cast<const spa_pod*>(spa_pod_builder_pop(&b, &f)),
            };

            pw_properties* portProps = pw_properties_new(
                PW_KEY_FORMAT_DSP, "8 bit raw midi",
                PW_KEY_PORT_NAME, "midi_in",
                nullptr);
            m_impl->midiInPort = pw_filter_add_port(
                m_impl->filter,
                PW_DIRECTION_INPUT,
                PW_FILTER_PORT_FLAG_MAP_BUFFERS,
                sizeof(FilterPortData),
                portProps,
                params,
                1);
            if (m_impl->midiInPort &&
                pw_filter_connect(m_impl->filter, PW_FILTER_FLAG_RT_PROCESS, nullptr, 0) >= 0) {
                m_impl->syncLocked(1);
                ok = true;
            }
        }
    }

    if (!ok) {
        shutdown();
        return false;
    }

    m_impl->available.store(true, std::memory_order_release);
    return true;
}

void PipeWireMidiBackend::shutdown() {
    if (!m_impl) return;
    m_impl->available.store(false, std::memory_order_release);
    m_impl->captureEnabled.store(false, std::memory_order_release);

    if (m_impl->loop) {
        {
            ThreadLoopLock guard(m_impl->loop);
            if (m_impl->activeLinkProxy) {
                pw_proxy_destroy(m_impl->activeLinkProxy);
                m_impl->activeLinkProxy = nullptr;
            }
            if (m_impl->filter) {
                spa_hook_remove(&m_impl->filterListener);
                pw_filter_destroy(m_impl->filter);
                m_impl->filter = nullptr;
                m_impl->midiInPort = nullptr;
            }
            if (m_impl->registry) {
                spa_hook_remove(&m_impl->registryListener);
                pw_proxy_destroy(reinterpret_cast<pw_proxy*>(m_impl->registry));
                m_impl->registry = nullptr;
            }
            if (m_impl->core) {
                spa_hook_remove(&m_impl->coreListener);
                pw_core_disconnect(m_impl->core);
                m_impl->core = nullptr;
            }
            if (m_impl->context) {
                pw_context_destroy(m_impl->context);
                m_impl->context = nullptr;
            }
        }
        // Thread loop MUST be stopped unlocked (PipeWire API requirement).
        pw_thread_loop_stop(m_impl->loop);
        pw_thread_loop_destroy(m_impl->loop);
        m_impl->loop = nullptr;
    }

    {
        std::lock_guard lk(m_impl->catalogMutex);
        m_impl->nodes.clear();
        m_impl->ports.clear();
    }
    m_impl->callback = nullptr;
    m_impl->userData = nullptr;
}

bool PipeWireMidiBackend::isAvailable() const noexcept {
    return m_impl && m_impl->available.load(std::memory_order_acquire);
}

std::vector<PipeWireMidiPortInfo> PipeWireMidiBackend::enumerateOutputPorts() const {
    std::vector<PipeWireMidiPortInfo> out;
    if (!isAvailable()) return out;

    {
        ThreadLoopLock guard(m_impl->loop);
        m_impl->syncLocked(1);
    }

    const uint32_t selfNodeId = m_impl->filter ? pw_filter_get_node_id(m_impl->filter) : SPA_ID_INVALID;
    std::lock_guard lk(m_impl->catalogMutex);
    for (const auto& [pid, p] : m_impl->ports) {
        if (!p.isMidi || p.direction != "out") continue;
        if (selfNodeId != SPA_ID_INVALID && p.nodeId == selfNodeId) continue;

        std::string nodeLabel;
        if (const auto nit = m_impl->nodes.find(p.nodeId); nit != m_impl->nodes.end()) {
            nodeLabel = !nit->second.description.empty() ? nit->second.description : nit->second.name;
        }

        std::string display;
        if (!p.portAlias.empty() && p.portAlias != "out" && p.portAlias != "capture" &&
            p.portAlias != p.portName) {
            display = p.portAlias;
        } else if (!nodeLabel.empty() && !p.portName.empty()) {
            display = nodeLabel + ": " + p.portName;
        } else if (!p.portName.empty()) {
            display = p.portName;
        } else {
            display = "PipeWire MIDI Port #" + std::to_string(pid);
        }

        out.push_back(PipeWireMidiPortInfo{p.nodeId, p.portId, std::move(display)});
    }

    std::sort(out.begin(), out.end(), [](const PipeWireMidiPortInfo& a, const PipeWireMidiPortInfo& b) {
        if (a.displayName != b.displayName) return a.displayName < b.displayName;
        return a.portId < b.portId;
    });
    return out;
}

bool PipeWireMidiBackend::connectSourcePort(uint32_t nodeId, uint32_t portId) {
    if (!isAvailable()) return false;

    ThreadLoopLock guard(m_impl->loop);
    if (m_impl->activeLinkProxy) {
        pw_proxy_destroy(m_impl->activeLinkProxy);
        m_impl->activeLinkProxy = nullptr;
    }

    if (nodeId == 0 && portId == 0) {
        // Virtual patchbay mode: accept external PipeWire links into DecentSamplerEditor:midi_in.
        m_impl->captureEnabled.store(true, std::memory_order_release);
        return true;
    }

    m_impl->syncLocked(1);
    const uint32_t selfNodeId = m_impl->filter ? pw_filter_get_node_id(m_impl->filter) : SPA_ID_INVALID;
    const uint32_t selfPortId = m_impl->resolveSelfInputPortIdLocked();
    if (selfNodeId == SPA_ID_INVALID || selfPortId == PW_ID_ANY) {
        return false;
    }

    const std::string outNodeStr = std::to_string(nodeId);
    const std::string outPortStr = std::to_string(portId);
    const std::string inNodeStr = std::to_string(selfNodeId);
    const std::string inPortStr = std::to_string(selfPortId);

    pw_properties* linkProps = pw_properties_new(
        PW_KEY_LINK_OUTPUT_NODE, outNodeStr.c_str(),
        PW_KEY_LINK_OUTPUT_PORT, outPortStr.c_str(),
        PW_KEY_LINK_INPUT_NODE, inNodeStr.c_str(),
        PW_KEY_LINK_INPUT_PORT, inPortStr.c_str(),
        PW_KEY_OBJECT_LINGER, "false",
        nullptr);

    m_impl->activeLinkProxy = static_cast<pw_proxy*>(pw_core_create_object(
        m_impl->core,
        "link-factory",
        PW_TYPE_INTERFACE_Link,
        PW_VERSION_LINK,
        &linkProps->dict,
        0));
    pw_properties_free(linkProps);

    if (!m_impl->activeLinkProxy) {
        return false;
    }

    m_impl->syncLocked(1);
    m_impl->captureEnabled.store(true, std::memory_order_release);
    return true;
}

void PipeWireMidiBackend::disconnectSourcePort() {
    if (!m_impl) return;
    m_impl->captureEnabled.store(false, std::memory_order_release);
    if (!m_impl->loop) return;

    ThreadLoopLock guard(m_impl->loop);
    if (m_impl->activeLinkProxy) {
        pw_proxy_destroy(m_impl->activeLinkProxy);
        m_impl->activeLinkProxy = nullptr;
        m_impl->syncLocked(1);
    }
}

void PipeWireMidiBackend::setCaptureEnabled(bool enabled) noexcept {
    if (m_impl) {
        m_impl->captureEnabled.store(enabled, std::memory_order_release);
    }
}

} // namespace ds::audio

#endif // defined(__linux__) && defined(DSE_HAS_PIPEWIRE) && DSE_HAS_PIPEWIRE
