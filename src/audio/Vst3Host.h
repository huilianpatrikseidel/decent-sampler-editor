#pragma once

#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace VST3 {
    namespace Hosting {
        class Module;
    }
}

namespace Steinberg {
    class IPlugView;
    namespace Vst {
        class IComponent;
        class IEditController;
        class IAudioProcessor;
    }
}

#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"

#include "Vst3HostExport.h"

class VST3HOST_EXPORT Vst3Host
    : public Steinberg::IPlugFrame,
      public Steinberg::Vst::IComponentHandler
#if defined(__linux__)
    , public Steinberg::Linux::IRunLoop
#endif
{
public:
    Vst3Host();
    virtual ~Vst3Host();

    Vst3Host(const Vst3Host&) = delete;
    Vst3Host& operator=(const Vst3Host&) = delete;

    // IPlugFrame implementation
    Steinberg::tresult PLUGIN_API resizeView(Steinberg::IPlugView* view, Steinberg::ViewRect* newSize) override;

#if defined(__linux__)
    // Steinberg::Linux::IRunLoop implementation
    Steinberg::tresult PLUGIN_API registerEventHandler(Steinberg::Linux::IEventHandler* handler,
                                                       Steinberg::Linux::FileDescriptor fd) override;
    Steinberg::tresult PLUGIN_API unregisterEventHandler(Steinberg::Linux::IEventHandler* handler) override;
    Steinberg::tresult PLUGIN_API registerTimer(Steinberg::Linux::ITimerHandler* handler,
                                                Steinberg::Linux::TimerInterval milliseconds) override;
    Steinberg::tresult PLUGIN_API unregisterTimer(Steinberg::Linux::ITimerHandler* handler) override;
#endif

    // IComponentHandler implementation
    Steinberg::tresult PLUGIN_API beginEdit(Steinberg::Vst::ParamID id) override { (void)id; return Steinberg::kResultTrue; }
    Steinberg::tresult PLUGIN_API performEdit(Steinberg::Vst::ParamID id, Steinberg::Vst::ParamValue valueNormalized) override {
        if (m_onParamEdit) m_onParamEdit(static_cast<int>(id), static_cast<float>(valueNormalized));
        return Steinberg::kResultTrue;
    }
    Steinberg::tresult PLUGIN_API endEdit(Steinberg::Vst::ParamID id) override { (void)id; return Steinberg::kResultTrue; }
    Steinberg::tresult PLUGIN_API restartComponent(Steinberg::int32 flags) override { (void)flags; return Steinberg::kResultTrue; }

    // FUnknown implementation
    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID _iid, void** obj) override;
    Steinberg::uint32 PLUGIN_API addRef() override { return 1; }
    Steinberg::uint32 PLUGIN_API release() override { return 1; }

    bool loadPlugin(std::string_view dllPath);
    void unloadPlugin();

    void processAudio(float** inputs, int numInputs, float** outputs, int numOutputs, int numSamples);

    void setParameter(int paramId, float normalizedValue);
    float getParameter(int paramId) const;
    void setOnParamEdit(std::function<void(int, float)> cb) { m_onParamEdit = std::move(cb); }

    /// Attaches VST3 editor view to a native OS window handle (HWND on Windows, NSView*/NSWindow* on macOS, X11 Window on Linux).
    bool openUI(void* parentWindowHandle);
    /// Opens a standalone X11/XWayland host window on Linux (used when the host runs under Wayland).
    bool openStandaloneUI(std::string_view title, std::function<void()> onHostClosed = {});
    void closeUI();
    void resizeUI(int width, int height);
    void pumpUIEvents();
    bool preferredUISize(int& width, int& height);
    [[nodiscard]] bool isUIOpen() const noexcept { return m_view != nullptr; }
    void setOnResizeRequested(std::function<void(int, int)> cb) { m_onResizeRequested = std::move(cb); }

    [[nodiscard]] const std::string& pluginPath() const noexcept { return m_dllPath; }

private:
    struct PlatformUiState;

    std::string m_dllPath;

    std::shared_ptr<VST3::Hosting::Module> m_module;
    Steinberg::Vst::IComponent* m_component = nullptr;
    Steinberg::Vst::IEditController* m_controller = nullptr;
    Steinberg::Vst::IAudioProcessor* m_processor = nullptr;
    Steinberg::IPlugView* m_view = nullptr;
    std::unique_ptr<PlatformUiState> m_platformUi;

    std::function<void(int, float)> m_onParamEdit;
    std::function<void(int, int)> m_onResizeRequested;

    static constexpr int kMaxTrackedParams = 64;
    std::array<std::atomic<float>, kMaxTrackedParams> m_pendingParamValues{};
    std::array<std::atomic<uint8_t>, kMaxTrackedParams> m_pendingParamDirty{};

    bool initPlugin();
};
