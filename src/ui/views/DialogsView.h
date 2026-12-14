#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <guik/guik.hpp>

#include "common/Uuid.h"
#include "core/ApplicationController.h"
#include "ui/AppUiLibExport.h"

namespace ds::ui {

/// Modal Preferences dialog hosting guik::AppearanceSettingsSection + Audio, MIDI & Language settings.
class APPUILIB_EXPORT SettingsDialogView {
public:
    SettingsDialogView(guik::ApplicationContext& app,
                       guik::Widget* overlayHost,
                       ApplicationController& ctrl,
                       std::function<void()> onLanguageChanged,
                       std::function<void()> onCheckUpdates = {});

    void open();
    void close();
    void refreshLocalization();
    [[nodiscard]] guik::Dialog* dialog() const noexcept { return m_dialog; }

private:
    void populateDevices();
    void applyAudioMidiSettings();

    guik::ApplicationContext& m_app;
    ApplicationController& m_ctrl;
    std::function<void()> m_onLanguageChanged;
    std::function<void()> m_onCheckUpdates;

    guik::Dialog* m_dialog{nullptr};
    guik::AppearanceSettingsSection* m_appearance{nullptr};
    guik::Label* m_appearanceTitle{nullptr};
    guik::Label* m_audioTitle{nullptr};
    guik::FormField* m_devField{nullptr};
    guik::FormField* m_srField{nullptr};
    guik::FormField* m_bufField{nullptr};
    guik::FormField* m_midiField{nullptr};
    guik::FormField* m_langField{nullptr};
    guik::DropdownList* m_audioDeviceCombo{nullptr};
    guik::DropdownList* m_sampleRateCombo{nullptr};
    guik::DropdownList* m_bufferSizeCombo{nullptr};
    guik::DropdownList* m_midiPortCombo{nullptr};
    guik::DropdownList* m_langCombo{nullptr};
    guik::Checkbox* m_autoUpdateChk{nullptr};
    guik::Button* m_checkUpdateBtn{nullptr};

    std::vector<AudioDeviceInfo> m_audioDevices;
    std::vector<std::string> m_midiPorts;
};

/// Modal Effect Parameter Editor dialog (+ EqualizerGraph + Native OS VST3 UI Launcher!).
class APPUILIB_EXPORT EffectEditorDialogView {
public:
    EffectEditorDialogView(guik::ApplicationContext& app,
                           guik::Widget* overlayHost,
                           ApplicationController& ctrl,
                           guik::Window* ownerWindow = nullptr);
    ~EffectEditorDialogView();

    void openForNode(const ds::Uuid& fxNodeId);
    void close();

private:
    void openNativeVst3Window(const ds::Uuid& fxNodeId);
    void closeNativeVst3Window();

    guik::ApplicationContext& m_app;
    ApplicationController& m_ctrl;
    guik::Window* m_ownerWindow{nullptr};

    guik::Dialog* m_dialog{nullptr};
    guik::Widget* m_body{nullptr};
    ds::Uuid m_currentNodeId;
    size_t m_selectedEqBand{0};

    guik::Window* m_vstWindow{nullptr};
    std::shared_ptr<Vst3Host> m_activeVstHost;
    uint64_t m_vstPumpWatchId{0};
};

/// Modal Export Progress overlay driven by ExportWorker.
class APPUILIB_EXPORT ExportProgressModal {
public:
    ExportProgressModal(guik::ApplicationContext& app, guik::Widget* overlayHost);

    void showBusy(const std::string& title, const std::string& statusText);
    void close();

private:
    guik::ApplicationContext& m_app;
    guik::Dialog* m_dialog{nullptr};
    guik::Label* m_statusLabel{nullptr};
    guik::ProgressBar* m_progress{nullptr};
};

} // namespace ds::ui
