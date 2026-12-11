#include "MidiEngine.h"

#include <algorithm>
#include <cstdio>

#if defined(__linux__) && defined(DSE_HAS_PIPEWIRE) && DSE_HAS_PIPEWIRE
#include "PipeWireMidiBackend.h"
#endif

namespace {

std::string formatBackendLabel(RtMidi::Api api) {
    switch (api) {
        case RtMidi::MACOSX_CORE: return "CoreMIDI";
        case RtMidi::WINDOWS_MM: return "WinMM";
        case RtMidi::UNIX_JACK: return "JACK";
        case RtMidi::LINUX_ALSA: return "ALSA";
        case RtMidi::ANDROID_AMIDI: return "AMIDI";
        case RtMidi::RTMIDI_DUMMY: return "Dummy";
        default: return RtMidi::getApiDisplayName(api);
    }
}

int apiSortPriority(RtMidi::Api api) noexcept {
    switch (api) {
        case RtMidi::MACOSX_CORE: return 0;
        case RtMidi::WINDOWS_MM: return 1;
        case RtMidi::UNIX_JACK: return 2;
        case RtMidi::LINUX_ALSA: return 3;
        default: return 4;
    }
}

} // namespace

#if !(defined(__linux__) && defined(DSE_HAS_PIPEWIRE) && DSE_HAS_PIPEWIRE)
namespace ds::audio {
class PipeWireMidiBackend {
public:
    bool isAvailable() const noexcept { return false; }
    void shutdown() {}
    void disconnectSourcePort() {}
};
} // namespace ds::audio
#endif

MidiEngine::MidiEngine() {
#if defined(__linux__) && defined(DSE_HAS_PIPEWIRE) && DSE_HAS_PIPEWIRE
    {
        auto pw = std::make_unique<ds::audio::PipeWireMidiBackend>();
        if (pw->initialize(&MidiEngine::pipeWireMidiCallback, this)) {
            m_pipewire = std::move(pw);
        }
    }
#endif

    std::vector<RtMidi::Api> apis;
    RtMidi::getCompiledApi(apis);
    std::sort(apis.begin(), apis.end(), [](RtMidi::Api a, RtMidi::Api b) {
        return apiSortPriority(a) < apiSortPriority(b);
    });

    const bool hasRealApi = std::any_of(apis.begin(), apis.end(), [](RtMidi::Api api) {
        return api != RtMidi::RTMIDI_DUMMY && api != RtMidi::UNSPECIFIED;
    });

    for (const RtMidi::Api api : apis) {
        if (api == RtMidi::UNSPECIFIED) continue;
        if (hasRealApi && api == RtMidi::RTMIDI_DUMMY) continue;
        try {
            auto client = std::make_unique<RtMidiIn>(api, "DecentSamplerEditor");
            m_rtBackends.push_back(RtMidiBackend{api, formatBackendLabel(api), std::move(client)});
        } catch (RtMidiError& error) {
            error.printMessage();
        }
    }
}

MidiEngine::~MidiEngine() {
    stop();
#if defined(__linux__) && defined(DSE_HAS_PIPEWIRE) && DSE_HAS_PIPEWIRE
    if (m_pipewire) {
        m_pipewire->shutdown();
        m_pipewire.reset();
    }
#endif
    {
        std::lock_guard lock(m_portMutex);
        m_rtBackends.clear();
    }

    MidiCallbackFn* cb = m_callback.exchange(nullptr, std::memory_order_acq_rel);
    delete cb;

    std::lock_guard lock(m_retireMutex);
    for (auto& r : m_retiredCallbacks) {
        delete r.fn;
    }
    m_retiredCallbacks.clear();
}

std::vector<MidiEngine::PortEntry> MidiEngine::buildCatalogLocked() const {
    std::vector<PortEntry> catalog;
    const bool pwReady = m_pipewire && m_pipewire->isAvailable();
    const size_t totalBackends = m_rtBackends.size() + (pwReady ? 1u : 0u);
    const bool usePrefix = (totalBackends > 1);

#if defined(__linux__) && defined(DSE_HAS_PIPEWIRE) && DSE_HAS_PIPEWIRE
    if (pwReady) {
        const auto pwPorts = m_pipewire->enumerateOutputPorts();
        for (const auto& p : pwPorts) {
            PortEntry entry{};
            entry.kind = PortEntry::Kind::PipeWire;
            entry.pwNodeId = p.nodeId;
            entry.pwPortId = p.portId;
            entry.displayName = usePrefix ? ("[PipeWire] " + p.displayName) : p.displayName;
            catalog.push_back(std::move(entry));
        }

        // Expose virtual input port so patchbays (Helvum / qpwgraph) can connect anytime.
        PortEntry virt{};
        virt.kind = PortEntry::Kind::PipeWire;
        virt.pwNodeId = 0;
        virt.pwPortId = 0;
        virt.displayName = usePrefix
                               ? "[PipeWire] Virtual Input (Patchbay)"
                               : "Virtual Input (Patchbay)";
        catalog.push_back(std::move(virt));
    }
#endif

    for (size_t bIdx = 0; bIdx < m_rtBackends.size(); ++bIdx) {
        const auto& backend = m_rtBackends[bIdx];
        if (!backend.client) continue;

        unsigned int count = 0;
        try {
            count = backend.client->getPortCount();
        } catch (RtMidiError& error) {
            error.printMessage();
            continue;
        }

        for (unsigned int pIdx = 0; pIdx < count; ++pIdx) {
            try {
                const std::string portName = backend.client->getPortName(pIdx);
                PortEntry entry{};
                entry.kind = PortEntry::Kind::RtMidi;
                entry.rtBackendIdx = bIdx;
                entry.rtPortIdx = pIdx;
                entry.displayName = usePrefix
                                        ? ("[" + backend.label + "] " + portName)
                                        : portName;
                catalog.push_back(std::move(entry));
            } catch (RtMidiError& error) {
                error.printMessage();
            }
        }
    }

    return catalog;
}

bool MidiEngine::openEntryLocked(int portIndex, const PortEntry& entry) {
#if defined(__linux__) && defined(DSE_HAS_PIPEWIRE) && DSE_HAS_PIPEWIRE
    if (entry.kind == PortEntry::Kind::PipeWire) {
        if (!m_pipewire || !m_pipewire->isAvailable()) return false;
        if (!m_pipewire->connectSourcePort(entry.pwNodeId, entry.pwPortId)) {
            return false;
        }
        m_pipewirePortOpen = true;
        m_activeRtBackend = -1;
        m_currentPort = portIndex;
        m_currentPortName = entry.displayName;
        return true;
    }
#endif

    if (entry.kind != PortEntry::Kind::RtMidi || entry.rtBackendIdx >= m_rtBackends.size()) {
        return false;
    }
    auto& backend = m_rtBackends[entry.rtBackendIdx];
    if (!backend.client) return false;

    try {
        backend.client->openPort(entry.rtPortIdx);
        backend.client->setCallback(&MidiEngine::rtMidiCallback, this);
        backend.client->ignoreTypes(false, false, false);
        m_activeRtBackend = static_cast<int>(entry.rtBackendIdx);
        m_pipewirePortOpen = false;
        m_currentPort = portIndex;
        m_currentPortName = entry.displayName;
        return true;
    } catch (RtMidiError& error) {
        error.printMessage();
        return false;
    }
}

void MidiEngine::stopLocked() {
#if defined(__linux__) && defined(DSE_HAS_PIPEWIRE) && DSE_HAS_PIPEWIRE
    if (m_pipewire) {
        m_pipewire->disconnectSourcePort();
    }
#endif
    m_pipewirePortOpen = false;

    if (m_activeRtBackend >= 0 && static_cast<size_t>(m_activeRtBackend) < m_rtBackends.size()) {
        auto& client = m_rtBackends[static_cast<size_t>(m_activeRtBackend)].client;
        if (client && client->isPortOpen()) {
            try {
                client->cancelCallback();
                client->closePort();
            } catch (RtMidiError& error) {
                error.printMessage();
            }
        }
    }
    m_activeRtBackend = -1;
    m_currentPort = -1;
    m_currentPortName.clear();
}

bool MidiEngine::hasOpenPortLocked() const noexcept {
    if (m_pipewirePortOpen) return true;
    if (m_activeRtBackend >= 0 && static_cast<size_t>(m_activeRtBackend) < m_rtBackends.size()) {
        const auto& client = m_rtBackends[static_cast<size_t>(m_activeRtBackend)].client;
        return client && client->isPortOpen();
    }
    return false;
}

bool MidiEngine::initialize(int portIndex) {
    bool ok = false;
    {
        std::lock_guard lock(m_portMutex);
        stopLocked();

        const auto catalog = buildCatalogLocked();
        if (catalog.empty()) return false;

        int targetIdx = portIndex;
        if (targetIdx < 0 || targetIdx >= static_cast<int>(catalog.size())) {
            targetIdx = 0;
        }
        ok = openEntryLocked(targetIdx, catalog[static_cast<size_t>(targetIdx)]);
    }
    reclaimRetiredCallbacks();
    return ok;
}

void MidiEngine::stop() {
    {
        std::lock_guard lock(m_portMutex);
        stopLocked();
    }
    reclaimRetiredCallbacks();
}

void MidiEngine::setCallback(MidiCallbackFn callback) {
    auto* newCb = callback ? new MidiCallbackFn(std::move(callback)) : nullptr;
    MidiCallbackFn* oldCb = m_callback.exchange(newCb, std::memory_order_acq_rel);

    if (oldCb) {
        std::lock_guard lock(m_retireMutex);
        const uint64_t epoch = m_callbackEpoch.load(std::memory_order_acquire) + 1;
        m_retiredCallbacks.push_back({oldCb, epoch});
    }
    reclaimRetiredCallbacks();
}

void MidiEngine::reclaimRetiredCallbacks() {
    bool portOpen = false;
    {
        std::lock_guard pLock(m_portMutex);
        portOpen = hasOpenPortLocked();
    }

    std::lock_guard lock(m_retireMutex);
    if (m_retiredCallbacks.empty()) return;

    const bool idleNow = m_inCallback.load(std::memory_order_acquire) == 0;
    const uint64_t curEpoch = m_callbackEpoch.load(std::memory_order_acquire);

    auto it = m_retiredCallbacks.begin();
    while (it != m_retiredCallbacks.end()) {
        if (idleNow && (!portOpen || curEpoch >= it->retireEpoch)) {
            delete it->fn;
            it = m_retiredCallbacks.erase(it);
        } else {
            ++it;
        }
    }
}

std::vector<std::string> MidiEngine::enumeratePorts() const {
    std::lock_guard lock(m_portMutex);
    const auto catalog = buildCatalogLocked();
    std::vector<std::string> ports;
    ports.reserve(catalog.size());
    for (const auto& entry : catalog) {
        ports.push_back(entry.displayName);
    }
    return ports;
}

std::vector<std::string> MidiEngine::activeBackends() const {
    std::lock_guard lock(m_portMutex);
    std::vector<std::string> out;
    if (m_pipewire && m_pipewire->isAvailable()) {
        out.push_back("PipeWire");
    }
    for (const auto& b : m_rtBackends) {
        out.push_back(b.label);
    }
    return out;
}

bool MidiEngine::switchPort(int portIndex) {
    bool ok = false;
    {
        std::lock_guard lock(m_portMutex);
        const auto catalog = buildCatalogLocked();
        if (portIndex < 0 || portIndex >= static_cast<int>(catalog.size())) {
            return false;
        }
        stopLocked();
        ok = openEntryLocked(portIndex, catalog[static_cast<size_t>(portIndex)]);
    }
    reclaimRetiredCallbacks();
    return ok;
}

std::string MidiEngine::currentPortName() const {
    std::lock_guard lock(m_portMutex);
    return m_currentPortName;
}

void MidiEngine::dispatchMidiBytes(const uint8_t* data, size_t size) noexcept {
    if (!data || size == 0) return;
    const unsigned char status = data[0];
    if (status < 0x80 || status == 0xF0 || status == 0xF7) return;
    if (size < 2 && status < 0xF8) return;

    const unsigned char data1 = (size >= 2) ? data[1] : 0;
    const unsigned char data2 = (size >= 3) ? data[2] : 0;

    m_inCallback.fetch_add(1, std::memory_order_acquire);
    if (MidiCallbackFn* cb = m_callback.load(std::memory_order_acquire)) {
        if (*cb) {
            (*cb)(status, data1, data2);
        }
    }
    m_inCallback.fetch_sub(1, std::memory_order_release);
    m_callbackEpoch.fetch_add(1, std::memory_order_release);
}

void MidiEngine::rtMidiCallback(double /*timeStamp*/, std::vector<unsigned char>* message, void* userData) {
    if (!message || message->empty() || !userData) return;
    static_cast<MidiEngine*>(userData)->dispatchMidiBytes(message->data(), message->size());
}

void MidiEngine::pipeWireMidiCallback(const uint8_t* data, size_t size, void* userData) {
    if (!userData) return;
    static_cast<MidiEngine*>(userData)->dispatchMidiBytes(data, size);
}
