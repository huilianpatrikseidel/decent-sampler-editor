#include "ui/MainWindow.h"

#include <SDL3/SDL_scancode.h>

#include "common/I18n.h"
#include "core/AppSettings.h"
#include "core/ProjectSerializer.h"

#include "dse_version.hpp"

namespace ds::ui {

const char* MainWindow::appVersion() noexcept {
    return ds::appVersionString();
}

MainWindow::MainWindow(guik::ApplicationContext& app,
                       ApplicationController& ctrl,
                       bool headlessOffscreen)
    : m_app(app), m_ctrl(ctrl), m_headlessOffscreen(headlessOffscreen) {
    m_win = m_app.windows().createWindow({
        .title = "decent sampler editor",
        .size = {1440, 900},
        .min_size = {1024, 680},
        .chrome_mode = guik::WindowChromeMode::CustomStandard,
        .headless_offscreen = headlessOffscreen,
    });

    m_shell = std::make_unique<guik::AppWindowShell>(m_app, m_win, headlessOffscreen);

    auto* tb = m_win->titleBar();
    tb->setTitle("decent sampler editor");
    if (auto* sw = tb->workspaceSwitcher()) {
        sw->setWorkspaces({
            {"libraries", ds::tr("Workspace", "Libraries"), false, true},
            {"sampling", ds::tr("Workspace", "Sampling"), false, true},
            {"nodemap", ds::tr("Workspace", "NodeMap"), false, true},
            {"uidesigner", ds::tr("Workspace", "UiDesigner"), false, true},
            {"code", ds::tr("Workspace", "CodeEditor"), false, true},
        });
        sw->setActiveId(m_activeWorkspace, false);
        sw->onSelectionChanged.connect([this](std::string_view newId, std::string_view) {
            setActiveWorkspace(newId);
        });
    }

    auto* host = m_win->contentHost();
    host->style().direction = guik::FlexDirection::Column;
    host->style().flex_grow = 1.0f;

    // Studio multi-pane dock layout
    m_dock = host->emplaceChild<guik::WorkspaceDockLayout>(&m_app);
    m_dock->style().flex_grow = 1.0f;
    m_dock->setLeftWidth(196.0f);
    m_dock->setRightWidth(308.0f);
    m_dock->setBottomHeight(284.0f);

    // Create shared MessageDialog overlay on window root first so workspaces can confirm destructive actions
    m_messageDlg = m_win->rootWidget()->emplaceChild<guik::MessageDialog>(&m_app);

    // 1. Left Sidebar: Instrument Presets
    buildPresetsSidebar(m_dock->leftHost());

    // 2. Center Workspaces
    auto* center = m_dock->centerHost();
    m_libraryWs = std::make_unique<LibraryWorkspaceView>(
        m_app, center, m_ctrl,
        [this]() {
            refreshPresetsSidebar();
            setActiveWorkspace("sampling");
        },
        m_messageDlg,
        m_win);

    m_samplingWs = std::make_unique<SamplingWorkspaceView>(
        m_app, center, m_ctrl, m_selection, m_win);

    m_nodeMapWs = std::make_unique<NodeMapWorkspaceView>(
        m_app, center, m_ctrl, m_selection,
        [this](const ds::Uuid& fxId) {
            if (m_effectEditorDlg) m_effectEditorDlg->openForNode(fxId);
        });

    m_uiDesignerWs = std::make_unique<UiDesignerWorkspaceView>(
        m_app, center, m_ctrl, m_selection);

    m_codeWs = std::make_unique<CodeWorkspaceView>(
        m_app, center, m_ctrl,
        [this]() { exportDsPresetDialog(); },
        [this]() { exportDsBundleDialog(); },
        [this]() { exportSfzDialog(); });

    // 3. Right Tabbed Dock: Inspector, Explorer, Assets
    auto* rightInspectorHost = m_dock->addRightTab("inspector", ds::tr("Dock", "Inspector"));
    m_inspectorView = std::make_unique<PropertiesInspectorView>(
        m_app, rightInspectorHost, m_ctrl, m_selection, m_win,
        [this](const ds::Uuid& fxId) {
            if (m_effectEditorDlg) m_effectEditorDlg->openForNode(fxId);
        },
        [this]() {
            refreshStatusBar();
            if (m_libraryWs) m_libraryWs->refreshProjects();
        });

    auto* rightExplorerHost = m_dock->addRightTab("explorer", ds::tr("Dock", "Explorer"));
    m_explorerView = std::make_unique<ExplorerPanelView>(
        m_app, rightExplorerHost, m_ctrl, m_selection);

    auto* rightAssetsHost = m_dock->addRightTab("assets", ds::tr("Dock", "Assets"));
    m_assetsView = std::make_unique<AssetsPanelView>(
        m_app, rightAssetsHost, m_ctrl,
        [this](const std::string& elemType) {
            if (m_activeWorkspace != "uidesigner") {
                setActiveWorkspace("uidesigner");
            }
            if (m_uiDesignerWs) {
                m_uiDesignerWs->addComponentByType(elemType);
            }
        });

    // 4. Bottom Resizable/Collapsible Tabbed Dock (+ Per-Panel Expand for Sample/Mixer/Sequencer)
    auto* btmGroupHost = m_dock->addBottomTab("group", ds::tr("Dock", "Group"), false);
    m_groupPanel = std::make_unique<GroupSettingsPanelView>(
        m_app, btmGroupHost, m_ctrl, m_selection);

    auto* btmSampleHost = m_dock->addBottomTab("sample", ds::tr("Dock", "Sample"), true);
    m_samplePanel = std::make_unique<SampleEditorPanelView>(
        m_app, btmSampleHost, m_ctrl, m_selection);

    auto* btmMixerHost = m_dock->addBottomTab("mixer", ds::tr("Dock", "Mixer"), true);
    m_mixerPanel = std::make_unique<MixerPanelView>(
        m_app, btmMixerHost, m_ctrl, m_selection,
        [this](const ds::Uuid& fxId) {
            if (m_effectEditorDlg) m_effectEditorDlg->openForNode(fxId);
        });

    auto* btmModHost = m_dock->addBottomTab("modulators", ds::tr("Dock", "Modulators"), false);
    m_modulatorsPanel = std::make_unique<ModulatorsPanelView>(
        m_app, btmModHost, m_ctrl, m_selection);

    auto* btmMacrosHost = m_dock->addBottomTab("macros", ds::tr("Dock", "Macros"), false);
    m_macrosPanel = std::make_unique<MacrosPanelView>(
        m_app, btmMacrosHost, m_ctrl, m_selection);

    auto* btmSeqHost = m_dock->addBottomTab("sequencer", ds::tr("Dock", "Sequencer"), true);
    m_sequencerPanel = std::make_unique<SequencerPanelView>(
        m_app, btmSeqHost, m_ctrl, m_selection);

    // 5. StatusBar
    m_statusBar = host->emplaceChild<guik::StatusBar>(&m_app);

    // 6. Modal Dialog Overlays on window root
    m_settingsDlg = std::make_unique<SettingsDialogView>(
        m_app, m_win->rootWidget(), m_ctrl,
        [this]() { refreshLocalizedChrome(); },
        [this]() { if (m_shell) m_shell->checkForUpdates(/*silent=*/false); });
    m_effectEditorDlg = std::make_unique<EffectEditorDialogView>(
        m_app, m_win->rootWidget(), m_ctrl, m_win);
    m_exportModal = std::make_unique<ExportProgressModal>(
        m_app, m_win->rootWidget());

    // Dirty project close guard (guarded by weak alive flag rather than dereferencing m_win in ~MainWindow)
    {
        auto alive = m_alive;
        m_win->onBeforeClose.connect([this, alive](bool& allowClose) {
            if (!alive->load(std::memory_order_acquire)) {
                allowClose = true;
                return;
            }
            if (m_allowForceClose || !m_ctrl.getProjectManager()->isDirty()) {
                allowClose = true;
                return;
            }
            allowClose = false;
            m_messageDlg->showMessage(
                ds::tr("Dialog", "UnsavedTitle"),
                ds::tr("Dialog", "UnsavedBody"),
                guik::MessageButtons::SaveDiscardCancel,
                guik::MessageSeverity::Warning,
                [this](guik::MessageButton btn) {
                    if (btn == guik::MessageButton::Save) {
                        saveCurrentProject();
                        m_allowForceClose = true;
                        if (m_win) m_win->forceClose();
                    } else if (btn == guik::MessageButton::Discard) {
                        m_allowForceClose = true;
                        if (m_win) m_win->forceClose();
                    }
                });
        });
    }

    // Domain signals
    auto* pm = m_ctrl.getProjectManager();
    m_connections.push_back(ds::connectScoped(pm->onProjectDirtyChanged, [this](bool dirty) {
        if (m_win && m_win->titleBar()) {
            m_win->titleBar()->setDirtyIndicator(dirty);
            if (auto* sw = m_win->titleBar()->workspaceSwitcher()) {
                sw->setWorkspaceDirty(m_activeWorkspace, dirty);
            }
        }
        refreshStatusBar();
    }));

    m_connections.push_back(ds::connectScoped(pm->onProjectLoaded, [this]() {
        m_selection.clearAll();
        refreshPresetsSidebar();
        refreshStatusBar();
        if (m_codeWs) m_codeWs->refreshCode();
    }));

    // Auto-switch bottom dock to Sample tab when user selects a sample zone
    m_connections.push_back(ds::connectScoped(m_selection.onSelectionChanged, [this]() {
        if (m_selection.selectedZoneIndex() >= 0 && m_dock) {
            m_dock->setActiveBottomTab("sample");
        }
        refreshStatusBar();
    }));

    // Hybrid Armed-Poll Realtime Watch: runs UI maintenance (auto-save debounce + audio epoch GC),
    // ticks LevelMeters when signal is active or still decaying, and sleeps at <0.1% CPU when idle!
    m_realtimeWatchId = m_app.registerRealtimeWatch([this]() -> bool {
        m_ctrl.tickUiMaintenance();

        auto* ae = m_ctrl.getAudioEngine();
        const bool metersActive =
            (ae->masterMeterL() && ae->masterMeterL()->isActiveAbove(-90.0f)) ||
            (ae->masterMeterR() && ae->masterMeterR()->isActiveAbove(-90.0f));
        const bool seqActive = m_ctrl.getPlaybackSequencer() && m_ctrl.getPlaybackSequencer()->isPlaying();
        if (metersActive || seqActive) {
            m_meterDecayRemainingSec = 1.5f;
        } else if (m_meterDecayRemainingSec > 0.0f) {
            m_meterDecayRemainingSec = std::max(0.0f, m_meterDecayRemainingSec - 0.016f);
        }

        const bool keepAnimating = metersActive || seqActive || (m_meterDecayRemainingSec > 0.0f);
        if (keepAnimating && m_mixerPanel) {
            m_mixerPanel->tickMeters(0.016f);
        }
        return keepAnimating;
    });

    bindShortcuts();
    refreshLocalizedChrome();
    refreshPresetsSidebar();
    setActiveWorkspace(m_activeWorkspace);
    refreshStatusBar();

    if (!m_headlessOffscreen && !m_startupUpdateChecked && AppSettings::instance().autoCheckUpdates()) {
        m_startupUpdateChecked = true;
        if (m_shell) m_shell->checkForUpdates(/*silent=*/true);
    }
}

MainWindow::~MainWindow() {
    if (m_alive) {
        m_alive->store(false, std::memory_order_release);
    }
    if (m_realtimeWatchId != 0) {
        m_app.unregisterRealtimeWatch(m_realtimeWatchId);
    }
}

void MainWindow::buildPresetsSidebar(guik::Container* leftHost) {
    if (!leftHost) return;
    leftHost->style().direction = guik::FlexDirection::Column;
    leftHost->setPadding(guik::SpacingToken::Sm);
    leftHost->setGap(guik::SpacingToken::Xs);

    auto* header = leftHost->emplaceChild<guik::Widget>(&m_app);
    header->style().direction = guik::FlexDirection::Row;
    header->style().align_items = guik::AlignItems::Center;
    header->setGap(guik::SpacingToken::Xs);

    auto* title = header->emplaceChild<guik::Label>("Presets", &m_app);
    title->setRole(guik::TextRole::SectionTitle);
    title->style().flex_grow = 1.0f;

    auto* addBtn = header->emplaceChild<guik::Button>("", guik::ButtonVariant::Secondary, &m_app);
    addBtn->setIconOnly("plus", "Add Preset");
    addBtn->onClick.connect([this]() {
        auto* pm = m_ctrl.getProjectManager();
        if (auto* prm = pm->getPresetManager()) {
            prm->addPreset("Preset " + std::to_string(prm->getPresetCount() + 1));
            refreshPresetsSidebar();
        }
    });

    auto* delBtn = header->emplaceChild<guik::Button>("", guik::ButtonVariant::Ghost, &m_app);
    delBtn->setIconOnly("minus", "Remove Preset");
    delBtn->onClick.connect([this]() {
        auto* pm = m_ctrl.getProjectManager();
        if (auto* prm = pm->getPresetManager(); prm && prm->getPresetCount() > 1) {
            prm->removePreset(prm->getActivePresetIndex());
            refreshPresetsSidebar();
        }
    });

    m_presetList = leftHost->emplaceChild<guik::Listbox>(&m_app);
    m_presetList->style().flex_grow = 1.0f;
    m_presetList->setEmptyMessage("Default Preset");
    m_presetList->onSelectionChanged.connect([this](size_t idx) {
        if (auto* prm = m_ctrl.getProjectManager()->getPresetManager()) {
            if (static_cast<int>(idx) != prm->getActivePresetIndex()) {
                prm->switchPreset(static_cast<int>(idx));
            }
        }
    });
}

void MainWindow::refreshPresetsSidebar() {
    if (!m_presetList) return;
    auto* prm = m_ctrl.getProjectManager()->getPresetManager();
    if (!prm) return;
    std::vector<std::string> names;
    for (int i = 0; i < prm->getPresetCount(); ++i) {
        names.push_back(prm->getPresetName(i));
    }
    m_presetList->setItems(names);
    if (!names.empty()) {
        m_presetList->setSelectedIndex(
            static_cast<size_t>(std::clamp(prm->getActivePresetIndex(), 0, static_cast<int>(names.size()) - 1)),
            false);
    }
}

void MainWindow::setActiveWorkspace(std::string_view id) {
    m_activeWorkspace = std::string(id);

    if (m_win && m_win->titleBar() && m_win->titleBar()->workspaceSwitcher()) {
        m_win->titleBar()->workspaceSwitcher()->setActiveId(m_activeWorkspace, false);
    }

    if (m_libraryWs && m_libraryWs->root()) m_libraryWs->root()->setVisible(m_activeWorkspace == "libraries");
    if (m_samplingWs && m_samplingWs->root()) m_samplingWs->root()->setVisible(m_activeWorkspace == "sampling");
    if (m_nodeMapWs && m_nodeMapWs->root()) m_nodeMapWs->root()->setVisible(m_activeWorkspace == "nodemap");
    if (m_uiDesignerWs && m_uiDesignerWs->root()) m_uiDesignerWs->root()->setVisible(m_activeWorkspace == "uidesigner");
    if (m_codeWs && m_codeWs->root()) {
        const bool isCode = (m_activeWorkspace == "code");
        m_codeWs->root()->setVisible(isCode);
        if (isCode) m_codeWs->refreshCode();
    }

    if (m_dock) {
        // Exit any per-panel Expand mode cleanly across workspace switches (BUG-02)
        m_dock->setFocusMode(false);
        const bool inStudio = (m_activeWorkspace != "libraries");
        m_dock->setLeftVisible(inStudio);
        m_dock->setRightVisible(inStudio);
        const bool showBottom = inStudio && (m_activeWorkspace == "sampling" || m_pinBottomDock);
        m_dock->setBottomVisible(showBottom);
    }

    // Contextual right Inspector sync across workspace switches (BUG-24)
    if (auto* pm = m_ctrl.getProjectManager()) {
        if (m_activeWorkspace == "sampling") {
            if (!m_selection.selectedUiComponentId().isNull() || m_selection.selectedNodeId().isNull()) {
                ds::Uuid fallbackId;
                for (const auto& [nid, up] : pm->getAllNodes()) {
                    if (up && up->type == "SampleGroup") { fallbackId = nid; break; }
                }
                if (fallbackId.isNull()) {
                    for (const auto& [nid, up] : pm->getAllNodes()) {
                        if (up && up->type == "MasterOutput") { fallbackId = nid; break; }
                    }
                }
                if (!fallbackId.isNull()) m_selection.selectNode(fallbackId);
            }
        } else if (m_activeWorkspace == "uidesigner") {
            if (!m_selection.selectedNodeId().isNull() || m_selection.selectedZoneIndex() >= 0) {
                const auto& uis = pm->getAllUiComponents();
                if (!uis.empty()) {
                    m_selection.selectUiComponent(uis.begin()->first);
                } else {
                    m_selection.clearAll();
                }
            }
        }
    }

    refreshStatusBar();
    if (m_win) m_win->requestRepaint();
}

void MainWindow::openStartupFile(const std::string& filePath) {
    if (filePath.empty() || !m_libraryWs) return;
    if (m_libraryWs->importFileFromPath(filePath)) {
        refreshPresetsSidebar();
        setActiveWorkspace("sampling");
    }
}

void MainWindow::saveCurrentProject() {
    auto* pm = m_ctrl.getProjectManager();
    if (!pm) return;
    if (pm->getCurrentProjectId() <= 0) {
        const std::string json = ProjectSerializer::saveProject(pm);
        const int newId = m_ctrl.getDatabaseManager()->addProject(
            pm->getCurrentProjectName().empty() ? "Untitled Instrument" : pm->getCurrentProjectName(),
            "", json);
        if (newId > 0) pm->setCurrentProjectId(newId);
    }
    pm->saveProject();
    if (m_libraryWs) m_libraryWs->refreshProjects();
    refreshStatusBar();
}

void MainWindow::refreshStatusBar() {
    if (!m_statusBar) return;
    const auto* pm = m_ctrl.getProjectManager();
    const auto* ae = m_ctrl.getAudioEngine();
    const std::string proj = pm->getCurrentProjectName().empty() ? "Untitled" : pm->getCurrentProjectName();
    const std::string dirtyTag = " • " + ds::tr("Status", pm->isDirty() ? "Modified" : "Saved");
    m_statusBar->setLeftText(proj + dirtyTag +
                             " | " + ds::tr("Status", "Nodes") + ": " + std::to_string(pm->getAllNodes().size()) +
                             " | " + ds::tr("Status", "UiControls") + ": " + std::to_string(pm->getAllUiComponents().size()));

    if (!m_ctrl.isAudioReady() || !ae) {
        m_statusBar->setRightText(ds::tr("Status", "NoAudio"));
    } else {
        const std::string dev = ae->currentDeviceName().empty()
            ? ds::tr("Status", "AudioReady")
            : ae->currentDeviceName();
        m_statusBar->setRightText(dev + " @ " + std::to_string(ae->currentSampleRate()) + " Hz");
    }
}

void MainWindow::refreshLocalizedChrome() {
    if (m_win && m_win->titleBar()) {
        if (auto* sw = m_win->titleBar()->workspaceSwitcher()) {
            const bool dirty = m_ctrl.getProjectManager() && m_ctrl.getProjectManager()->isDirty();
            sw->setWorkspaces({
                {"libraries", ds::tr("Workspace", "Libraries"), m_activeWorkspace == "libraries" && dirty, true},
                {"sampling", ds::tr("Workspace", "Sampling"), m_activeWorkspace == "sampling" && dirty, true},
                {"nodemap", ds::tr("Workspace", "NodeMap"), m_activeWorkspace == "nodemap" && dirty, true},
                {"uidesigner", ds::tr("Workspace", "UiDesigner"), m_activeWorkspace == "uidesigner" && dirty, true},
                {"code", ds::tr("Workspace", "CodeEditor"), m_activeWorkspace == "code" && dirty, true},
            });
            sw->setActiveId(m_activeWorkspace, false);
        }
    }

    if (m_shell) {
        m_shell->setMenus(
            {ds::tr("Menu", "File"), ds::tr("Menu", "Edit"), ds::tr("Menu", "View"),
             ds::tr("Menu", "Export"), ds::tr("Menu", "Help")},
            [this](size_t idx) { return buildMenuItems(idx); });

        m_shell->setSettingsAction(ds::tr("Action", "Settings"), [this]() {
            if (m_settingsDlg) m_settingsDlg->open();
        });

        guik::AboutDialogDesc about;
        about.app_name = "decent sampler editor";
        about.subtitle = ds::tr("About", "Subtitle");
        about.version_text = std::string("v") + ds::appVersionString();
        about.engine_tag = {};
        about.copyright_text = "© 2026 Huilian Patrik Seidel";
        about.license_text = "GNU LGPL v3";
        about.version_label = ds::tr("About", "Version");
        about.copyright_label = ds::tr("About", "Copyright");
        about.license_label = ds::tr("About", "License");
        about.app_license_body =
            "Decent Sampler Editor — GNU Lesser General Public License (LGPL) Version 3\n"
            "Copyright (C) 2026 Huilian Patrik Seidel.\n\n"
            "This program is free software: you can redistribute it and/or modify it under the terms of the GNU Lesser General Public License as published by the Free Software Foundation, version 3 of the License, or (at your option) any later version.\n\n"
            "This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU Lesser General Public License (LICENSE) bundled with this distribution.";
        about.third_party = {
            {"miniaudio", "0.11", "Public Domain / MIT-0", "Copyright (c) David Reid", ds::tr("About", "Audio playback & I/O backend")},
            {"FFTConvolver", "1.0", "MIT", "Copyright (c) 2017 HiFi-LoFi", ds::tr("About", "Partitioned FFT convolution reverb engine")},
            {"SQLite", "3.x", "Public Domain", "Hipp, Wyrick & Company, Inc.", ds::tr("About", "Embedded local project database")},
            {"RtMidi", "6.0", "MIT", "Copyright (c) 2003-2023 Gary P. Scavone", ds::tr("About", "Cross-platform realtime MIDI input")},
            {"miniz", "3.0", "MIT", "Copyright (c) Rich Geldreich / RAD Game Tools", ds::tr("About", "ZIP packaging for .dslibrary export")},
            {"concurrentqueue", "1.0", "Simplified BSD / Boost", "Copyright (c) Cameron Desrochers", ds::tr("About", "Lock-free MPMC audio/UI queues")},
            {"Steinberg VST3 SDK", "3.7", "GPL v3 / Steinberg SDK", "Copyright (c) 2024 Steinberg Media Technologies GmbH", ds::tr("About", "VST3 plugin hosting & bundled DSP modules")},
            {"stb_image", "Public Domain", "MIT / Public Domain (Unlicense)", "Sean Barrett", ds::tr("About", "Image decode for instrument panels")},
        };
        about.close_label = ds::tr("Dialog", "Close");
        about.tab_about_label = ds::tr("About", "TabAbout");
        about.tab_third_party_label = ds::tr("About", "TabThirdParty");
        about.tab_licenses_label = ds::tr("About", "TabLicenses");
        m_shell->setAboutInfo(std::move(about));

        guik::UpdateConfig updCfg;
        updCfg.app_slug = "DecentSamplerEditor";
        updCfg.app_name = "Decent Sampler Editor";
        updCfg.current_version = ds::appVersionString();
#ifdef DSE_UPDATE_MANIFEST_URL
        updCfg.manifest_url = DSE_UPDATE_MANIFEST_URL;
#endif
#ifdef DSE_APP_ID
        updCfg.flatpak_app_id = DSE_APP_ID;
#endif
        updCfg.user_agent = std::string("DecentSamplerEditor/") + ds::appVersionString();
        updCfg.get_skipped_version = []() { return AppSettings::instance().skippedUpdateVersion(); };
        updCfg.set_skipped_version = [](const std::string& v) { AppSettings::instance().setSkippedUpdateVersion(v); };
        updCfg.on_request_app_quit = [this]() { if (m_win) m_win->requestClose(); };

        guik::UpdateDialogLabels updLbl;
        updLbl.title = ds::tr("Update", "Title");
        updLbl.checking_title = ds::tr("Update", "CheckingTitle");
        updLbl.up_to_date_title = ds::tr("Update", "UpToDateTitle");
        updLbl.up_to_date_body = ds::tr("Update", "UpToDateBody");
        updLbl.available_subtitle = ds::tr("Update", "AvailableSubtitle");
        updLbl.error_title = ds::tr("Update", "ErrorTitle");
        updLbl.current_version_label = ds::tr("Update", "CurrentVersion");
        updLbl.new_version_label = ds::tr("Update", "NewVersion");
        updLbl.whats_new_label = ds::tr("Update", "WhatsNew");
        updLbl.btn_release_notes = ds::tr("Update", "ReleaseNotes");
        updLbl.downloading_label = ds::tr("Update", "Downloading");
        updLbl.verifying_label = ds::tr("Update", "Verifying");
        updLbl.installing_label = ds::tr("Update", "Installing");
        updLbl.flatpak_hint = ds::tr("Update", "FlatpakHint");
        updLbl.btn_download_install = ds::tr("Update", "DownloadInstall");
        updLbl.btn_open_flathub = ds::tr("Update", "OpenFlathub");
        updLbl.btn_copy_cmd = ds::tr("Update", "CopyCommand");
        updLbl.btn_copied = ds::tr("Update", "Copied");
        updLbl.btn_skip = ds::tr("Update", "SkipVersion");
        updLbl.btn_later = ds::tr("Update", "Later");
        updLbl.btn_cancel = ds::tr("Dialog", "Cancel");
        updLbl.btn_close = ds::tr("Dialog", "Close");
        m_shell->setUpdateConfig(std::move(updCfg), std::move(updLbl));
    }

    if (m_libraryWs) m_libraryWs->refreshLocalization();
    if (m_samplingWs) m_samplingWs->refreshLocalization();
    if (m_nodeMapWs) m_nodeMapWs->refreshLocalization();
    if (m_uiDesignerWs) m_uiDesignerWs->refreshLocalization();
    if (m_codeWs) m_codeWs->refreshLocalization();
    if (m_inspectorView) m_inspectorView->scheduleRefresh();
    if (m_explorerView) m_explorerView->refreshLocalization();
    if (m_assetsView) m_assetsView->refresh();
    if (m_groupPanel) m_groupPanel->refreshLocalization();
    if (m_samplePanel) m_samplePanel->refreshLocalization();
    if (m_mixerPanel) m_mixerPanel->refreshLocalization();
    if (m_modulatorsPanel) m_modulatorsPanel->refreshLocalization();
    if (m_macrosPanel) m_macrosPanel->refreshLocalization();
    if (m_sequencerPanel) m_sequencerPanel->refreshLocalization();
    if (m_settingsDlg) m_settingsDlg->refreshLocalization();

    refreshStatusBar();
}

std::vector<guik::MenuItem> MainWindow::buildMenuItems(size_t menuIdx) {
    auto* undo = m_ctrl.getProjectManager()->getUndoStack();
    switch (menuIdx) {
        case 0: // File
            return {
                {"new_proj", ds::tr("Action", "NewProject"), "Ctrl+N", {}, true, false, false, {}, [this]() {
                    m_ctrl.getProjectManager()->createNewProject("Untitled Instrument");
                    setActiveWorkspace("sampling");
                }},
                {"open_lib", ds::tr("Action", "OpenProject"), "Ctrl+1", {}, true, false, false, {}, [this]() {
                    setActiveWorkspace("libraries");
                }},
                {"import_ds", "Import .dspreset / .dslibrary...", "", {}, true, false, false, {}, [this]() {
                    importDsPresetDialog();
                }},
                {"save_proj", ds::tr("Action", "Save"), "Ctrl+S", {}, true, false, false, {}, [this]() {
                    saveCurrentProject();
                }},
                {"sep1", "", "", {}, true, false, true, {}, nullptr},
                {"prefs", ds::tr("Action", "Settings"), "Ctrl+,", {}, true, false, false, {}, [this]() {
                    if (m_settingsDlg) m_settingsDlg->open();
                }},
                {"sep2", "", "", {}, true, false, true, {}, nullptr},
                {"exit", ds::tr("Action", "Exit"), "Alt+F4", {}, true, false, false, {}, [this]() {
                    if (m_win) m_win->requestClose();
                }}
            };
        case 1: // Edit
            return {
                {"undo", ds::tr("Action", "Undo") + (undo->undoText().empty() ? "" : (" " + undo->undoText())), "Ctrl+Z", {}, undo->canUndo(), false, false, {}, [this]() {
                    m_ctrl.getProjectManager()->getUndoStack()->undo();
                }},
                {"redo", ds::tr("Action", "Redo") + (undo->redoText().empty() ? "" : (" " + undo->redoText())), "Ctrl+Y", {}, undo->canRedo(), false, false, {}, [this]() {
                    m_ctrl.getProjectManager()->getUndoStack()->redo();
                }}
            };
        case 2: // View
            return {
                {"ws_lib", ds::tr("Workspace", "Libraries"), "Ctrl+1", {}, true, m_activeWorkspace == "libraries", false, {}, [this]() { setActiveWorkspace("libraries"); }},
                {"ws_smp", ds::tr("Workspace", "Sampling"), "Ctrl+2", {}, true, m_activeWorkspace == "sampling", false, {}, [this]() { setActiveWorkspace("sampling"); }},
                {"ws_map", ds::tr("Workspace", "NodeMap"), "Ctrl+3", {}, true, m_activeWorkspace == "nodemap", false, {}, [this]() { setActiveWorkspace("nodemap"); }},
                {"ws_ui", ds::tr("Workspace", "UiDesigner"), "Ctrl+4", {}, true, m_activeWorkspace == "uidesigner", false, {}, [this]() { setActiveWorkspace("uidesigner"); }},
                {"ws_code", ds::tr("Workspace", "CodeEditor"), "Ctrl+5", {}, true, m_activeWorkspace == "code", false, {}, [this]() { setActiveWorkspace("code"); }},
                {"sep_v", "", "", {}, true, false, true, {}, nullptr},
                {"pin_dock", "Pin Bottom Dock Across Workspaces", "", {}, true, m_pinBottomDock, false, {}, [this]() {
                    m_pinBottomDock = !m_pinBottomDock;
                    if (m_dock && m_activeWorkspace != "libraries") {
                        m_dock->setBottomVisible(m_activeWorkspace == "sampling" || m_pinBottomDock);
                    }
                }},
                {"mixer_drawer", "Open Mixer Panel", "M", {}, true, false, false, {}, [this]() {
                    if (m_activeWorkspace == "libraries") setActiveWorkspace("sampling");
                    if (m_dock) {
                        m_dock->setBottomVisible(true);
                        m_dock->setActiveBottomTab("mixer");
                    }
                }},
                {"focus_mode", "Expand / Restore Active Panel", "F11", {}, m_dock && m_dock->isBottomExpandable(), m_dock && m_dock->isFocusMode(), false, {}, [this]() {
                    if (m_dock && m_dock->isBottomExpandable()) m_dock->setFocusMode(!m_dock->isFocusMode());
                }}
            };
        case 3: // Export
            return {
                {"exp_dspreset", ds::tr("Action", "ExportDsPreset"), "", {}, true, false, false, {}, [this]() { exportDsPresetDialog(); }},
                {"exp_dslibrary", ds::tr("Action", "ExportDsBundle"), "", {}, true, false, false, {}, [this]() { exportDsBundleDialog(); }},
                {"exp_sfz", ds::tr("Action", "ExportSfz"), "", {}, true, false, false, {}, [this]() { exportSfzDialog(); }}
            };
        case 4: // Help
            return {
                {"shortcuts", "Keyboard Shortcuts", "", {}, true, false, false, {}, [this]() {
                    if (m_messageDlg) {
                        m_messageDlg->showMessage(
                            "Keyboard Shortcuts",
                            "Ctrl+N: New Project\n"
                            "Ctrl+S: Save Project\n"
                            "Ctrl+Z / Ctrl+Y: Undo / Redo\n"
                            "Ctrl+1..5: Switch Workspace\n"
                            "Ctrl+,: Preferences\n"
                            "M: Jump to Mixer Panel\n"
                            "F11: Expand / Restore Sample, Mixer, or Sequencer",
                            guik::MessageButtons::Ok,
                            guik::MessageSeverity::Info);
                    }
                }},
                {"ds_ref", "Decent Sampler XML Reference", "", {}, true, false, false, {}, [this]() {
                    if (m_messageDlg) {
                        m_messageDlg->showMessage(
                            "Decent Sampler XML Quick Reference",
                            "Root: <DecentSampler minVersion=\"1.0.0\">\n"
                            "Audio: <groups><group><sample path=\"Samples/...\" loNote=\"...\" hiNote=\"...\" rootNote=\"...\"/></group></groups>\n"
                            "FX & Buses: <effects>, <buses><bus busVolume=\"...\"/></buses>\n"
                            "UI: <ui bgImage=\"Images/...\" width=\"812\" height=\"375\"><tab><control .../><button .../></tab></ui>\n"
                            "Modulation: <modulators><lfo ...><binding .../></lfo></modulators>\n"
                            "Sequencer: <noteSequences><sequence ...><note .../></sequence></noteSequences>",
                            guik::MessageButtons::Ok,
                            guik::MessageSeverity::Info);
                    }
                }},
                {"sep_h", "", "", {}, true, false, true, {}, nullptr},
                {"check_updates", ds::tr("Action", "CheckUpdates"), "", {}, true, false, false, {}, [this]() {
                    if (m_shell) m_shell->checkForUpdates(/*silent=*/false);
                }},
                {"about", ds::tr("Action", "About"), "", {}, true, false, false, {}, [this]() {
                    if (m_shell) m_shell->openAbout();
                }}
            };
        default:
            return {};
    }
}

void MainWindow::bindShortcuts() {
    auto& sc = m_app.shortcuts();
    auto bind = [&](std::string id, std::string lbl, uint32_t scCode, guik::KeyMod mod, std::function<void()> fn) {
        sc.bind(guik::ShortcutEntry{
            std::move(id),
            std::move(lbl),
            guik::ShortcutChord{scCode, mod},
            guik::ShortcutScope::ActiveWindow,
            [f = std::move(fn)]() -> bool {
                f();
                return true;
            }
        });
    };

    bind("dse.new_project", "New Project", SDL_SCANCODE_N, guik::KeyMod::Ctrl, [this]() {
        m_ctrl.getProjectManager()->createNewProject("Untitled Instrument");
        setActiveWorkspace("sampling");
    });
    bind("dse.save_project", "Save Project", SDL_SCANCODE_S, guik::KeyMod::Ctrl, [this]() {
        saveCurrentProject();
    });
    bind("dse.undo", "Undo", SDL_SCANCODE_Z, guik::KeyMod::Ctrl, [this]() {
        m_ctrl.getProjectManager()->getUndoStack()->undo();
    });
    bind("dse.redo", "Redo", SDL_SCANCODE_Y, guik::KeyMod::Ctrl, [this]() {
        m_ctrl.getProjectManager()->getUndoStack()->redo();
    });
    bind("dse.redo_shift", "Redo", SDL_SCANCODE_Z, guik::KeyMod::Ctrl | guik::KeyMod::Shift, [this]() {
        m_ctrl.getProjectManager()->getUndoStack()->redo();
    });
    bind("dse.ws_libraries", "Libraries Workspace", SDL_SCANCODE_1, guik::KeyMod::Ctrl, [this]() {
        setActiveWorkspace("libraries");
    });
    bind("dse.ws_sampling", "Sampling Workspace", SDL_SCANCODE_2, guik::KeyMod::Ctrl, [this]() {
        setActiveWorkspace("sampling");
    });
    bind("dse.ws_nodemap", "Node Map Workspace", SDL_SCANCODE_3, guik::KeyMod::Ctrl, [this]() {
        setActiveWorkspace("nodemap");
    });
    bind("dse.ws_uidesigner", "UI Designer Workspace", SDL_SCANCODE_4, guik::KeyMod::Ctrl, [this]() {
        setActiveWorkspace("uidesigner");
    });
    bind("dse.ws_code", "Code Workspace", SDL_SCANCODE_5, guik::KeyMod::Ctrl, [this]() {
        setActiveWorkspace("code");
    });
    bind("dse.settings", "Preferences", SDL_SCANCODE_COMMA, guik::KeyMod::Ctrl, [this]() {
        if (m_settingsDlg) m_settingsDlg->open();
    });
    bind("dse.focus_mode", "Expand / Restore Panel", SDL_SCANCODE_F11, guik::KeyMod::None, [this]() {
        if (m_dock && m_dock->isBottomExpandable()) m_dock->setFocusMode(!m_dock->isFocusMode());
    });
    bind("dse.mixer_drawer", "Mixer Panel", SDL_SCANCODE_M, guik::KeyMod::None, [this]() {
        if (m_activeWorkspace == "libraries") setActiveWorkspace("sampling");
        if (m_dock) {
            m_dock->setBottomVisible(true);
            m_dock->setActiveBottomTab("mixer");
        }
    });
}

void MainWindow::exportDsPresetDialog() {
    guik::FileDialogs::saveFile(
        m_app, m_win,
        {{"Decent Sampler Preset (.dspreset)", "dspreset"}},
        m_ctrl.getProjectManager()->getCurrentProjectName() + ".dspreset",
        [this](std::string path) {
            if (!path.empty()) {
                runExportToFile(ExportWorker::ExportType::DecentSamplerPreset, path, "Exporting .dspreset...");
            }
        });
}

void MainWindow::exportDsBundleDialog() {
    guik::FileDialogs::saveFile(
        m_app, m_win,
        {{"Decent Sampler Library (.dslibrary)", "dslibrary"}, {"Decent Sampler Bundle (.dsbundle)", "dsbundle"}},
        m_ctrl.getProjectManager()->getCurrentProjectName() + ".dslibrary",
        [this](std::string path) {
            if (!path.empty()) {
                runExportToFile(ExportWorker::ExportType::DecentSampler, path, "Packaging .dslibrary bundle...");
            }
        });
}

void MainWindow::exportSfzDialog() {
    guik::FileDialogs::saveFile(
        m_app, m_win,
        {{"SFZ Instrument (.sfz)", "sfz"}},
        m_ctrl.getProjectManager()->getCurrentProjectName() + ".sfz",
        [this](std::string path) {
            if (!path.empty()) {
                runExportToFile(ExportWorker::ExportType::SFZ, path, "Exporting .sfz instrument...");
            }
        });
}

void MainWindow::importDsPresetDialog() {
    if (m_libraryWs) {
        m_libraryWs->importFromDiskDialog();
    }
}

void MainWindow::runExportToFile(ExportWorker::ExportType type, const std::string& outputPath, const std::string& label) {
    if (m_exportModal) m_exportModal->showBusy(ds::tr("Dialog", "ExportTitle"), label);
    if (m_shell) m_shell->setTaskbarProgress(guik::TaskbarProgressState::Indeterminate);

    m_activeExport = std::make_unique<ExportWorker>(type, m_ctrl.getProjectManager(), outputPath, nullptr);
    auto alive = m_alive;
    m_activeExport->onFinished.connect([this, alive, outputPath](bool ok, std::string err) {
        m_app.post([this, alive, ok, err, outputPath]() {
            if (!alive->load(std::memory_order_acquire)) return;
            if (m_exportModal) m_exportModal->close();
            if (m_shell) m_shell->setTaskbarProgress(guik::TaskbarProgressState::None);
            if (m_messageDlg) {
                m_messageDlg->showMessage(
                    ds::tr("Dialog", ok ? "ExportComplete" : "ExportFailed"),
                    ok ? outputPath : err,
                    guik::MessageButtons::Ok,
                    ok ? guik::MessageSeverity::Info : guik::MessageSeverity::Danger);
            }
        });
    });
    m_activeExport->startAsync();
}

} // namespace ds::ui
