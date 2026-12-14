#include "ui/views/DialogsView.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

#include <SDL3/SDL_video.h>

#include "commands/ModifyPropertyCommand.h"
#include "common/FxFaceplate.h"
#include "common/I18n.h"
#include "core/AppSettings.h"

namespace ds::ui {

namespace {

constexpr std::array<int, 4> kSampleRates = {44100, 48000, 88200, 96000};
constexpr std::array<int, 5> kBufferSizes = {0, 128, 256, 512, 1024};
const std::vector<std::string> kLanguages = {"system", "en-US", "pt-BR"};
const std::vector<std::string> kLanguageLabels = {"System Default", "English (en-US)", "Português (pt-BR)"};
const std::vector<std::string> kFilterTypes = {"LowPass", "HighPass", "BandPass", "Notch"};
const std::vector<std::string> kGainUnits = {"decibels", "linear"};
const std::vector<std::string> kStereoAlgos = {"adt", "haas", "chorus"};
const std::vector<std::string> kEqBandTypes = {"LowShelf", "Peak", "HighShelf", "LowPass", "HighPass"};

nlohmann::json bandsToJson(const std::vector<EqBand>& bands) {
    nlohmann::json arr = nlohmann::json::array();
    for (const auto& b : bands) arr.push_back(b.toJson());
    return arr;
}

size_t indexOfString(const std::vector<std::string>& opts, const std::string& val) {
    for (size_t i = 0; i < opts.size(); ++i) {
        if (opts[i] == val) return i;
    }
    return 0;
}

/// Analytical EQ magnitude evaluator (dB at freq_hz) for guik::EqualizerGraph display (UI-only!).
float evalEqResponseDb(const std::vector<EqBand>& bands, float freqHz) {
    float totalDb = 0.0f;
    const float logF = std::log2(std::max(freqHz, 10.0f));
    for (const auto& b : bands) {
        const float logB = std::log2(std::max(static_cast<float>(b.freq), 10.0f));
        const float dist = logF - logB;
        const float q = std::max(0.25f, static_cast<float>(b.q));
        if (b.type == "LowShelf") {
            const float s = 1.0f / (1.0f + std::exp(dist * 3.0f * q));
            totalDb += static_cast<float>(b.gain) * s;
        } else if (b.type == "HighShelf") {
            const float s = 1.0f / (1.0f + std::exp(-dist * 3.0f * q));
            totalDb += static_cast<float>(b.gain) * s;
        } else {
            const float bw = 1.0f / q;
            totalDb += static_cast<float>(b.gain) * std::exp(-(dist * dist) / (2.0f * bw * bw));
        }
    }
    return totalDb;
}

} // namespace

// ============================================================================
// SettingsDialogView
// ============================================================================
SettingsDialogView::SettingsDialogView(guik::ApplicationContext& app,
                                       guik::Widget* overlayHost,
                                       ApplicationController& ctrl,
                                       std::function<void()> onLanguageChanged,
                                       std::function<void()> onCheckUpdates)
    : m_app(app)
    , m_ctrl(ctrl)
    , m_onLanguageChanged(std::move(onLanguageChanged))
    , m_onCheckUpdates(std::move(onCheckUpdates)) {
    m_dialog = overlayHost->emplaceChild<guik::Dialog>(ds::tr("Dialog", "SettingsTitle"), &m_app);
    m_dialog->setDialogSize(560.0f, 580.0f);
    m_dialog->setButtons(ds::tr("Dialog", "ApplyClose"), ds::tr("Dialog", "Cancel"));

    auto* scroll = m_dialog->bodyHost()->emplaceChild<guik::ScrollView>(&m_app);
    scroll->style().flex_grow = 1.0f;
    scroll->style().min_height = 0.0f;

    auto* content = scroll->emplaceChild<guik::Widget>(&m_app);
    content->style().direction = guik::FlexDirection::Column;
    content->setPadding(guik::SpacingToken::Sm);
    content->setGap(guik::SpacingToken::Md);

    // 1. Framework Appearance Section (single source of truth in guik!)
    m_appearanceTitle = content->emplaceChild<guik::Label>(ds::tr("Settings", "Appearance"), &m_app);
    m_appearanceTitle->setRole(guik::TextRole::SectionTitle);

    m_appearance = content->emplaceChild<guik::AppearanceSettingsSection>(&m_app);
    m_appearance->setThemeMode(AppSettings::instance().theme(), false);
    m_appearance->onThemeModeChanged.connect([](std::string_view mode) {
        AppSettings::instance().setTheme(mode);
    });

    content->emplaceChild<guik::Divider>(false, &m_app);

    // 2. Audio & MIDI Engine Section
    m_audioTitle = content->emplaceChild<guik::Label>(ds::tr("Settings", "AudioMidi"), &m_app);
    m_audioTitle->setRole(guik::TextRole::SectionTitle);

    m_devField = content->emplaceChild<guik::FormField>(ds::tr("Settings", "AudioDevice"), guik::FormFieldLayout::Row, &m_app);
    m_devField->setLabelWidth(150.0f);
    m_audioDeviceCombo = m_devField->setControl<guik::DropdownList>(&m_app);

    m_srField = content->emplaceChild<guik::FormField>(ds::tr("Settings", "SampleRate"), guik::FormFieldLayout::Row, &m_app);
    m_srField->setLabelWidth(150.0f);
    m_sampleRateCombo = m_srField->setControl<guik::DropdownList>(&m_app);
    m_sampleRateCombo->setOptions({"44100 Hz", "48000 Hz", "88200 Hz", "96000 Hz"});

    m_bufField = content->emplaceChild<guik::FormField>(ds::tr("Settings", "BufferSize"), guik::FormFieldLayout::Row, &m_app);
    m_bufField->setLabelWidth(150.0f);
    m_bufferSizeCombo = m_bufField->setControl<guik::DropdownList>(&m_app);
    m_bufferSizeCombo->setOptions({"Auto (Default)", "128 frames", "256 frames", "512 frames", "1024 frames"});

    m_midiField = content->emplaceChild<guik::FormField>(ds::tr("Settings", "MidiPort"), guik::FormFieldLayout::Row, &m_app);
    m_midiField->setLabelWidth(150.0f);
    m_midiPortCombo = m_midiField->setControl<guik::DropdownList>(&m_app);

    content->emplaceChild<guik::Divider>(false, &m_app);

    // 3. Language
    m_langField = content->emplaceChild<guik::FormField>(ds::tr("Settings", "Language"), guik::FormFieldLayout::Row, &m_app);
    m_langField->setLabelWidth(150.0f);
    m_langCombo = m_langField->setControl<guik::DropdownList>(&m_app);
    m_langCombo->setOptions(kLanguageLabels);

    content->emplaceChild<guik::Divider>(false, &m_app);

    // 4. Updates
    auto* updRow = content->emplaceChild<guik::Widget>(&m_app);
    updRow->style().direction = guik::FlexDirection::Row;
    updRow->style().align_items = guik::AlignItems::Center;
    updRow->style().gap = 12.0f;

    m_autoUpdateChk = updRow->emplaceChild<guik::Checkbox>(ds::tr("Settings", "AutoCheckUpdates"), &m_app);
    m_autoUpdateChk->style().flex_grow = 1.0f;
    m_autoUpdateChk->setCheckState(
        AppSettings::instance().autoCheckUpdates() ? guik::CheckState::Checked : guik::CheckState::Unchecked,
        false);

    m_checkUpdateBtn = updRow->emplaceChild<guik::Button>(ds::tr("Settings", "CheckUpdatesNow"), guik::ButtonVariant::Outline, &m_app);
    m_checkUpdateBtn->style().height = 30.0f;
    m_checkUpdateBtn->onClick.connect([this]() {
        if (m_onCheckUpdates) {
            close();
            m_onCheckUpdates();
        }
    });

    m_dialog->onConfirmed.connect([this](bool ok) {
        if (ok) applyAudioMidiSettings();
    });
}

void SettingsDialogView::refreshLocalization() {
    if (m_dialog) {
        m_dialog->setTitle(ds::tr("Dialog", "SettingsTitle"));
        m_dialog->setButtons(ds::tr("Dialog", "ApplyClose"), ds::tr("Dialog", "Cancel"));
    }
    if (m_appearanceTitle) m_appearanceTitle->setText(ds::tr("Settings", "Appearance"));
    if (m_audioTitle) m_audioTitle->setText(ds::tr("Settings", "AudioMidi"));
    if (m_devField) m_devField->setLabel(ds::tr("Settings", "AudioDevice"));
    if (m_srField) m_srField->setLabel(ds::tr("Settings", "SampleRate"));
    if (m_bufField) m_bufField->setLabel(ds::tr("Settings", "BufferSize"));
    if (m_midiField) m_midiField->setLabel(ds::tr("Settings", "MidiPort"));
    if (m_langField) m_langField->setLabel(ds::tr("Settings", "Language"));
    if (m_autoUpdateChk) m_autoUpdateChk->setLabel(ds::tr("Settings", "AutoCheckUpdates"));
    if (m_checkUpdateBtn) m_checkUpdateBtn->setLabel(ds::tr("Settings", "CheckUpdatesNow"));
}

void SettingsDialogView::populateDevices() {
    auto& s = AppSettings::instance();
    if (m_appearance) m_appearance->syncFromTheme();

    m_audioDevices = AudioEngine::enumerateDevices();
    std::vector<std::string> devNames;
    size_t selDev = 0;
    const std::string savedId = s.audioDeviceId();
    for (size_t i = 0; i < m_audioDevices.size(); ++i) {
        devNames.push_back(m_audioDevices[i].name + (m_audioDevices[i].isDefault ? " (Default)" : ""));
        if (!savedId.empty() && m_audioDevices[i].id == savedId) selDev = i;
        else if (savedId.empty() && m_audioDevices[i].isDefault) selDev = i;
    }
    if (devNames.empty()) devNames.push_back("Default Audio Device");
    m_audioDeviceCombo->setOptions(devNames);
    m_audioDeviceCombo->setSelectedIndex(selDev, false);

    size_t srIdx = 0;
    for (size_t i = 0; i < kSampleRates.size(); ++i) {
        if (kSampleRates[i] == s.sampleRate()) srIdx = i;
    }
    m_sampleRateCombo->setSelectedIndex(srIdx, false);

    size_t bufIdx = 0;
    for (size_t i = 0; i < kBufferSizes.size(); ++i) {
        if (kBufferSizes[i] == s.bufferSize()) bufIdx = i;
    }
    m_bufferSizeCombo->setSelectedIndex(bufIdx, false);

    m_midiPorts = m_ctrl.getMidiEngine()->enumeratePorts();
    std::vector<std::string> portNames = m_midiPorts;
    if (portNames.empty()) portNames.push_back("(No MIDI devices found)");
    m_midiPortCombo->setOptions(portNames);
    const int savedPort = s.midiPortIndex();
    m_midiPortCombo->setSelectedIndex(
        (savedPort >= 0 && savedPort < static_cast<int>(portNames.size())) ? static_cast<size_t>(savedPort) : 0,
        false);

    size_t langIdx = 0;
    const std::string savedLang = s.language();
    for (size_t i = 0; i < kLanguages.size(); ++i) {
        if (kLanguages[i] == savedLang) langIdx = i;
    }
    m_langCombo->setSelectedIndex(langIdx, false);
    if (m_autoUpdateChk) {
        m_autoUpdateChk->setCheckState(
            s.autoCheckUpdates() ? guik::CheckState::Checked : guik::CheckState::Unchecked,
            false);
    }
}

void SettingsDialogView::applyAudioMidiSettings() {
    auto& s = AppSettings::instance();
    if (m_autoUpdateChk) {
        s.setAutoCheckUpdates(m_autoUpdateChk->checkState() == guik::CheckState::Checked);
    }

    std::string devId;
    if (const size_t idx = m_audioDeviceCombo->selectedIndex(); idx < m_audioDevices.size()) {
        devId = m_audioDevices[idx].id;
    }
    const int sr = kSampleRates[std::min(m_sampleRateCombo->selectedIndex(), kSampleRates.size() - 1)];
    const int buf = kBufferSizes[std::min(m_bufferSizeCombo->selectedIndex(), kBufferSizes.size() - 1)];

    s.setAudioDeviceId(devId);
    s.setSampleRate(sr);
    s.setBufferSize(buf);
    m_ctrl.getAudioEngine()->reinitialize(devId, sr, buf);

    if (!m_midiPorts.empty()) {
        const int portIdx = static_cast<int>(std::min(m_midiPortCombo->selectedIndex(), m_midiPorts.size() - 1));
        s.setMidiPortIndex(portIdx);
        m_ctrl.getMidiEngine()->switchPort(portIdx);
    }

    const size_t langIdx = std::min(m_langCombo->selectedIndex(), kLanguages.size() - 1);
    const std::string prevLang = s.language();
    if (kLanguages[langIdx] != prevLang) {
        s.setLanguage(kLanguages[langIdx]);
        ds::I18n::instance().setLanguage(kLanguages[langIdx]);
        if (m_onLanguageChanged) m_onLanguageChanged();
    }
}

void SettingsDialogView::open() {
    refreshLocalization();
    populateDevices();
    if (m_dialog) m_dialog->open();
}

void SettingsDialogView::close() {
    if (m_dialog) m_dialog->close();
}

// ============================================================================
// EffectEditorDialogView
// ============================================================================
EffectEditorDialogView::EffectEditorDialogView(guik::ApplicationContext& app,
                                               guik::Widget* overlayHost,
                                               ApplicationController& ctrl,
                                               guik::Window* ownerWindow)
    : m_app(app), m_ctrl(ctrl), m_ownerWindow(ownerWindow) {
    m_dialog = overlayHost->emplaceChild<guik::Dialog>(ds::tr("Dialog", "EffectTitle"), &m_app);
    m_dialog->setDialogSize(680.0f, 440.0f);
    m_dialog->setButtons(ds::tr("Dialog", "Close"));

    m_body = m_dialog->bodyHost()->emplaceChild<guik::Widget>(&m_app);
    m_body->style().direction = guik::FlexDirection::Column;
    m_body->style().flex_grow = 1.0f;
    m_body->setPadding(guik::SpacingToken::Sm);
    m_body->setGap(guik::SpacingToken::Sm);
}

EffectEditorDialogView::~EffectEditorDialogView() {
    closeNativeVst3Window();
}

void EffectEditorDialogView::closeNativeVst3Window() {
    if (m_vstPumpWatchId != 0) {
        m_app.unregisterRealtimeWatch(m_vstPumpWatchId);
        m_vstPumpWatchId = 0;
    }
    if (m_activeVstHost) {
        m_activeVstHost->closeUI();
        m_activeVstHost.reset();
    }
    if (m_vstWindow) {
        m_vstWindow->forceClose();
        m_vstWindow = nullptr;
    }
}

void EffectEditorDialogView::openNativeVst3Window(const ds::Uuid& fxNodeId) {
    closeNativeVst3Window();
    auto* vstMgr = m_ctrl.getVstPluginManager();
    if (!vstMgr) return;
    auto host = vstMgr->getVstHost(fxNodeId);
    if (!host) return;

    std::string title = "vst3 plugin";
    if (const Node* n = m_ctrl.getProjectManager()->getNode(fxNodeId)) {
        title = n->name.empty() ? n->type : n->name;
    }

#if defined(__linux__)
    const char* sdlDriver = SDL_GetCurrentVideoDriver();
    const bool useStandaloneX11 = (!sdlDriver || std::strcmp(sdlDriver, "x11") != 0);
    if (useStandaloneX11) {
        m_activeVstHost = std::move(host);
        if (!m_activeVstHost->openStandaloneUI(title, [this]() {
                m_app.post([this]() { closeNativeVst3Window(); });
            })) {
            m_activeVstHost.reset();
            return;
        }
        m_vstPumpWatchId = m_app.registerRealtimeWatch([this]() -> bool {
            if (!m_activeVstHost || !m_activeVstHost->isUIOpen()) return false;
            m_activeVstHost->pumpUIEvents();
            return m_activeVstHost && m_activeVstHost->isUIOpen();
        });
        return;
    }
#endif

    int w = 520;
    int h = 360;
    host->preferredUISize(w, h);

    guik::WindowDesc desc;
    desc.title = title;
    desc.size = {std::max(280, w), std::max(180, h)};
    desc.min_size = {280, 180};
    desc.chrome_mode = guik::WindowChromeMode::NativeOsChrome;
    desc.resizable = true;

    m_vstWindow = m_app.windows().createWindow(desc);
    if (!m_vstWindow) return;

    m_activeVstHost = std::move(host);
    m_activeVstHost->setOnResizeRequested([this](int rw, int rh) {
        if (m_vstWindow && rw > 0 && rh > 0) {
            if (SDL_Window* sdlWin = m_vstWindow->sdlWindow()) {
#if defined(__APPLE__)
                SDL_SetWindowSize(sdlWin, rw, rh);
#else
                const float eff = std::max(0.5f, m_vstWindow->effectiveDpiScale());
                SDL_SetWindowSize(
                    sdlWin,
                    static_cast<int>(std::lround(rw / eff)),
                    static_cast<int>(std::lround(rh / eff)));
#endif
            }
        }
    });
    m_vstWindow->onBeforeClose.connect([this](bool&) {
        if (m_vstPumpWatchId != 0) {
            m_app.unregisterRealtimeWatch(m_vstPumpWatchId);
            m_vstPumpWatchId = 0;
        }
        if (m_activeVstHost) {
            m_activeVstHost->closeUI();
            m_activeVstHost.reset();
        }
        m_vstWindow = nullptr;
    });
    m_vstWindow->onResized.connect([this](guik::Vec2I sz) {
        if (m_activeVstHost && m_vstWindow) {
#if defined(__APPLE__)
            m_activeVstHost->resizeUI(sz.x, sz.y);
#else
            (void)sz;
            const auto px = m_vstWindow->pixelSize();
            m_activeVstHost->resizeUI(px.x, px.y);
#endif
        }
    });

#if defined(__linux__)
    if (SDL_Window* sdlWin = m_vstWindow->sdlWindow()) {
        // Flush SDL's X11 window creation before the plugin opens its own X11 Display connection.
        SDL_SyncWindow(sdlWin);
    }
#endif

    if (void* native = m_vstWindow->nativeHandle()) {
        if (!m_activeVstHost->openUI(native)) {
            closeNativeVst3Window();
            return;
        }
    }

#if defined(__linux__)
    m_vstPumpWatchId = m_app.registerRealtimeWatch([this]() -> bool {
        if (!m_activeVstHost || !m_activeVstHost->isUIOpen()) return false;
        m_activeVstHost->pumpUIEvents();
        return m_activeVstHost && m_activeVstHost->isUIOpen();
    });
#endif
}

void EffectEditorDialogView::openForNode(const ds::Uuid& fxNodeId) {
    auto* pm = m_ctrl.getProjectManager();
    Node* node = pm ? pm->getNode(fxNodeId) : nullptr;
    if (!node || !m_body || !m_dialog) return;

    m_currentNodeId = fxNodeId;
    const std::string displayName = node->name.empty() ? node->type : node->name;
    if (displayName == node->type) {
        m_dialog->setTitle(displayName + " — Parameters");
    } else {
        m_dialog->setTitle(displayName + " (" + node->type + ")");
    }
    m_dialog->setButtons(ds::tr("Dialog", "Close"));
    m_body->clearChildren();

    {
        auto* headerRow = m_body->emplaceChild<guik::Widget>(&m_app);
        headerRow->style().direction = guik::FlexDirection::Row;
        headerRow->style().align_items = guik::AlignItems::Center;
        headerRow->setGap(guik::SpacingToken::Sm);

        auto* bypassSwitch = headerRow->emplaceChild<guik::Toggle>(ds::tr("Property", "Bypass"), &m_app);
        bool initBypass = false;
        const nlohmann::json initJson = node->toJson();
        if (initJson.contains("bypassed") && initJson["bypassed"].is_boolean()) {
            initBypass = initJson["bypassed"].get<bool>();
        }
        bypassSwitch->setChecked(initBypass, false);
        bypassSwitch->onValueChanged.connect([this, fxNodeId](bool checked) {
            auto* pmLocal = m_ctrl.getProjectManager();
            if (!pmLocal) return;
            bool oldV = false;
            if (const Node* cur = pmLocal->getNode(fxNodeId)) {
                const nlohmann::json curObj = cur->toJson();
                if (curObj.contains("bypassed") && curObj["bypassed"].is_boolean()) {
                    oldV = curObj["bypassed"].get<bool>();
                }
            }
            if (oldV != checked) {
                pmLocal->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                    pmLocal, fxNodeId, "bypassed", oldV, checked));
            }
        });
    }

    auto addCombo = [&](const std::string& label, const std::string& prop,
                        const std::vector<std::string>& options, const std::string& currentV) {
        auto* ff = m_body->emplaceChild<guik::FormField>(label, guik::FormFieldLayout::Row, &m_app);
        ff->setLabelWidth(130.0f);
        auto* cb = ff->setControl<guik::DropdownList>(&m_app);
        cb->setOptions(options);
        cb->setSelectedIndex(indexOfString(options, currentV), false);
        auto lastVal = std::make_shared<std::string>(currentV);
        cb->onSelectionChanged.connect([this, fxNodeId, prop, options, lastVal](size_t idx, std::string_view) {
            if (idx >= options.size()) return;
            auto* pmLocal = m_ctrl.getProjectManager();
            std::string oldV = *lastVal;
            if (const Node* curNode = pmLocal->getNode(fxNodeId)) {
                const nlohmann::json curObj = curNode->toJson();
                if (curObj.contains(prop) && curObj[prop].is_string()) {
                    oldV = curObj[prop].get<std::string>();
                }
            }
            pmLocal->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                pmLocal, fxNodeId, prop, oldV, options[idx]));
            *lastVal = options[idx];
        });
    };

    const auto knobSpecs = ds::ui_shared::fxFaceplateSchemaForType(node->type);
    if (!knobSpecs.empty()) {
        const nlohmann::json initialObj = node->toJson();
        ds::ui_shared::buildFxKnobGrid(
            m_app, m_body, knobSpecs,
            [&initialObj](const ds::ui_shared::FxKnobDesc& spec) {
                if (initialObj.contains(spec.propName) && initialObj[spec.propName].is_number()) {
                    return initialObj[spec.propName].get<double>();
                }
                return spec.defaultVal;
            },
            [this, fxNodeId](const ds::ui_shared::FxKnobDesc& spec, double val) {
                auto* pmLocal = m_ctrl.getProjectManager();
                double oldV = spec.defaultVal;
                if (const Node* curNode = pmLocal->getNode(fxNodeId)) {
                    const nlohmann::json curObj = curNode->toJson();
                    if (curObj.contains(spec.propName) && curObj[spec.propName].is_number()) {
                        oldV = curObj[spec.propName].get<double>();
                    }
                }
                if (spec.decimals == 0 && (spec.propName == "bitDepth" || spec.propName == "sampleRateReduction")) {
                    pmLocal->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                        pmLocal, fxNodeId, spec.propName, static_cast<int>(std::llround(oldV)), static_cast<int>(std::llround(val))));
                } else {
                    pmLocal->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                        pmLocal, fxNodeId, spec.propName, oldV, val));
                }
            });
    }

    if (node->type == "Compressor") {
        auto* comp = static_cast<CompressorNode*>(node);
        auto* abToggle = m_body->emplaceChild<guik::Toggle>("Auto Bypass", &m_app);
        abToggle->setChecked(comp->autoBypass, false);
        abToggle->onValueChanged.connect([this, fxNodeId](bool next) {
            auto* pmLocal = m_ctrl.getProjectManager();
            bool oldV = false;
            if (Node* cur = pmLocal->getNode(fxNodeId); cur && cur->type == "Compressor") {
                oldV = static_cast<CompressorNode*>(cur)->autoBypass;
            }
            pmLocal->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                pmLocal, fxNodeId, "autoBypass", oldV, next));
        });
    } else if (node->type == "Reverb") {
        auto* r = static_cast<ReverbNode*>(node);
        auto* irField = m_body->emplaceChild<guik::FormField>("Convolution IR", guik::FormFieldLayout::Row, &m_app);
        irField->setLabelWidth(130.0f);
        auto* irPicker = irField->setControl<guik::PathPicker>(r->irPath, &m_app);
        irPicker->setButtonLabel(ds::tr("Inspector", "Browse"));
        irPicker->onBrowseRequested.connect([this, fxNodeId, irPicker]() {
            guik::FileDialogs::openFiles(
                m_app, m_ownerWindow,
                {{"IR Audio Files", "wav;flac;aif;aiff"}, {"All Files", "*"}},
                false, {},
                [this, fxNodeId, irPicker](std::vector<std::string> files) {
                    if (files.empty()) return;
                    auto* pmLocal = m_ctrl.getProjectManager();
                    std::string oldIr;
                    if (Node* cur = pmLocal->getNode(fxNodeId); cur && cur->type == "Reverb") {
                        oldIr = static_cast<ReverbNode*>(cur)->irPath;
                    }
                    pmLocal->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                        pmLocal, fxNodeId, "irPath", oldIr, files.front()));
                    irPicker->setPath(files.front(), false);
                });
        });
    } else if (node->type == "Filter") {
        auto* f = static_cast<FilterNode*>(node);
        addCombo("Filter Type", "filterType", kFilterTypes, f->filterType);
    } else if (node->type == "Gain") {
        auto* g = static_cast<GainNode*>(node);
        addCombo("Level Unit", "levelUnit", kGainUnits, g->levelUnit);
    } else if (node->type == "WaveShaper") {
        auto* w = static_cast<WaveShaperNode*>(node);
        auto* hqToggle = m_body->emplaceChild<guik::Toggle>("High Quality Oversampling", &m_app);
        hqToggle->setChecked(w->highQuality, false);
        hqToggle->onValueChanged.connect([this, fxNodeId](bool next) {
            auto* pmLocal = m_ctrl.getProjectManager();
            bool oldV = true;
            if (Node* cur = pmLocal->getNode(fxNodeId); cur && cur->type == "WaveShaper") {
                oldV = static_cast<WaveShaperNode*>(cur)->highQuality;
            }
            pmLocal->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                pmLocal, fxNodeId, "highQuality", oldV, next));
        });
    } else if (node->type == "StereoSimulator") {
        auto* s = static_cast<StereoSimulatorNode*>(node);
        addCombo("Algorithm", "algorithm", kStereoAlgos, s->algorithm);
    } else if (node->type == "Equalizer") {
        auto* eq = static_cast<EqualizerNode*>(node);
        auto* graph = m_body->emplaceChild<guik::EqualizerGraph>(&m_app);
        graph->style().flex_grow = 1.0f;
        std::vector<guik::EqBandVisual> vis;
        for (const auto& b : eq->bands) {
            vis.push_back({static_cast<float>(b.freq), static_cast<float>(b.gain), static_cast<float>(b.q), 12, true});
        }
        graph->setBands(vis);
        graph->setCurveEvaluator([bands = eq->bands](float hz) { return evalEqResponseDb(bands, hz); });

        // Selected band Q & Type row
        auto* bandRow = m_body->emplaceChild<guik::Widget>(&m_app);
        bandRow->style().direction = guik::FlexDirection::Row;
        bandRow->style().align_items = guik::AlignItems::Center;
        bandRow->setGap(guik::SpacingToken::Sm);

        std::vector<std::string> bandLabels;
        for (size_t i = 0; i < eq->bands.size(); ++i) {
            bandLabels.push_back("Band " + std::to_string(i + 1));
        }
        m_selectedEqBand = eq->bands.empty() ? 0 : std::min(m_selectedEqBand, eq->bands.size() - 1);

        auto* bandCombo = bandRow->emplaceChild<guik::DropdownList>(&m_app);
        bandCombo->style().width = 96.0f;
        bandCombo->setOptions(bandLabels);
        bandCombo->setSelectedIndex(m_selectedEqBand, false);

        auto* bandTypeCombo = bandRow->emplaceChild<guik::DropdownList>(&m_app);
        bandTypeCombo->style().width = 112.0f;
        bandTypeCombo->setOptions(kEqBandTypes);

        auto* bandQSlider = bandRow->emplaceChild<guik::Slider>(&m_app);
        bandQSlider->style().flex_grow = 1.0f;
        bandQSlider->setLabel("Q");
        bandQSlider->setRange(0.25, 10.0);

        auto syncBandControls = [this, fxNodeId, bandTypeCombo, bandQSlider]() {
            auto* pmLocal = m_ctrl.getProjectManager();
            if (Node* n = pmLocal->getNode(fxNodeId); n && n->type == "Equalizer") {
                const auto* eqN = static_cast<const EqualizerNode*>(n);
                if (m_selectedEqBand < eqN->bands.size()) {
                    const auto& b = eqN->bands[m_selectedEqBand];
                    bandTypeCombo->setSelectedIndex(indexOfString(kEqBandTypes, b.type), false);
                    bandQSlider->setValue(b.q, false);
                }
            }
        };
        syncBandControls();

        bandCombo->onSelectionChanged.connect([this, syncBandControls](size_t idx, std::string_view) {
            m_selectedEqBand = idx;
            syncBandControls();
        });

        bandTypeCombo->onSelectionChanged.connect([this, fxNodeId, graph](size_t idx, std::string_view) {
            if (idx >= kEqBandTypes.size()) return;
            auto* pmLocal = m_ctrl.getProjectManager();
            Node* n = pmLocal->getNode(fxNodeId);
            if (!n || n->type != "Equalizer") return;
            auto* eqN = static_cast<EqualizerNode*>(n);
            if (m_selectedEqBand >= eqN->bands.size()) return;
            auto oldJson = bandsToJson(eqN->bands);
            auto newBands = eqN->bands;
            newBands[m_selectedEqBand].type = kEqBandTypes[idx];
            pmLocal->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                pmLocal, fxNodeId, "bands", std::move(oldJson), bandsToJson(newBands)));
            graph->setCurveEvaluator([bands = newBands](float hz) { return evalEqResponseDb(bands, hz); });
        });

        bandQSlider->onValueCommitted.connect([this, fxNodeId, graph](double qVal) {
            auto* pmLocal = m_ctrl.getProjectManager();
            Node* n = pmLocal->getNode(fxNodeId);
            if (!n || n->type != "Equalizer") return;
            auto* eqN = static_cast<EqualizerNode*>(n);
            if (m_selectedEqBand >= eqN->bands.size()) return;
            auto oldJson = bandsToJson(eqN->bands);
            auto newBands = eqN->bands;
            newBands[m_selectedEqBand].q = qVal;
            pmLocal->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                pmLocal, fxNodeId, "bands", std::move(oldJson), bandsToJson(newBands)));
            graph->setCurveEvaluator([bands = newBands](float hz) { return evalEqResponseDb(bands, hz); });
        });

        graph->onBandChanged.connect([this, fxNodeId, graph, bandCombo, syncBandControls](size_t bandIdx, float freqHz, float gainDb) {
            auto* pmLocal = m_ctrl.getProjectManager();
            Node* n = pmLocal->getNode(fxNodeId);
            if (!n || n->type != "Equalizer") return;
            auto* eqN = static_cast<EqualizerNode*>(n);
            if (bandIdx >= eqN->bands.size()) return;
            m_selectedEqBand = bandIdx;
            bandCombo->setSelectedIndex(bandIdx, false);
            auto oldJson = bandsToJson(eqN->bands);
            auto newBands = eqN->bands;
            newBands[bandIdx].freq = static_cast<double>(freqHz);
            newBands[bandIdx].gain = static_cast<double>(gainDb);
            pmLocal->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                pmLocal, fxNodeId, "bands", std::move(oldJson), bandsToJson(newBands)));
            graph->setCurveEvaluator([bands = newBands](float hz) { return evalEqResponseDb(bands, hz); });
            syncBandControls();
        });
    }

    // Native VST3 Plugin UI button (if a bundled VST3 host is attached)
    if (m_ctrl.getVstPluginManager() && m_ctrl.getVstPluginManager()->getVstHost(fxNodeId)) {
        auto* vstBtn = m_body->emplaceChild<guik::Button>(
            ds::tr("Settings", "OpenVst3"), guik::ButtonVariant::Primary, &m_app);
        vstBtn->onClick.connect([this, fxNodeId]() { openNativeVst3Window(fxNodeId); });
    }

    m_dialog->open();
}

void EffectEditorDialogView::close() {
    if (m_dialog) m_dialog->close();
}

// ============================================================================
// ExportProgressModal
// ============================================================================
ExportProgressModal::ExportProgressModal(guik::ApplicationContext& app, guik::Widget* overlayHost)
    : m_app(app) {
    m_dialog = overlayHost->emplaceChild<guik::Dialog>(ds::tr("Dialog", "ExportTitle"), &m_app);
    m_dialog->setDialogSize(420.0f, 176.0f);
    m_dialog->setCloseOnBackdrop(false);
    m_dialog->setCloseOnEscape(false);
    m_dialog->setButtons("");

    auto* col = m_dialog->bodyHost()->emplaceChild<guik::Widget>(&m_app);
    col->style().direction = guik::FlexDirection::Column;
    col->style().flex_grow = 1.0f;
    col->setPadding(guik::SpacingToken::Sm);
    col->setGap(guik::SpacingToken::Sm);

    m_statusLabel = col->emplaceChild<guik::Label>("...", &m_app);
    m_statusLabel->setRole(guik::TextRole::Body);

    m_progress = col->emplaceChild<guik::ProgressBar>(&m_app);
    m_progress->setIndeterminate(true);
    m_progress->setShowPercentage(false);
    m_progress->style().height = 14.0f;
}

void ExportProgressModal::showBusy(const std::string& title, const std::string& statusText) {
    if (!m_dialog) return;
    m_dialog->setTitle(title);
    if (m_statusLabel) m_statusLabel->setText(statusText);
    m_dialog->open();
}

void ExportProgressModal::close() {
    if (m_dialog) m_dialog->close();
}

} // namespace ds::ui
