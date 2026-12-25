#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <guik/guik.hpp>

#include "common/Signal.h"
#include "core/ApplicationController.h"
#include "export/ExportWorker.h"
#include "ui/AppUiLibExport.h"
#include "ui/SelectionState.h"
#include "ui/views/CodeWorkspaceView.h"
#include "ui/views/DialogsView.h"
#include "ui/views/GroupSettingsPanelView.h"
#include "ui/views/LibraryWorkspaceView.h"
#include "ui/views/MixerPanelView.h"
#include "ui/views/ModulatorsPanelView.h"
#include "ui/views/NodeMapWorkspaceView.h"
#include "ui/views/PropertiesInspectorView.h"
#include "ui/views/SampleEditorPanelView.h"
#include "ui/views/SamplingWorkspaceView.h"
#include "ui/views/UiDesignerWorkspaceView.h"

namespace ds::ui {

/// Top-level Gauderio UI Kit application window for Decent Sampler Editor.
/// Zero hardcoded colors, zero hardcoded font sizes, zero custom onRender overrides.
class APPUILIB_EXPORT MainWindow {
public:
    MainWindow(guik::ApplicationContext& app,
               ApplicationController& ctrl,
               bool headlessOffscreen = false);
    ~MainWindow();

    MainWindow(const MainWindow&) = delete;
    MainWindow& operator=(const MainWindow&) = delete;

    [[nodiscard]] static const char* appVersion() noexcept;
    [[nodiscard]] guik::Window* window() const noexcept { return m_win; }
    [[nodiscard]] guik::AppWindowShell* shell() const noexcept { return m_shell.get(); }
    [[nodiscard]] guik::WorkspaceDockLayout* dockLayout() const noexcept { return m_dock; }
    [[nodiscard]] const std::string& activeWorkspaceId() const noexcept { return m_activeWorkspace; }
    [[nodiscard]] SelectionState& selection() noexcept { return m_selection; }

    [[nodiscard]] LibraryWorkspaceView* libraryView() const noexcept { return m_libraryWs.get(); }
    [[nodiscard]] SamplingWorkspaceView* samplingView() const noexcept { return m_samplingWs.get(); }
    [[nodiscard]] NodeMapWorkspaceView* nodeMapView() const noexcept { return m_nodeMapWs.get(); }
    [[nodiscard]] UiDesignerWorkspaceView* uiDesignerView() const noexcept { return m_uiDesignerWs.get(); }
    [[nodiscard]] CodeWorkspaceView* codeView() const noexcept { return m_codeWs.get(); }

    [[nodiscard]] PropertiesInspectorView* inspectorView() const noexcept { return m_inspectorView.get(); }
    [[nodiscard]] MixerPanelView* mixerPanel() const noexcept { return m_mixerPanel.get(); }
    [[nodiscard]] ModulatorsPanelView* modulatorsPanel() const noexcept { return m_modulatorsPanel.get(); }
    [[nodiscard]] MacrosPanelView* macrosPanel() const noexcept { return m_macrosPanel.get(); }
    [[nodiscard]] SequencerPanelView* sequencerPanel() const noexcept { return m_sequencerPanel.get(); }
    [[nodiscard]] SampleEditorPanelView* samplePanel() const noexcept { return m_samplePanel.get(); }
    [[nodiscard]] GroupSettingsPanelView* groupPanel() const noexcept { return m_groupPanel.get(); }

    void setActiveWorkspace(std::string_view id);
    void openStartupFile(const std::string& filePath);
    void saveCurrentProject();
    void refreshPresetsSidebar();
    void refreshStatusBar();
    void refreshLocalizedChrome();

private:
    std::vector<guik::MenuItem> buildMenuItems(size_t menuIdx);
    void bindShortcuts();
    void buildPresetsSidebar(guik::Container* leftHost);
    void exportDsPresetDialog();
    void exportDsBundleDialog();
    void exportSfzDialog();
    void importDsPresetDialog();
    void runExportToFile(ExportWorker::ExportType type, const std::string& outputPath, const std::string& label);

    guik::ApplicationContext& m_app;
    ApplicationController& m_ctrl;
    SelectionState m_selection;

    guik::Window* m_win{nullptr};
    std::unique_ptr<guik::AppWindowShell> m_shell;
    guik::WorkspaceDockLayout* m_dock{nullptr};
    guik::StatusBar* m_statusBar{nullptr};
    guik::Listbox* m_presetList{nullptr};
    guik::Label* m_presetsTitleLabel{nullptr};

    std::unique_ptr<LibraryWorkspaceView> m_libraryWs;
    std::unique_ptr<SamplingWorkspaceView> m_samplingWs;
    std::unique_ptr<NodeMapWorkspaceView> m_nodeMapWs;
    std::unique_ptr<UiDesignerWorkspaceView> m_uiDesignerWs;
    std::unique_ptr<CodeWorkspaceView> m_codeWs;

    std::unique_ptr<PropertiesInspectorView> m_inspectorView;
    std::unique_ptr<ExplorerPanelView> m_explorerView;
    std::unique_ptr<AssetsPanelView> m_assetsView;

    std::unique_ptr<GroupSettingsPanelView> m_groupPanel;
    std::unique_ptr<SampleEditorPanelView> m_samplePanel;
    std::unique_ptr<MixerPanelView> m_mixerPanel;
    std::unique_ptr<ModulatorsPanelView> m_modulatorsPanel;
    std::unique_ptr<MacrosPanelView> m_macrosPanel;
    std::unique_ptr<SequencerPanelView> m_sequencerPanel;

    std::unique_ptr<SettingsDialogView> m_settingsDlg;
    std::unique_ptr<EffectEditorDialogView> m_effectEditorDlg;
    std::unique_ptr<ExportProgressModal> m_exportModal;
    guik::MessageDialog* m_messageDlg{nullptr};

    std::unique_ptr<ExportWorker> m_activeExport;
    std::string m_activeWorkspace{"sampling"};
    bool m_pinBottomDock{false};
    uint64_t m_realtimeWatchId{0};
    float m_meterDecayRemainingSec{0.0f};
    bool m_allowForceClose{false};
    bool m_headlessOffscreen{false};
    bool m_startupUpdateChecked{false};
    std::shared_ptr<std::atomic<bool>> m_alive{std::make_shared<std::atomic<bool>>(true)};
    std::vector<ds::ScopedConnection> m_connections;
};

} // namespace ds::ui
