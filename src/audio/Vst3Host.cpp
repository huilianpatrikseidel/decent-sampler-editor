#include "Vst3Host.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <vector>

#include "pluginterfaces/base/smartpointer.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstmessage.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/utility/stringconvert.h"

#if defined(__linux__)
#include <poll.h>
#if defined(DSE_HAS_X11) && DSE_HAS_X11
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#ifdef None
#undef None
#endif
#ifdef Status
#undef Status
#endif
#ifdef Bool
#undef Bool
#endif
#ifdef Always
#undef Always
#endif
#endif
#elif defined(__APPLE__)
namespace dse::vst3_mac {
void* resolveParentNsView(void* parentWindowOrView);
}
#endif

using namespace Steinberg;

struct Vst3Host::PlatformUiState {
#if defined(__linux__)
    struct FdEntry {
        Steinberg::Linux::FileDescriptor fd{-1};
        IPtr<Steinberg::Linux::IEventHandler> handler;
    };
    struct TimerEntry {
        IPtr<Steinberg::Linux::ITimerHandler> handler;
        uint64_t intervalMs{16};
        std::chrono::steady_clock::time_point nextDue{};
    };

    std::vector<FdEntry> fdHandlers;
    std::vector<TimerEntry> timerHandlers;
    bool inPump{false};

#if defined(DSE_HAS_X11) && DSE_HAS_X11
    ::Display* x11Display{nullptr};
    ::Window x11HostWindow{0};
    ::Atom wmDeleteAtom{0};
    int lastW{0};
    int lastH{0};
    std::function<void()> onHostClosed;
    bool hostCloseRequested{false};
#endif

    void destroyOwnedX11() {
#if defined(DSE_HAS_X11) && DSE_HAS_X11
        if (x11Display) {
            if (x11HostWindow != 0) {
                ::XDestroyWindow(x11Display, x11HostWindow);
                x11HostWindow = 0;
            }
            ::XSync(x11Display, 0);
            ::XCloseDisplay(x11Display);
            x11Display = nullptr;
        }
        wmDeleteAtom = 0;
        lastW = 0;
        lastH = 0;
        onHostClosed = nullptr;
        hostCloseRequested = false;
#endif
    }

    ~PlatformUiState() {
        fdHandlers.clear();
        timerHandlers.clear();
        destroyOwnedX11();
    }
#endif
};

#if defined(__linux__) && defined(DSE_HAS_X11) && DSE_HAS_X11
namespace {
void ensureDseX11ThreadsInit() {
    static std::once_flag once;
    std::call_once(once, []() { ::XInitThreads(); });
}

void updateX11SizeHints(::Display* dpy, ::Window win, int w, int h, bool resizable) {
    if (!dpy || win == 0) return;
    if (XSizeHints* hints = ::XAllocSizeHints()) {
        hints->flags = PMinSize;
        if (!resizable) {
            hints->flags |= PMaxSize;
            hints->min_width = hints->max_width = std::max(1, w);
            hints->min_height = hints->max_height = std::max(1, h);
        } else {
            hints->min_width = 280;
            hints->min_height = 180;
        }
        ::XSetWMNormalHints(dpy, win, hints);
        ::XFree(hints);
    }
}
} // namespace
#endif

Vst3Host::Vst3Host() : m_platformUi(std::make_unique<PlatformUiState>()) {}

Vst3Host::~Vst3Host() {
    unloadPlugin();
}

bool Vst3Host::loadPlugin(std::string_view dllPath) {
    m_dllPath = std::string(dllPath);

    std::string errorDesc;
    m_module = VST3::Hosting::Module::create(m_dllPath, errorDesc);
    if (!m_module) {
        std::fprintf(stderr, "[Vst3Host] Module::create failed for %s: %s\n",
                     m_dllPath.c_str(), errorDesc.c_str());
        return false;
    }

    return initPlugin();
}

bool Vst3Host::initPlugin() {
    if (!m_module) {
        return false;
    }

    auto factory = m_module->getFactory();
    auto classes = factory.classInfos();
    if (classes.empty()) {
        return false;
    }

    VST3::UID effectClassID;
    bool foundEffect = false;
    for (const auto& cls : classes) {
        if (cls.category() == kVstAudioEffectClass) {
            effectClassID = cls.ID();
            foundEffect = true;
            break;
        }
    }

    if (!foundEffect) {
        return false;
    }

    IPtr<Vst::IComponent> component = factory.createInstance<Vst::IComponent>(effectClassID);
    if (!component) {
        return false;
    }

    m_component = component;
    if (m_component) m_component->addRef();

    m_component->queryInterface(Vst::IAudioProcessor::iid, reinterpret_cast<void**>(&m_processor));

    Vst::IEditController* controller = nullptr;
    if (m_component->queryInterface(Vst::IEditController::iid, reinterpret_cast<void**>(&controller)) == kResultTrue) {
        m_controller = controller;
        m_controller->setComponentHandler(this);
    } else {
        TUID controllerUID;
        if (m_component->getControllerClassId(controllerUID) == kResultTrue) {
            IPtr<Vst::IEditController> extController =
                factory.createInstance<Vst::IEditController>(VST3::UID(controllerUID));
            if (extController) {
                m_controller = extController;
                m_controller->setComponentHandler(this);
                m_controller->addRef();
            }
        }
    }

    if (m_component) {
        m_component->initialize(nullptr);
    }

    if (m_controller) {
        m_controller->initialize(nullptr);
        IPtr<Vst::IConnectionPoint> componentCP;
        IPtr<Vst::IConnectionPoint> controllerCP;

        if (m_component->queryInterface(Vst::IConnectionPoint::iid, reinterpret_cast<void**>(&componentCP)) == kResultTrue) {
            if (m_controller->queryInterface(Vst::IConnectionPoint::iid, reinterpret_cast<void**>(&controllerCP)) == kResultTrue) {
                componentCP->connect(controllerCP);
                controllerCP->connect(componentCP);
            }
        }
    }

    if (m_processor) {
        Vst::ProcessSetup setup{};
        setup.processMode = Vst::kRealtime;
        setup.symbolicSampleSize = Vst::kSample32;
        setup.maxSamplesPerBlock = 8192;
        setup.sampleRate = 44100.0;
        m_processor->setupProcessing(setup);
    }

    if (m_component) m_component->setActive(true);
    if (m_processor) m_processor->setProcessing(true);

    return (m_processor != nullptr);
}

void Vst3Host::unloadPlugin() {
    closeUI();
    if (m_processor) m_processor->setProcessing(false);
    if (m_component) m_component->setActive(false);

    if (m_controller) {
        m_controller->release();
        m_controller = nullptr;
    }
    if (m_processor) {
        m_processor->release();
        m_processor = nullptr;
    }
    if (m_component) {
        m_component->release();
        m_component = nullptr;
    }
    m_module = nullptr;
}

namespace {

class RtParamQueue final : public Steinberg::Vst::IParamValueQueue {
public:
    void set(Steinberg::Vst::ParamID id, Steinberg::Vst::ParamValue val) noexcept {
        m_id = id;
        m_val = val;
    }

    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID _iid, void** obj) override {
        if (std::memcmp(_iid, Steinberg::Vst::IParamValueQueue::iid, sizeof(Steinberg::TUID)) == 0 ||
            std::memcmp(_iid, Steinberg::FUnknown::iid, sizeof(Steinberg::TUID)) == 0) {
            *obj = this;
            return Steinberg::kResultTrue;
        }
        *obj = nullptr;
        return Steinberg::kNoInterface;
    }
    Steinberg::uint32 PLUGIN_API addRef() override { return 1; }
    Steinberg::uint32 PLUGIN_API release() override { return 1; }

    Steinberg::Vst::ParamID PLUGIN_API getParameterId() override { return m_id; }
    Steinberg::int32 PLUGIN_API getPointCount() override { return 1; }
    Steinberg::tresult PLUGIN_API getPoint(Steinberg::int32 index,
                                           Steinberg::int32& sampleOffset,
                                           Steinberg::Vst::ParamValue& value) override {
        if (index != 0) return Steinberg::kInvalidArgument;
        sampleOffset = 0;
        value = m_val;
        return Steinberg::kResultTrue;
    }
    Steinberg::tresult PLUGIN_API addPoint(Steinberg::int32, Steinberg::Vst::ParamValue,
                                           Steinberg::int32&) override {
        return Steinberg::kNotImplemented;
    }

private:
    Steinberg::Vst::ParamID m_id{0};
    Steinberg::Vst::ParamValue m_val{0.0};
};

class RtParameterChanges final : public Steinberg::Vst::IParameterChanges {
public:
    void clear() noexcept { m_count = 0; }

    void push(Steinberg::Vst::ParamID id, Steinberg::Vst::ParamValue val) noexcept {
        if (m_count >= kMaxQueues) return;
        m_queues[static_cast<size_t>(m_count)].set(id, val);
        ++m_count;
    }

    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID _iid, void** obj) override {
        if (std::memcmp(_iid, Steinberg::Vst::IParameterChanges::iid, sizeof(Steinberg::TUID)) == 0 ||
            std::memcmp(_iid, Steinberg::FUnknown::iid, sizeof(Steinberg::TUID)) == 0) {
            *obj = this;
            return Steinberg::kResultTrue;
        }
        *obj = nullptr;
        return Steinberg::kNoInterface;
    }
    Steinberg::uint32 PLUGIN_API addRef() override { return 1; }
    Steinberg::uint32 PLUGIN_API release() override { return 1; }

    Steinberg::int32 PLUGIN_API getParameterCount() override { return m_count; }
    Steinberg::Vst::IParamValueQueue* PLUGIN_API getParameterData(Steinberg::int32 index) override {
        if (index < 0 || index >= m_count) return nullptr;
        return &m_queues[static_cast<size_t>(index)];
    }
    Steinberg::Vst::IParamValueQueue* PLUGIN_API addParameterData(const Steinberg::Vst::ParamID&,
                                                                   Steinberg::int32&) override {
        return nullptr;
    }

private:
    static constexpr Steinberg::int32 kMaxQueues = 64;
    std::array<RtParamQueue, kMaxQueues> m_queues{};
    Steinberg::int32 m_count{0};
};

} // namespace

void Vst3Host::processAudio(float** inputs, int numInputs, float** outputs, int numOutputs, int numSamples) {
    if (!m_processor) return;

    RtParameterChanges rtParams;
    for (int i = 0; i < kMaxTrackedParams; ++i) {
        if (m_pendingParamDirty[static_cast<size_t>(i)].exchange(0, std::memory_order_acq_rel) != 0) {
            rtParams.push(static_cast<Vst::ParamID>(i),
                          static_cast<Vst::ParamValue>(m_pendingParamValues[static_cast<size_t>(i)].load(std::memory_order_relaxed)));
        }
    }

    Vst::ProcessData data{};
    data.numSamples = numSamples;
    data.symbolicSampleSize = Vst::kSample32;
    data.processMode = Vst::kRealtime;
    data.inputParameterChanges = (rtParams.getParameterCount() > 0) ? &rtParams : nullptr;

    Vst::AudioBusBuffers inputBus{};
    inputBus.numChannels = numInputs;
    inputBus.channelBuffers32 = inputs;
    inputBus.silenceFlags = 0;

    Vst::AudioBusBuffers outputBus{};
    outputBus.numChannels = numOutputs;
    outputBus.channelBuffers32 = outputs;
    outputBus.silenceFlags = 0;

    data.numInputs = 1;
    data.inputs = &inputBus;
    data.numOutputs = 1;
    data.outputs = &outputBus;

    m_processor->process(data);
}

void Vst3Host::setParameter(int paramId, float normalizedValue) {
    if (m_controller) {
        m_controller->setParamNormalized(static_cast<Vst::ParamID>(paramId),
                                         static_cast<Vst::ParamValue>(normalizedValue));
    }
    if (paramId >= 0 && paramId < kMaxTrackedParams) {
        m_pendingParamValues[static_cast<size_t>(paramId)].store(normalizedValue, std::memory_order_relaxed);
        m_pendingParamDirty[static_cast<size_t>(paramId)].store(1, std::memory_order_release);
    }
}

float Vst3Host::getParameter(int paramId) const {
    if (m_controller) {
        return static_cast<float>(m_controller->getParamNormalized(static_cast<Vst::ParamID>(paramId)));
    }
    return 0.0f;
}

bool Vst3Host::openUI(void* parentWindowHandle) {
    if (!m_controller || !parentWindowHandle) return false;

    if (!m_platformUi) {
        m_platformUi = std::make_unique<PlatformUiState>();
    }

    if (!m_view) {
        IPlugView* view = m_controller->createView(Vst::ViewType::kEditor);
        if (view) {
            m_view = view;
            m_view->setFrame(this);
        }
    }

    if (!m_view) return false;

#if defined(_WIN32)
    const FIDString kPlatformType = kPlatformTypeHWND;
    void* attachHandle = parentWindowHandle;
#elif defined(__APPLE__)
    const FIDString kPlatformType = kPlatformTypeNSView;
    void* attachHandle = dse::vst3_mac::resolveParentNsView(parentWindowHandle);
    if (!attachHandle) return false;
#else
    const FIDString kPlatformType = kPlatformTypeX11EmbedWindowID;
    void* attachHandle = parentWindowHandle;
#endif

    if (m_view->attached(attachHandle, kPlatformType) != kResultTrue) {
        return false;
    }

    ViewRect rect{};
    if (m_view->getSize(&rect) == kResultTrue) {
#if defined(__linux__) && defined(DSE_HAS_X11) && DSE_HAS_X11
        if (m_platformUi && m_platformUi->x11Display && m_platformUi->x11HostWindow != 0) {
            const int rw = std::max<int>(280, rect.right - rect.left);
            const int rh = std::max<int>(180, rect.bottom - rect.top);
            if (rw != m_platformUi->lastW || rh != m_platformUi->lastH) {
                m_platformUi->lastW = rw;
                m_platformUi->lastH = rh;
                updateX11SizeHints(m_platformUi->x11Display, m_platformUi->x11HostWindow,
                                   rw, rh, m_view->canResize() == kResultTrue);
                ::XResizeWindow(m_platformUi->x11Display, m_platformUi->x11HostWindow,
                                static_cast<unsigned int>(rw), static_cast<unsigned int>(rh));
                ::XSync(m_platformUi->x11Display, 0);
            }
        }
#endif
        m_view->onSize(&rect);
    }
    pumpUIEvents();
    return true;
}

bool Vst3Host::openStandaloneUI(std::string_view title, std::function<void()> onHostClosed) {
#if defined(__linux__) && defined(DSE_HAS_X11) && DSE_HAS_X11
    if (!m_controller) return false;
    closeUI();

    if (!m_platformUi) {
        m_platformUi = std::make_unique<PlatformUiState>();
    }

    if (!m_view) {
        if (IPlugView* view = m_controller->createView(Vst::ViewType::kEditor)) {
            m_view = view;
            m_view->setFrame(this);
        }
    }
    if (!m_view) return false;

    int w = 520;
    int h = 360;
    preferredUISize(w, h);
    w = std::clamp(w, 280, 1920);
    h = std::clamp(h, 180, 1200);

    ensureDseX11ThreadsInit();
    ::Display* dpy = ::XOpenDisplay(nullptr);
    if (!dpy) {
        return false;
    }

    const int screen = DefaultScreen(dpy);
    const ::Window root = RootWindow(dpy, screen);
    const ::Window hostWin = ::XCreateSimpleWindow(
        dpy, root, 0, 0, static_cast<unsigned int>(w), static_cast<unsigned int>(h),
        0, BlackPixel(dpy, screen), 0x1E1E22UL);
    if (hostWin == 0) {
        ::XCloseDisplay(dpy);
        return false;
    }

    const std::string titleStr = title.empty() ? std::string("VST3 Plugin") : std::string(title);
    ::XStoreName(dpy, hostWin, titleStr.c_str());
    const ::Atom netWmName = ::XInternAtom(dpy, "_NET_WM_NAME", 0);
    const ::Atom utf8Str = ::XInternAtom(dpy, "UTF8_STRING", 0);
    if (netWmName != 0L && utf8Str != 0L) {
        ::XChangeProperty(dpy, hostWin, netWmName, utf8Str, 8, PropModeReplace,
                          reinterpret_cast<const unsigned char*>(titleStr.c_str()),
                          static_cast<int>(titleStr.size()));
    }

    ::Atom wmDelete = ::XInternAtom(dpy, "WM_DELETE_WINDOW", 0);
    if (wmDelete != 0L) {
        ::XSetWMProtocols(dpy, hostWin, &wmDelete, 1);
    }

    updateX11SizeHints(dpy, hostWin, w, h, m_view->canResize() == kResultTrue);
    ::XSelectInput(dpy, hostWin, StructureNotifyMask | ExposureMask);
    ::XMapRaised(dpy, hostWin);
    ::XSync(dpy, 0);

    m_platformUi->x11Display = dpy;
    m_platformUi->x11HostWindow = hostWin;
    m_platformUi->wmDeleteAtom = wmDelete;
    m_platformUi->lastW = w;
    m_platformUi->lastH = h;
    m_platformUi->onHostClosed = std::move(onHostClosed);
    m_platformUi->hostCloseRequested = false;

    void* handle = reinterpret_cast<void*>(static_cast<uintptr_t>(hostWin));
    if (!openUI(handle)) {
        closeUI();
        return false;
    }
    return true;
#else
    (void)title;
    (void)onHostClosed;
    return false;
#endif
}

bool Vst3Host::preferredUISize(int& width, int& height) {
    if (!m_view && m_controller) {
        if (IPlugView* view = m_controller->createView(Vst::ViewType::kEditor)) {
            m_view = view;
            m_view->setFrame(this);
        }
    }
    if (!m_view) return false;
    ViewRect rect{};
    if (m_view->getSize(&rect) == kResultTrue) {
        width = rect.right - rect.left;
        height = rect.bottom - rect.top;
        return width > 0 && height > 0;
    }
    return false;
}

void Vst3Host::resizeUI(int width, int height) {
    if (m_view) {
        ViewRect rect{};
        rect.left = 0;
        rect.top = 0;
        rect.right = width;
        rect.bottom = height;
        m_view->onSize(&rect);
    }
}

void Vst3Host::pumpUIEvents() {
#if defined(__linux__)
    if (!m_platformUi || m_platformUi->inPump) return;
    m_platformUi->inPump = true;

#if defined(DSE_HAS_X11) && DSE_HAS_X11
    if (m_platformUi->x11Display) {
        while (::XPending(m_platformUi->x11Display) > 0) {
            XEvent ev{};
            ::XNextEvent(m_platformUi->x11Display, &ev);
            if (ev.type == ConfigureNotify &&
                ev.xconfigure.window == m_platformUi->x11HostWindow) {
                const int nw = std::max(1, ev.xconfigure.width);
                const int nh = std::max(1, ev.xconfigure.height);
                if (nw != m_platformUi->lastW || nh != m_platformUi->lastH) {
                    m_platformUi->lastW = nw;
                    m_platformUi->lastH = nh;
                    resizeUI(nw, nh);
                }
            } else if (ev.type == ClientMessage &&
                       m_platformUi->wmDeleteAtom != 0L &&
                       static_cast<::Atom>(ev.xclient.data.l[0]) == m_platformUi->wmDeleteAtom) {
                m_platformUi->hostCloseRequested = true;
            }
        }
        if (m_platformUi->hostCloseRequested) {
            auto cb = std::move(m_platformUi->onHostClosed);
            m_platformUi->inPump = false;
            closeUI();
            if (cb) cb();
            return;
        }
    }
#endif

    if (!m_platformUi->fdHandlers.empty()) {
        std::vector<pollfd> pfds;
        std::vector<PlatformUiState::FdEntry> snapshot = m_platformUi->fdHandlers;
        pfds.reserve(snapshot.size());
        for (const auto& entry : snapshot) {
            pfds.push_back(pollfd{entry.fd, POLLIN, 0});
        }
        if (!pfds.empty() && ::poll(pfds.data(), static_cast<nfds_t>(pfds.size()), 0) > 0) {
            for (size_t i = 0; i < pfds.size() && m_view != nullptr; ++i) {
                if ((pfds[i].revents & (POLLIN | POLLERR | POLLHUP)) != 0) {
                    auto handler = snapshot[i].handler;
                    const auto fd = snapshot[i].fd;
                    const bool stillRegistered = std::any_of(
                        m_platformUi->fdHandlers.begin(),
                        m_platformUi->fdHandlers.end(),
                        [&](const auto& e) { return e.handler.get() == handler.get() && e.fd == fd; });
                    if (stillRegistered && handler) {
                        handler->onFDIsSet(fd);
                    }
                }
            }
        }
    }

    if (!m_platformUi->timerHandlers.empty() && m_view != nullptr) {
        const auto now = std::chrono::steady_clock::now();
        std::vector<PlatformUiState::TimerEntry> snapshot = m_platformUi->timerHandlers;
        for (const auto& entry : snapshot) {
            if (m_view == nullptr) break;
            if (now >= entry.nextDue) {
                for (auto& live : m_platformUi->timerHandlers) {
                    if (live.handler.get() == entry.handler.get()) {
                        live.nextDue = now + std::chrono::milliseconds(live.intervalMs);
                        live.handler->onTimer();
                        break;
                    }
                }
            }
        }
    }

    m_platformUi->inPump = false;
#endif
}

void Vst3Host::closeUI() {
    if (m_view) {
        m_view->removed();
        m_view->release();
        m_view = nullptr;
    }
#if defined(__linux__)
    if (m_platformUi) {
        m_platformUi->fdHandlers.clear();
        m_platformUi->timerHandlers.clear();
        m_platformUi->destroyOwnedX11();
    }
#endif
}

tresult PLUGIN_API Vst3Host::queryInterface(const TUID _iid, void** obj) {
    if (std::memcmp(_iid, IPlugFrame::iid, sizeof(TUID)) == 0) {
        *obj = static_cast<IPlugFrame*>(this);
        return kResultTrue;
    }
    if (std::memcmp(_iid, Vst::IComponentHandler::iid, sizeof(TUID)) == 0) {
        *obj = static_cast<Vst::IComponentHandler*>(this);
        return kResultTrue;
    }
#if defined(__linux__)
    if (std::memcmp(_iid, Linux::IRunLoop::iid, sizeof(TUID)) == 0) {
        *obj = static_cast<Linux::IRunLoop*>(this);
        return kResultTrue;
    }
#endif
    if (std::memcmp(_iid, FUnknown::iid, sizeof(TUID)) == 0) {
        *obj = static_cast<FUnknown*>(static_cast<IPlugFrame*>(this));
        return kResultTrue;
    }
    *obj = nullptr;
    return kNoInterface;
}

tresult PLUGIN_API Vst3Host::resizeView(IPlugView* view, ViewRect* newSize) {
    if (view && newSize) {
        const int w = newSize->right - newSize->left;
        const int h = newSize->bottom - newSize->top;
#if defined(__linux__) && defined(DSE_HAS_X11) && DSE_HAS_X11
        if (m_platformUi && m_platformUi->x11Display && m_platformUi->x11HostWindow != 0 && w > 0 && h > 0) {
            m_platformUi->lastW = w;
            m_platformUi->lastH = h;
            updateX11SizeHints(m_platformUi->x11Display, m_platformUi->x11HostWindow,
                               w, h, view->canResize() == kResultTrue);
            ::XResizeWindow(m_platformUi->x11Display, m_platformUi->x11HostWindow,
                            static_cast<unsigned int>(w), static_cast<unsigned int>(h));
            ::XFlush(m_platformUi->x11Display);
        }
#endif
        if (m_onResizeRequested) {
            m_onResizeRequested(w, h);
        }
        return view->onSize(newSize);
    }
    return kResultFalse;
}

#if defined(__linux__)
tresult PLUGIN_API Vst3Host::registerEventHandler(Linux::IEventHandler* handler,
                                                  Linux::FileDescriptor fd) {
    if (!handler || fd < 0 || !m_platformUi) return kInvalidArgument;
    for (const auto& entry : m_platformUi->fdHandlers) {
        if (entry.fd == fd && entry.handler.get() == handler) {
            return kResultTrue;
        }
    }
    m_platformUi->fdHandlers.push_back(PlatformUiState::FdEntry{fd, handler});
    return kResultTrue;
}

tresult PLUGIN_API Vst3Host::unregisterEventHandler(Linux::IEventHandler* handler) {
    if (!handler || !m_platformUi) return kInvalidArgument;
    auto& vec = m_platformUi->fdHandlers;
    const auto oldSz = vec.size();
    vec.erase(std::remove_if(vec.begin(), vec.end(),
                             [&](const auto& e) { return e.handler.get() == handler; }),
              vec.end());
    return (vec.size() != oldSz) ? kResultTrue : kResultFalse;
}

tresult PLUGIN_API Vst3Host::registerTimer(Linux::ITimerHandler* handler,
                                           Linux::TimerInterval milliseconds) {
    if (!handler || !m_platformUi) return kInvalidArgument;
    const uint64_t interval = std::max<uint64_t>(1, static_cast<uint64_t>(milliseconds));
    for (auto& entry : m_platformUi->timerHandlers) {
        if (entry.handler.get() == handler) {
            entry.intervalMs = interval;
            entry.nextDue = std::chrono::steady_clock::now() + std::chrono::milliseconds(interval);
            return kResultTrue;
        }
    }
    m_platformUi->timerHandlers.push_back(PlatformUiState::TimerEntry{
        handler,
        interval,
        std::chrono::steady_clock::now() + std::chrono::milliseconds(interval),
    });
    return kResultTrue;
}

tresult PLUGIN_API Vst3Host::unregisterTimer(Linux::ITimerHandler* handler) {
    if (!handler || !m_platformUi) return kInvalidArgument;
    auto& vec = m_platformUi->timerHandlers;
    const auto oldSz = vec.size();
    vec.erase(std::remove_if(vec.begin(), vec.end(),
                             [&](const auto& e) { return e.handler.get() == handler; }),
              vec.end());
    return (vec.size() != oldSz) ? kResultTrue : kResultFalse;
}
#endif
