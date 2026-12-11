#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <guik/guik.hpp>
#include <guik/platform/plugin_view.hpp>

#include "public.sdk/source/common/pluginview.h"
#include "public.sdk/source/vst/vsteditcontroller.h"

namespace ds::plugins {

/// Parameter metadata for a Gauderio UI Kit VST3 faceplate knob.
struct FxParamSpec {
    Steinberg::Vst::ParamID id{0};
    std::string label;
    std::string unit;
    double minVal{0.0};
    double maxVal{1.0};
    double defaultNorm{0.5};
    bool logarithmic{false};
    int decimals{2};
};

/// Base Steinberg::IPlugView hosting a complete Gauderio UI Kit embedded window
/// (Win32 HWND + D3D11, Linux X11 + OpenGL/GLX, macOS NSView + Metal).
/// Zero VSTGUI and zero SDL3 event loop dependency.
class GuikVst3PlugView : public Steinberg::CPluginView {
public:
    GuikVst3PlugView(Steinberg::Vst::EditController* controller,
                     int logicalWidth = 440,
                     int logicalHeight = 240);
    ~GuikVst3PlugView() override;

    Steinberg::tresult PLUGIN_API isPlatformTypeSupported(Steinberg::FIDString type) SMTG_OVERRIDE;
    Steinberg::tresult PLUGIN_API attached(void* parent, Steinberg::FIDString type) SMTG_OVERRIDE;
    Steinberg::tresult PLUGIN_API removed() SMTG_OVERRIDE;
    Steinberg::tresult PLUGIN_API getSize(Steinberg::ViewRect* size) SMTG_OVERRIDE;
    Steinberg::tresult PLUGIN_API onSize(Steinberg::ViewRect* newSize) SMTG_OVERRIDE;
    Steinberg::tresult PLUGIN_API canResize() SMTG_OVERRIDE { return Steinberg::kResultTrue; }
    Steinberg::tresult PLUGIN_API checkSizeConstraint(Steinberg::ViewRect* rect) SMTG_OVERRIDE;

protected:
    virtual void buildUi(guik::ApplicationContext& app, guik::Widget* contentHost) = 0;
    virtual void syncFromController() = 0;
    virtual void onBeforeDetach() {}

    void setParamFromUi(Steinberg::Vst::ParamID id, double normValue, bool wrapBeginEnd = true);
    [[nodiscard]] double getParamNorm(Steinberg::Vst::ParamID id) const noexcept;
    [[nodiscard]] Steinberg::Vst::EditController* controller() const noexcept { return m_controller; }
    [[nodiscard]] guik::ApplicationContext* app() const noexcept { return m_app.get(); }
    [[nodiscard]] guik::EmbeddedPluginHostBridge* bridge() const noexcept { return m_bridge.get(); }

private:
    struct LinuxLoopAdapter;

    Steinberg::Vst::EditController* m_controller{nullptr};
    int m_logicalWidth{440};
    int m_logicalHeight{240};
    float m_dpiScale{1.0f};
    std::unique_ptr<guik::ApplicationContext> m_app;
    std::unique_ptr<guik::EmbeddedPluginHostBridge> m_bridge;
    std::unique_ptr<LinuxLoopAdapter> m_linuxLoop;
};

/// Standard multi-knob studio faceplate built with Gauderio UI Kit widgets for DSP effect plugins.
class GuikGenericFxView : public GuikVst3PlugView {
public:
    GuikGenericFxView(Steinberg::Vst::EditController* controller,
                      std::string title,
                      std::string subtitle,
                      std::vector<FxParamSpec> params,
                      int logicalWidth = 0,
                      int logicalHeight = 250);

protected:
    void buildUi(guik::ApplicationContext& app, guik::Widget* contentHost) override;
    void syncFromController() override;
    void onBeforeDetach() override;

private:
    struct ParamBinding {
        FxParamSpec spec;
        guik::Knob* knob{nullptr};
        guik::Label* readout{nullptr};
        bool dragging{false};
        double lastNorm{-1.0};
    };

    static std::string formatValue(const FxParamSpec& spec, double norm);

    std::string m_title;
    std::string m_subtitle;
    std::vector<FxParamSpec> m_paramSpecs;
    std::vector<ParamBinding> m_bindings;
    bool m_syncing{false};
};

} // namespace ds::plugins
