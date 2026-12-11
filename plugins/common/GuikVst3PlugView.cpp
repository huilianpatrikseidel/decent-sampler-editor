#include "GuikVst3PlugView.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>

#include "common/FxFaceplate.h"

#if defined(_WIN32)
#include <windows.h>
#endif

namespace ds::plugins {

struct GuikVst3PlugView::LinuxLoopAdapter {
#if defined(__linux__)
    class TimerHandler final : public Steinberg::Linux::ITimerHandler {
    public:
        explicit TimerHandler(guik::EmbeddedPluginHostBridge* bridge) : m_bridge(bridge) {}
        void invalidate() noexcept { m_bridge = nullptr; }

        void PLUGIN_API onTimer() override {
            if (!m_bridge) return;
            const auto now = std::chrono::steady_clock::now();
            float dtMs = 16.0f;
            if (m_hasTick) {
                dtMs = std::clamp(
                    std::chrono::duration<float, std::milli>(now - m_lastTick).count(),
                    0.0f, 50.0f);
            }
            m_lastTick = now;
            m_hasTick = true;
            m_bridge->tickFromHostTimer(dtMs);
        }

        Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID iid, void** obj) override {
            if (!obj) return Steinberg::kInvalidArgument;
            if (Steinberg::FUnknownPrivate::iidEqual(iid, Steinberg::Linux::ITimerHandler::iid) ||
                Steinberg::FUnknownPrivate::iidEqual(iid, Steinberg::FUnknown::iid)) {
                *obj = static_cast<Steinberg::Linux::ITimerHandler*>(this);
                addRef();
                return Steinberg::kResultTrue;
            }
            *obj = nullptr;
            return Steinberg::kNoInterface;
        }
        Steinberg::uint32 PLUGIN_API addRef() override {
            return ++m_refCount;
        }
        Steinberg::uint32 PLUGIN_API release() override {
            const Steinberg::uint32 c = --m_refCount;
            if (c == 0) delete this;
            return c;
        }

    private:
        ~TimerHandler() = default;
        guik::EmbeddedPluginHostBridge* m_bridge{nullptr};
        std::chrono::steady_clock::time_point m_lastTick{};
        bool m_hasTick{false};
        std::atomic<Steinberg::uint32> m_refCount{1};
    };

    class FdHandler final : public Steinberg::Linux::IEventHandler {
    public:
        explicit FdHandler(guik::EmbeddedPluginHostBridge* bridge) : m_bridge(bridge) {}
        void invalidate() noexcept { m_bridge = nullptr; }

        void PLUGIN_API onFDIsSet(Steinberg::Linux::FileDescriptor /*fd*/) override {
            if (m_bridge) {
                m_bridge->pumpHostEvents();
            }
        }

        Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID iid, void** obj) override {
            if (!obj) return Steinberg::kInvalidArgument;
            if (Steinberg::FUnknownPrivate::iidEqual(iid, Steinberg::Linux::IEventHandler::iid) ||
                Steinberg::FUnknownPrivate::iidEqual(iid, Steinberg::FUnknown::iid)) {
                *obj = static_cast<Steinberg::Linux::IEventHandler*>(this);
                addRef();
                return Steinberg::kResultTrue;
            }
            *obj = nullptr;
            return Steinberg::kNoInterface;
        }
        Steinberg::uint32 PLUGIN_API addRef() override {
            return ++m_refCount;
        }
        Steinberg::uint32 PLUGIN_API release() override {
            const Steinberg::uint32 c = --m_refCount;
            if (c == 0) delete this;
            return c;
        }

    private:
        ~FdHandler() = default;
        guik::EmbeddedPluginHostBridge* m_bridge{nullptr};
        std::atomic<Steinberg::uint32> m_refCount{1};
    };

    Steinberg::IPtr<Steinberg::Linux::IRunLoop> runLoop;
    Steinberg::IPtr<TimerHandler> timerHandler;
    Steinberg::IPtr<FdHandler> fdHandler;

    void attach(Steinberg::IPlugFrame* frame, guik::EmbeddedPluginHostBridge* bridge) {
        detach();
        if (!frame || !bridge) return;
        Steinberg::Linux::IRunLoop* loopPtr = nullptr;
        if (frame->queryInterface(Steinberg::Linux::IRunLoop::iid,
                                  reinterpret_cast<void**>(&loopPtr)) != Steinberg::kResultTrue ||
            !loopPtr) {
            return;
        }
        runLoop = Steinberg::owned(loopPtr);
        timerHandler = Steinberg::owned(new TimerHandler(bridge));
        runLoop->registerTimer(timerHandler, 16);

        const int eventFd = bridge->nativeEventFd();
        if (eventFd >= 0) {
            fdHandler = Steinberg::owned(new FdHandler(bridge));
            runLoop->registerEventHandler(fdHandler, static_cast<Steinberg::Linux::FileDescriptor>(eventFd));
        }
    }

    void detach() {
        if (fdHandler) {
            fdHandler->invalidate();
            if (runLoop) runLoop->unregisterEventHandler(fdHandler);
            fdHandler = nullptr;
        }
        if (timerHandler) {
            timerHandler->invalidate();
            if (runLoop) runLoop->unregisterTimer(timerHandler);
            timerHandler = nullptr;
        }
        runLoop = nullptr;
    }

    ~LinuxLoopAdapter() { detach(); }
#endif
};

namespace {

float queryParentDpiScale(void* parent) noexcept {
#if defined(_WIN32)
    if (!parent) return 1.0f;
    using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
    if (HMODULE u32 = GetModuleHandleW(L"user32.dll")) {
        auto fn = reinterpret_cast<GetDpiForWindowFn>(GetProcAddress(u32, "GetDpiForWindow"));
        if (fn) {
            const UINT dpi = fn(static_cast<HWND>(parent));
            if (dpi > 0) return static_cast<float>(dpi) / 96.0f;
        }
    }
#else
    (void)parent;
#endif
    return 1.0f;
}

int computeGenericFxWidth(size_t paramCount, int explicitWidth) noexcept {
    if (explicitWidth > 0) return explicitWidth;
    const int n = std::max<int>(2, static_cast<int>(paramCount));
    return std::clamp(n * 118 + 64, 340, 720);
}

} // namespace

// ============================================================================
// GuikVst3PlugView
// ============================================================================
GuikVst3PlugView::GuikVst3PlugView(Steinberg::Vst::EditController* controller,
                                   int logicalWidth,
                                   int logicalHeight)
    : Steinberg::CPluginView(nullptr),
      m_controller(controller),
      m_logicalWidth(std::max(280, logicalWidth)),
      m_logicalHeight(std::max(180, logicalHeight)) {
    setRect(Steinberg::ViewRect(0, 0, m_logicalWidth, m_logicalHeight));
}

GuikVst3PlugView::~GuikVst3PlugView() {
    onBeforeDetach();
    if (m_linuxLoop) {
        m_linuxLoop.reset();
    }
    if (m_bridge) {
        m_bridge->detach();
        m_bridge.reset();
    }
    m_app.reset();
}

Steinberg::tresult PLUGIN_API GuikVst3PlugView::isPlatformTypeSupported(Steinberg::FIDString type) {
    if (!type) return Steinberg::kInvalidArgument;
#if defined(_WIN32)
    if (Steinberg::FIDStringsEqual(type, Steinberg::kPlatformTypeHWND)) {
        return Steinberg::kResultTrue;
    }
#elif defined(__APPLE__)
    if (Steinberg::FIDStringsEqual(type, Steinberg::kPlatformTypeNSView)) {
        return Steinberg::kResultTrue;
    }
#elif defined(__linux__)
    if (Steinberg::FIDStringsEqual(type, Steinberg::kPlatformTypeX11EmbedWindowID)) {
        return Steinberg::kResultTrue;
    }
#endif
    return Steinberg::kResultFalse;
}

Steinberg::tresult PLUGIN_API GuikVst3PlugView::attached(void* parent, Steinberg::FIDString type) {
    if (!parent || isPlatformTypeSupported(type) != Steinberg::kResultTrue) {
        return Steinberg::kResultFalse;
    }

    if (m_linuxLoop) {
        m_linuxLoop.reset();
    }
    if (m_bridge) {
        onBeforeDetach();
        m_bridge->detach();
        m_bridge.reset();
    }
    m_app.reset();

#if defined(_WIN32)
    m_dpiScale = queryParentDpiScale(parent);
    const float bridgeDpiArg = m_dpiScale;
#elif defined(__APPLE__)
    // macOS VST3 NSView geometries use logical points while EmbeddedPluginHostBridge queries Retina backing scale.
    m_dpiScale = 1.0f;
    const float bridgeDpiArg = 0.0f;
#else
    m_dpiScale = queryParentDpiScale(parent);
    const float bridgeDpiArg = 0.0f; // Allow Linux X11 bridge to resolve Xft.dpi / GDK_SCALE
#endif

    rect = Steinberg::ViewRect(
        0, 0,
        static_cast<Steinberg::int32>(std::lround(m_logicalWidth * m_dpiScale)),
        static_cast<Steinberg::int32>(std::lround(m_logicalHeight * m_dpiScale)));

    m_app = std::make_unique<guik::ApplicationContext>(guik::ApplicationConfig{
        .initial_theme = guik::ThemePreset::DarkStudio,
        .accent_color = guik::Color::fromHex("#FF6600"),
        .locale = "en-US",
        .headless = true, // Hosted child window — never initialize SDL3 event loop
        .task_pool_workers = 0,
    });
    m_app->setRenderer(guik::createDefaultRenderer(false));

    m_bridge = std::make_unique<guik::EmbeddedPluginHostBridge>(*m_app);
    guik::Window* win = m_bridge->attachToHostView({
        parent,
        {m_logicalWidth, m_logicalHeight},
        bridgeDpiArg,
    });
    if (!win || !win->contentHost()) {
        m_bridge.reset();
        m_app.reset();
        return Steinberg::kResultFalse;
    }

#if !defined(_WIN32) && !defined(__APPLE__)
    const float resolvedDpi = std::max(0.5f, win->effectiveDpiScale());
    if (std::abs(resolvedDpi - m_dpiScale) > 0.01f) {
        m_dpiScale = resolvedDpi;
        rect = Steinberg::ViewRect(
            0, 0,
            static_cast<Steinberg::int32>(std::lround(m_logicalWidth * m_dpiScale)),
            static_cast<Steinberg::int32>(std::lround(m_logicalHeight * m_dpiScale)));
        if (plugFrame) {
            plugFrame->resizeView(this, &rect);
        }
    }
#endif

    buildUi(*m_app, win->contentHost());
    m_bridge->setOnHostTimerTick([this](float) {
        syncFromController();
    });
    syncFromController();
    m_bridge->tickFromHostTimer(0.0f);

#if defined(__linux__)
    m_linuxLoop = std::make_unique<LinuxLoopAdapter>();
    m_linuxLoop->attach(plugFrame, m_bridge.get());
#endif

    return Steinberg::CPluginView::attached(parent, type);
}

Steinberg::tresult PLUGIN_API GuikVst3PlugView::removed() {
    onBeforeDetach();
    if (m_linuxLoop) {
        m_linuxLoop.reset();
    }
    if (m_bridge) {
        m_bridge->detach();
        m_bridge.reset();
    }
    m_app.reset();
    return Steinberg::CPluginView::removed();
}

Steinberg::tresult PLUGIN_API GuikVst3PlugView::getSize(Steinberg::ViewRect* size) {
    if (!size) return Steinberg::kInvalidArgument;
    *size = rect;
    return Steinberg::kResultTrue;
}

Steinberg::tresult PLUGIN_API GuikVst3PlugView::onSize(Steinberg::ViewRect* newSize) {
    if (!newSize) return Steinberg::kInvalidArgument;
    rect = *newSize;
    const float dpi = std::max(0.5f, m_dpiScale);
    const int32_t logW = std::max<int32_t>(240, static_cast<int32_t>(std::lround(rect.getWidth() / dpi)));
    const int32_t logH = std::max<int32_t>(160, static_cast<int32_t>(std::lround(rect.getHeight() / dpi)));
    m_logicalWidth = logW;
    m_logicalHeight = logH;
    if (m_bridge) {
        m_bridge->notifyHostResize(logW, logH, m_dpiScale);
        m_bridge->tickFromHostTimer(0.0f);
    }
    return Steinberg::kResultTrue;
}

Steinberg::tresult PLUGIN_API GuikVst3PlugView::checkSizeConstraint(Steinberg::ViewRect* constraint) {
    if (!constraint) return Steinberg::kInvalidArgument;
    const int minW = static_cast<int>(std::lround(280.0f * m_dpiScale));
    const int minH = static_cast<int>(std::lround(180.0f * m_dpiScale));
    if (constraint->getWidth() < minW) constraint->right = constraint->left + minW;
    if (constraint->getHeight() < minH) constraint->bottom = constraint->top + minH;
    return Steinberg::kResultTrue;
}

void GuikVst3PlugView::setParamFromUi(Steinberg::Vst::ParamID id, double normValue, bool wrapBeginEnd) {
    if (!m_controller) return;
    const double clamped = std::clamp(normValue, 0.0, 1.0);
    if (wrapBeginEnd) m_controller->beginEdit(id);
    m_controller->setParamNormalized(id, clamped);
    m_controller->performEdit(id, clamped);
    if (wrapBeginEnd) m_controller->endEdit(id);
}

double GuikVst3PlugView::getParamNorm(Steinberg::Vst::ParamID id) const noexcept {
    if (!m_controller) return 0.0;
    return std::clamp<double>(m_controller->getParamNormalized(id), 0.0, 1.0);
}

// ============================================================================
// GuikGenericFxView
// ============================================================================
GuikGenericFxView::GuikGenericFxView(Steinberg::Vst::EditController* controller,
                                     std::string title,
                                     std::string subtitle,
                                     std::vector<FxParamSpec> params,
                                     int logicalWidth,
                                     int logicalHeight)
    : GuikVst3PlugView(controller, computeGenericFxWidth(params.size(), logicalWidth), logicalHeight),
      m_title(std::move(title)),
      m_subtitle(std::move(subtitle)),
      m_paramSpecs(std::move(params)) {}

std::string GuikGenericFxView::formatValue(const FxParamSpec& spec, double norm) {
    const double u = std::clamp(norm, 0.0, 1.0);
    double v = 0.0;
    if (spec.logarithmic && spec.minVal > 0.0 && spec.maxVal > spec.minVal) {
        v = spec.minVal * std::pow(spec.maxVal / spec.minVal, u);
    } else {
        v = spec.minVal + u * (spec.maxVal - spec.minVal);
    }
    return ds::ui_shared::formatFxParamValue(v, spec.unit, spec.decimals);
}

void GuikGenericFxView::buildUi(guik::ApplicationContext& app, guik::Widget* contentHost) {
    m_bindings.clear();

    auto* root = contentHost->emplaceChild<guik::Container>(&app);
    root->style().direction = guik::FlexDirection::Column;
    root->style().flex_grow = 1.0f;
    root->setPadding(guik::SpacingToken::Md);
    root->setGap(guik::SpacingToken::Md);

    // Studio Header Row
    auto* header = root->emplaceChild<guik::Widget>(&app);
    header->style().direction = guik::FlexDirection::Row;
    header->style().align_items = guik::AlignItems::Center;
    header->setGap(guik::SpacingToken::Sm);

    auto* titleLbl = header->emplaceChild<guik::Label>(m_title, &app);
    titleLbl->setRole(guik::TextRole::SectionTitle);
    titleLbl->style().flex_grow = 1.0f;

    auto* subLbl = header->emplaceChild<guik::Label>(m_subtitle, &app);
    subLbl->setRole(guik::TextRole::Caption);

    root->emplaceChild<guik::Divider>(false, &app);

    // Parameter Knobs Row
    auto* row = root->emplaceChild<guik::Widget>(&app);
    row->style().direction = guik::FlexDirection::Row;
    row->style().flex_grow = 1.0f;
    row->style().justify_content = guik::JustifyContent::SpaceAround;
    row->style().align_items = guik::AlignItems::Center;
    row->setGap(guik::SpacingToken::Md);

    m_bindings.reserve(m_paramSpecs.size());
    for (size_t i = 0; i < m_paramSpecs.size(); ++i) {
        const auto& spec = m_paramSpecs[i];
        auto* card = row->emplaceChild<guik::Card>("", &app);
        card->style().direction = guik::FlexDirection::Column;
        card->style().align_items = guik::AlignItems::Center;
        card->style().justify_content = guik::JustifyContent::Center;
        card->style().flex_grow = 1.0f;
        card->style().min_width = 96.0f;
        card->setPadding(guik::SpacingToken::Sm);
        card->setGap(guik::SpacingToken::Xs);

        auto* nameLbl = card->emplaceChild<guik::Label>(spec.label, &app);
        nameLbl->setRole(guik::TextRole::Caption);
        nameLbl->setAlign(guik::TextAlignH::Center);

        auto* knob = card->emplaceChild<guik::Knob>("", guik::KnobStyle::FlatArc, &app);
        knob->setRange(0.0, 1.0, 0.0);
        knob->setDefaultValue(spec.defaultNorm);
        knob->style().width = 64.0f;
        knob->style().height = 64.0f;

        auto* readout = card->emplaceChild<guik::Label>(formatValue(spec, spec.defaultNorm), &app);
        readout->setRole(guik::TextRole::MonoValue);
        readout->setAlign(guik::TextAlignH::Center);

        ParamBinding binding;
        binding.spec = spec;
        binding.knob = knob;
        binding.readout = readout;
        m_bindings.push_back(std::move(binding));

        knob->onDragStart.connect([this, i](double) {
            if (i >= m_bindings.size() || !controller()) return;
            m_bindings[i].dragging = true;
            controller()->beginEdit(m_bindings[i].spec.id);
        });

        knob->onValueChanged.connect([this, i](double val, double) {
            if (m_syncing || i >= m_bindings.size()) return;
            auto& b = m_bindings[i];
            b.lastNorm = val;
            if (b.readout) b.readout->setText(formatValue(b.spec, val));
            setParamFromUi(b.spec.id, val, !b.dragging);
        });

        knob->onDragEnd.connect([this, i](double) {
            if (i >= m_bindings.size() || !controller()) return;
            if (m_bindings[i].dragging) {
                m_bindings[i].dragging = false;
                controller()->endEdit(m_bindings[i].spec.id);
            }
        });
    }
}

void GuikGenericFxView::syncFromController() {
    if (!controller()) return;
    m_syncing = true;
    for (auto& b : m_bindings) {
        if (b.dragging) continue;
        const double norm = getParamNorm(b.spec.id);
        if (std::abs(norm - b.lastNorm) > 1e-4) {
            b.lastNorm = norm;
            if (b.knob) b.knob->setValue(norm, false);
            if (b.readout) b.readout->setText(formatValue(b.spec, norm));
        }
    }
    m_syncing = false;
}

void GuikGenericFxView::onBeforeDetach() {
    if (controller()) {
        for (auto& b : m_bindings) {
            if (b.dragging) {
                b.dragging = false;
                controller()->endEdit(b.spec.id);
            }
        }
    }
    m_bindings.clear();
}

} // namespace ds::plugins
