#include "ui/views/SamplingWorkspaceView.h"

#include <algorithm>
#include <cmath>
#include <filesystem>

#include "commands/AddNodeCommand.h"
#include "commands/ModifyPropertyCommand.h"
#include "commands/RemoveNodeCommand.h"
#include "commands/ZoneCommands.h"
#include "common/I18n.h"
#include "common/Utf8.h"
#include "core/AutoMapper.h"

namespace ds::ui {

namespace {

struct IconOption {
    std::string id;
    std::string icon;
    std::string tooltip;
};

const std::vector<IconOption> kWaveOptions = {
    {"sine", "wave_sine", "Sine"},
    {"saw", "wave_saw", "Sawtooth"},
    {"square", "wave_square", "Square"},
    {"triangle", "wave_triangle", "Triangle"},
    {"noise", "wave_noise", "Noise"},
    {"pluck", "wave_pluck", "Pluck"},
    {"wavetable", "wave_wavetable", "Wavetable"},
    {"harmonic", "wave_harmonic", "Harmonic"},
    {"fm6op", "wave_fm", "FM 6-Op"},
};

const std::vector<IconOption> kFilterOptions = {
    {"LowPass", "filter_lp", "Low-Pass"},
    {"HighPass", "filter_hp", "High-Pass"},
    {"BandPass", "filter_bp", "Band-Pass"},
    {"Notch", "filter_notch", "Notch"},
};

const std::vector<IconOption> kLfoShapeOptions = {
    {"sine", "wave_sine", "Sine"},
    {"triangle", "wave_triangle", "Triangle"},
    {"square", "wave_square", "Square"},
    {"saw", "wave_saw", "Saw"},
};

const std::vector<std::string> kMapModes = {"Tonal", "Percussive"};
const std::vector<std::string> kGlideModes = {"off", "legato", "always"};

constexpr float kMaxEnvSec = 5.0f;

float envSecToVisual(double sec) noexcept {
    return std::clamp(static_cast<float>(sec) / kMaxEnvSec * 0.45f, 0.002f, 0.45f);
}

double envVisualToSec(float v) noexcept {
    return static_cast<double>(std::clamp(v, 0.001f, 0.45f)) / 0.45 * static_cast<double>(kMaxEnvSec);
}

guik::OscVisualWave toOscVisualWave(const std::string& wf) noexcept {
    const std::string low = ds::toLowerAscii(wf);
    if (low == "sine") return guik::OscVisualWave::Sine;
    if (low == "square") return guik::OscVisualWave::Square;
    if (low == "triangle") return guik::OscVisualWave::Triangle;
    if (low == "noise") return guik::OscVisualWave::Noise;
    if (low == "pluck" || low == "pluck1") return guik::OscVisualWave::Pluck;
    if (low == "wavetable") return guik::OscVisualWave::Wavetable;
    if (low == "harmonic") return guik::OscVisualWave::Harmonic;
    if (low == "fm6op") return guik::OscVisualWave::Fm6Op;
    return guik::OscVisualWave::Saw;
}

guik::LfoVisualShape toLfoVisualShape(const std::string& shape) noexcept {
    const std::string low = ds::toLowerAscii(shape);
    if (low == "square") return guik::LfoVisualShape::Square;
    if (low == "triangle") return guik::LfoVisualShape::Triangle;
    if (low == "saw" || low == "sawtooth") return guik::LfoVisualShape::Saw;
    return guik::LfoVisualShape::Sine;
}

float evalFilterResponseDb(const std::string& type, double cutoffHz, double q, float freqHz) noexcept {
    const float fc = std::clamp(static_cast<float>(cutoffHz), 20.0f, 20000.0f);
    const float Q = std::clamp(static_cast<float>(q), 0.35f, 12.0f);
    const float ratio = std::max(1e-3f, freqHz / fc);
    const std::string low = ds::toLowerAscii(type);

    auto biquadMagDb = [&](float num) -> float {
        const float r2 = ratio * ratio;
        const float re = 1.0f - r2;
        const float im = ratio / Q;
        const float den = std::sqrt(re * re + im * im);
        return std::clamp(20.0f * std::log10(std::max(1e-4f, num / std::max(1e-4f, den))), -24.0f, 15.0f);
    };

    if (low == "highpass") return biquadMagDb(ratio * ratio);
    if (low == "bandpass") return biquadMagDb(ratio / Q);
    if (low == "notch") {
        const float r2 = ratio * ratio;
        const float num = std::abs(1.0f - r2);
        return biquadMagDb(num);
    }
    return biquadMagDb(1.0f);
}

void decomposeTuning(double semitonesTotal, double& outOct, double& outSemi, double& outFineCents) noexcept {
    const double totalCents = semitonesTotal * 100.0;
    const double nearestSemi = std::round(totalCents / 100.0);
    outFineCents = std::clamp(totalCents - nearestSemi * 100.0, -99.0, 99.0);
    const int semiInt = static_cast<int>(nearestSemi);
    const int octInt = (semiInt >= 0) ? (semiInt / 12) : -((-semiInt + 11) / 12);
    outOct = static_cast<double>(std::clamp(octInt, -3, 3));
    outSemi = static_cast<double>(std::clamp(semiInt - static_cast<int>(outOct) * 12, -12, 12));
}

std::string filenameOnly(const std::string& path) {
    if (path.empty()) return "(unassigned)";
    const auto p = ds::pathFromUtf8(path);
    const auto fn = p.filename();
    return fn.empty() ? path : ds::pathToUtf8(fn);
}

size_t indexOfString(const std::vector<std::string>& list, const std::string& val) {
    for (size_t i = 0; i < list.size(); ++i) {
        if (list[i] == val) return i;
    }
    return 0;
}

guik::Knob* makeCompactKnob(guik::ApplicationContext& app,
                            guik::Widget* parent,
                            const std::string& label,
                            const std::string& unit,
                            double minV,
                            double maxV,
                            double defV,
                            guik::RangeScale scale = guik::RangeScale::Linear) {
    auto* k = parent->emplaceChild<guik::Knob>(label, guik::KnobStyle::ArcWithValue, &app);
    k->style().width = 62.0f;
    k->style().height = 76.0f;
    k->style().flex_grow = 1.0f;
    k->setUnit(unit);
    k->setShowValue(true);
    k->setRange(minV, maxV);
    k->setDefaultValue(defV);
    k->setScale(scale);
    return k;
}

std::string midiNoteName(int note) {
    static constexpr const char* kNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    const int n = std::clamp(note, 0, 127);
    const int oct = (n / 12) - 1;
    return std::string(kNames[n % 12]) + std::to_string(oct) + " (" + std::to_string(n) + ")";
}

} // namespace

SamplingWorkspaceView::SamplingWorkspaceView(guik::ApplicationContext& app,
                                             guik::Widget* parent,
                                             ApplicationController& ctrl,
                                             SelectionState& selection,
                                             guik::Window* ownerWindow)
    : m_app(app), m_ctrl(ctrl), m_selection(selection), m_ownerWindow(ownerWindow) {
    m_root = parent->emplaceChild<guik::Container>(&m_app);
    m_root->style().direction = guik::FlexDirection::Column;
    m_root->style().flex_grow = 1.0f;
    m_root->setGap(guik::SpacingToken::Xs);

    // Top toolbar with Colored GROUP / SYNTH pill badge + Centralized Icons
    auto* toolbar = m_root->emplaceChild<guik::Toolbar>(&m_app);
    toolbar->setPadding(guik::SpacingToken::Xs, guik::SpacingToken::Sm);
    toolbar->setGap(guik::SpacingToken::Xs);

    m_groupTypeBadge = toolbar->emplaceChild<guik::Container>(&m_app);
    m_groupTypeBadge->setShapeRadius(guik::ShapeRadius::Pill);
    m_groupTypeBadge->style().width = 62.0f;
    m_groupTypeBadge->style().height = 24.0f;
    m_groupTypeBadge->style().align_items = guik::AlignItems::Center;
    m_groupTypeBadge->style().justify_content = guik::JustifyContent::Center;
    m_groupTypeBadge->setBackground(m_app.tokens().color.accent.primary);
    m_groupTypeBadgeLabel = m_groupTypeBadge->emplaceChild<guik::Label>("GROUP", &m_app);
    m_groupTypeBadgeLabel->setFontSize(10.5f);
    m_groupTypeBadgeLabel->setFontWeight(700);
    m_groupTypeBadgeLabel->setAlign(guik::TextAlignH::Center, guik::TextAlignV::Middle);
    m_groupTypeBadgeLabel->setColor(m_app.tokens().color.accent.on_primary);

    m_groupDropdown = toolbar->emplaceChild<guik::DropdownList>(&m_app);
    m_groupDropdown->style().width = 180.0f;
    m_groupDropdown->onSelectionChanged.connect([this](size_t idx, std::string_view) {
        if (m_syncing || idx >= m_groupIds.size()) return;
        m_selection.selectNode(m_groupIds[idx], -1);
    });

    m_addGrpBtn = toolbar->emplaceChild<guik::Button>(ds::tr("Sampling", "AddGroup"), guik::ButtonVariant::Secondary, &m_app);
    m_addGrpBtn->setLeadingIcon("plus");
    m_addGrpBtn->onClick.connect([this]() { addSampleGroup(false); });

    m_addOscBtn = toolbar->emplaceChild<guik::Button>(ds::tr("Sampling", "AddOsc"), guik::ButtonVariant::Secondary, &m_app);
    m_addOscBtn->setLeadingIcon("node_synth");
    m_addOscBtn->onClick.connect([this]() { addSampleGroup(true); });

    m_delGrpBtn = toolbar->emplaceChild<guik::Button>("", guik::ButtonVariant::Ghost, &m_app);
    m_delGrpBtn->setIconOnly("trash", ds::tr("Sampling", "DeleteGroup"));
    m_delGrpBtn->onClick.connect([this]() { deleteActiveGroup(); });

    m_importBtn = toolbar->emplaceChild<guik::Button>(ds::tr("Sampling", "Import"), guik::ButtonVariant::Primary, &m_app);
    m_importBtn->setLeadingIcon("import");
    m_importBtn->onClick.connect([this]() { importSamplesDialog(); });

    m_mapModeCombo = toolbar->emplaceChild<guik::DropdownList>(&m_app);
    m_mapModeCombo->style().width = 104.0f;
    m_mapModeCombo->setOptions(kMapModes);

    m_autoMapBtn = toolbar->emplaceChild<guik::Button>(ds::tr("Sampling", "AutoMap"), guik::ButtonVariant::Ghost, &m_app);
    m_autoMapBtn->setLeadingIcon("auto_layout");
    m_autoMapBtn->onClick.connect([this]() { autoMapActiveGroup(); });

    m_delZoneBtn = toolbar->emplaceChild<guik::Button>("", guik::ButtonVariant::Ghost, &m_app);
    m_delZoneBtn->setIconOnly("trash", ds::tr("Sampling", "DeleteZone"));
    m_delZoneBtn->onClick.connect([this]() { deleteSelectedZone(); });

    m_zoneNavGroup = toolbar->emplaceChild<guik::Widget>(&m_app);
    m_zoneNavGroup->style().direction = guik::FlexDirection::Row;
    m_zoneNavGroup->style().align_items = guik::AlignItems::Center;
    m_zoneNavGroup->setGap(guik::SpacingToken::Xxs);

    auto shiftZoneView = [this](int deltaSemis) {
        if (!m_zoneEditor) return;
        const int span = std::max(12, static_cast<int>(m_zoneEditor->hiViewNote()) - static_cast<int>(m_zoneEditor->loViewNote()));
        const int nextMin = std::clamp(static_cast<int>(m_zoneEditor->loViewNote()) + deltaSemis, 0, 127 - span);
        m_zoneEditor->setNoteViewRange(static_cast<uint8_t>(nextMin), static_cast<uint8_t>(nextMin + span));
    };

    auto* octDownBtn = m_zoneNavGroup->emplaceChild<guik::Button>("< Oct", guik::ButtonVariant::Ghost, &m_app);
    octDownBtn->setTooltipText("Shift keyzone view down 1 octave");
    octDownBtn->onClick.connect([shiftZoneView]() { shiftZoneView(-12); });

    auto* octUpBtn = m_zoneNavGroup->emplaceChild<guik::Button>("Oct >", guik::ButtonVariant::Ghost, &m_app);
    octUpBtn->setTooltipText("Shift keyzone view up 1 octave");
    octUpBtn->onClick.connect([shiftZoneView]() { shiftZoneView(12); });

    auto* fullRangeBtn = m_zoneNavGroup->emplaceChild<guik::Button>("0-127", guik::ButtonVariant::Ghost, &m_app);
    fullRangeBtn->setTooltipText("Show full MIDI 0..127 range");
    fullRangeBtn->onClick.connect([this]() {
        if (m_zoneEditor) m_zoneEditor->setNoteViewRange(0, 127);
    });

    auto* fitZonesBtn = m_zoneNavGroup->emplaceChild<guik::Button>("Fit", guik::ButtonVariant::Ghost, &m_app);
    fitZonesBtn->setTooltipText("Fit view to mapped zones");
    fitZonesBtn->onClick.connect([this]() {
        if (!m_zoneEditor) return;
        const auto* sg = activeGroup();
        if (!sg || sg->zones.empty()) {
            m_zoneEditor->setNoteViewRange(24, 96);
            return;
        }
        int lo = 127, hi = 0;
        for (const auto& z : sg->zones) {
            lo = std::min(lo, std::clamp(z.loNote, 0, 127));
            hi = std::max(hi, std::clamp(z.hiNote, 0, 127));
        }
        lo = std::max(0, lo - 4);
        hi = std::min(127, std::max(lo + 12, hi + 4));
        m_zoneEditor->setNoteViewRange(static_cast<uint8_t>(lo), static_cast<uint8_t>(hi));
    });

    auto* spacer = toolbar->emplaceChild<guik::Widget>(&m_app);
    spacer->style().flex_grow = 1.0f;

    m_groupInfoLabel = toolbar->emplaceChild<guik::Label>("0 zones", &m_app);
    m_groupInfoLabel->setRole(guik::TextRole::Caption);

    // Build 3-column Synthesizer Workspace (hidden until active group is Synth/Oscillator)
    buildSynthWorkspace();

    // KeyZoneEditor (MIDI Note x Velocity Matrix)
    m_zoneEditor = m_root->emplaceChild<guik::KeyZoneEditor>(&m_app);
    m_zoneEditor->style().flex_grow = 1.0f;
    m_zoneEditor->setNoteViewRange(24, 84);
    m_zoneEditor->setTooltipFormatter([this](const guik::SampleZone& z) -> std::string {
        const auto* sg = activeGroup();
        std::string grpName = sg ? sg->name : "Group";
        std::string extra;
        if (sg && z.id > 0 && static_cast<size_t>(z.id - 1) < sg->zones.size()) {
            const auto& dz = sg->zones[static_cast<size_t>(z.id - 1)];
            if (std::abs(dz.volume) > 0.01) {
                extra += "  |  Vol: " + std::to_string(static_cast<int>(std::round(dz.volume))) + " dB";
            }
            if (dz.loopEnabled) extra += "  |  Loop";
        }
        return (z.sample_name.empty() ? "Sample Zone" : z.sample_name) +
               "\nNote: " + midiNoteName(z.lo_note) + " .. " + midiNoteName(z.hi_note) +
               "  (Root: " + midiNoteName(z.root_note) + ")" +
               "\nVelocity: " + std::to_string(z.lo_vel) + " .. " + std::to_string(z.hi_vel) +
               "  |  RR: " + std::to_string(z.rr_group) +
               "\nGroup: " + grpName + extra;
    });

    m_zoneEditor->onSelectionChanged.connect([this](uint64_t zoneId) {
        if (m_syncing) return;
        auto* sg = activeGroup();
        if (!sg) return;
        const int idx = (zoneId > 0) ? static_cast<int>(zoneId - 1) : -1;
        m_selection.selectZone(sg->id, idx);
    });

    m_zoneEditor->onZoneCommitted.connect([this](const guik::SampleZone& oldZ, const guik::SampleZone& newZ) {
        if (m_syncing) return;
        auto* sg = activeGroup();
        if (!sg || oldZ.id == 0) return;
        const int idx = static_cast<int>(oldZ.id - 1);
        if (idx < 0 || idx >= static_cast<int>(sg->zones.size())) return;

        Zone before = sg->zones[static_cast<size_t>(idx)];
        before.loNote = oldZ.lo_note;
        before.hiNote = oldZ.hi_note;
        before.rootNote = oldZ.root_note;
        before.loVel = oldZ.lo_vel;
        before.hiVel = oldZ.hi_vel;

        Zone after = before;
        after.loNote = newZ.lo_note;
        after.hiNote = newZ.hi_note;
        after.rootNote = newZ.root_note;
        after.loVel = newZ.lo_vel;
        after.hiVel = newZ.hi_vel;

        m_ctrl.getProjectManager()->getUndoStack()->push(
            std::make_unique<ModifyZoneCommand>(m_ctrl.getProjectManager(), sg->id, idx, before, after));
    });

    m_zoneEditor->onFilesDroppedAt.connect([this](const std::vector<std::string>& paths, uint8_t note, uint8_t vel) {
        importSampleFiles(paths, static_cast<int>(note), static_cast<int>(vel));
    });

    // Virtual Keyboard synced with KeyZoneEditor range & AudioEngine note activity
    m_keyboard = m_root->emplaceChild<guik::VirtualKeyboard>(24, 84, &m_app);
    m_keyboard->style().height = 84.0f;
    m_keyboard->setExternalActivity(m_ctrl.getAudioEngine()->noteActivity());

    m_zoneEditor->onViewRangeChanged.connect([this](uint8_t lo, uint8_t hi) {
        if (m_keyboard) m_keyboard->setNoteRange(lo, hi);
    });

    m_keyboard->onNoteOn.connect([this](uint8_t note, float velNorm) {
        const int vel = std::clamp(static_cast<int>(std::lround(velNorm * 127.0f)), 1, 127);
        m_ctrl.playNote(static_cast<int>(note), vel);
    });

    m_keyboard->onNoteOff.connect([this](uint8_t note) {
        m_ctrl.stopNote(static_cast<int>(note));
    });

    m_connections.push_back(ds::connectScoped(m_selection.onSelectionChanged, [this]() { scheduleRefresh(); }));
    auto* pm = m_ctrl.getProjectManager();
    m_connections.push_back(ds::connectScoped(pm->onProjectLoaded, [this]() { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onNodeAdded, [this](const ds::Uuid&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onNodeRemoved, [this](const ds::Uuid&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onNodeModified, [this](const ds::Uuid&, const std::string&) { scheduleRefresh(); }));
    if (auto* audio = pm->getAudioState()) {
        m_connections.push_back(ds::connectScoped(audio->onAudioStateModified, [this]() { scheduleRefresh(); }));
    }

    refresh();
}

void SamplingWorkspaceView::buildSynthWorkspace() {
    m_synthWorkspace = m_root->emplaceChild<guik::ScrollView>(&m_app);
    m_synthWorkspace->style().flex_grow = 1.0f;
    m_synthWorkspace->style().min_height = 0.0f;
    m_synthWorkspace->setVisible(false);

    auto* colsRow = m_synthWorkspace->emplaceChild<guik::Widget>(&m_app);
    colsRow->style().direction = guik::FlexDirection::Row;
    colsRow->style().flex_wrap = guik::FlexWrap::Wrap;
    colsRow->setPadding(guik::SpacingToken::Sm);
    colsRow->setGap(guik::SpacingToken::Md);

    // =========================================================================
    // Column 1 (Left): Oscillator Card + Filter Card + "Synth Osc"
    // =========================================================================
    auto* col1 = colsRow->emplaceChild<guik::Widget>(&m_app);
    col1->style().direction = guik::FlexDirection::Column;
    col1->style().flex_grow = 1.15f;
    col1->style().min_width = 300.0f;
    col1->setGap(guik::SpacingToken::Sm);

    m_oscCard = col1->emplaceChild<guik::Card>("Oscillator", &m_app);
    m_oscCard->style().direction = guik::FlexDirection::Column;
    m_oscCard->setPadding(guik::SpacingToken::Sm);
    m_oscCard->setGap(guik::SpacingToken::Xs);

    auto* oscHeaderRow = m_oscCard->emplaceChild<guik::Widget>(&m_app);
    oscHeaderRow->style().direction = guik::FlexDirection::Row;
    oscHeaderRow->style().flex_wrap = guik::FlexWrap::Wrap;
    oscHeaderRow->style().align_items = guik::AlignItems::Center;
    oscHeaderRow->setGap(guik::SpacingToken::Xxs);

    m_oscEnableToggle = oscHeaderRow->emplaceChild<guik::Toggle>("On", &m_app);
    m_oscEnableToggle->style().margin = {0.0f, 6.0f, 0.0f, 0.0f};
    m_oscEnableToggle->onValueChanged.connect([this](bool on) {
        if (m_syncing) return;
        if (auto* sg = activeGroup()) {
            m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                m_ctrl.getProjectManager(), sg->id, "oscEnabled", sg->oscEnabled, on));
        }
    });

    m_waveButtons.clear();
    for (const auto& wOpt : kWaveOptions) {
        auto* btn = oscHeaderRow->emplaceChild<guik::Button>("", guik::ButtonVariant::Ghost, &m_app);
        btn->setIconOnly(wOpt.icon, wOpt.tooltip);
        const std::string wfId = wOpt.id;
        btn->onClick.connect([this, wfId]() {
            auto* sg = activeGroup();
            if (!sg) return;
            auto nextParams = sg->oscParams;
            nextParams.waveform = wfId;
            m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                m_ctrl.getProjectManager(), sg->id, "oscParams", sg->oscParams.toJson(), nextParams.toJson()));
        });
        m_waveButtons.emplace_back(wOpt.id, btn);
    }

    m_waveformPlot = m_oscCard->emplaceChild<guik::WaveformPlot>(&m_app);
    m_waveformPlot->style().height = 76.0f;

    auto* oscKnobRow = m_oscCard->emplaceChild<guik::Widget>(&m_app);
    oscKnobRow->style().direction = guik::FlexDirection::Row;
    oscKnobRow->style().justify_content = guik::JustifyContent::SpaceAround;
    oscKnobRow->setGap(guik::SpacingToken::Xs);

    m_octKnob = makeCompactKnob(m_app, oscKnobRow, "Oct", "", -3.0, 3.0, 0.0);
    m_semiKnob = makeCompactKnob(m_app, oscKnobRow, "Semi", "st", -12.0, 12.0, 0.0);
    m_fineKnob = makeCompactKnob(m_app, oscKnobRow, "Fine", "ct", -100.0, 100.0, 0.0);
    m_fineKnob->setBipolar(true);
    m_oscVolKnob = makeCompactKnob(m_app, oscKnobRow, "Vol", "dB", -48.0, 12.0, 0.0);
    m_oscPanKnob = makeCompactKnob(m_app, oscKnobRow, "Pan", "", -100.0, 100.0, 0.0);
    m_oscPanKnob->setBipolar(true);

    auto commitTuning = [this]() {
        if (m_syncing) return;
        auto* sg = activeGroup();
        if (!sg) return;
        const double nextTuning = std::round(m_octKnob->value()) * 12.0 +
                                  std::round(m_semiKnob->value()) +
                                  (m_fineKnob->value() / 100.0);
        m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
            m_ctrl.getProjectManager(), sg->id, "tuning", sg->tuning, nextTuning));
    };
    m_octKnob->onValueCommitted.connect([commitTuning](double) { commitTuning(); });
    m_semiKnob->onValueCommitted.connect([commitTuning](double) { commitTuning(); });
    m_fineKnob->onValueCommitted.connect([commitTuning](double) { commitTuning(); });
    m_oscVolKnob->onValueCommitted.connect([this](double v) {
        if (m_syncing) return;
        if (auto* sg = activeGroup()) {
            m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                m_ctrl.getProjectManager(), sg->id, "volume", sg->volume, v));
        }
    });
    m_oscPanKnob->onValueCommitted.connect([this](double v) {
        if (m_syncing) return;
        if (auto* sg = activeGroup()) {
            m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                m_ctrl.getProjectManager(), sg->id, "pan", sg->pan, v));
        }
    });

    // Extra row: Wavetable
    m_wtExtraRow = m_oscCard->emplaceChild<guik::Widget>(&m_app);
    m_wtExtraRow->style().direction = guik::FlexDirection::Column;
    m_wtExtraRow->setGap(guik::SpacingToken::Xxs);
    m_wtExtraRow->setVisible(false);

    m_wtPosSlider = m_wtExtraRow->emplaceChild<guik::Slider>(&m_app);
    m_wtPosSlider->setLabel("WT Pos");
    m_wtPosSlider->setRange(0.0, 1.0);
    m_wtPosSlider->onValueCommitted.connect([this](double v) {
        if (m_syncing) return;
        if (auto* sg = activeGroup()) {
            auto next = sg->oscParams;
            next.wavetablePosition = v;
            m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                m_ctrl.getProjectManager(), sg->id, "oscParams", sg->oscParams.toJson(), next.toJson()));
        }
    });

    m_wtPathPicker = m_wtExtraRow->emplaceChild<guik::PathPicker>("", &m_app);
    m_wtPathPicker->setButtonLabel("WT File");
    m_wtPathPicker->onBrowseRequested.connect([this]() {
        guik::FileDialogs::openFiles(
            m_app, m_ownerWindow,
            {{"Wavetable Audio", "wav"}, {"All Files", "*"}},
            false, {},
            [this](std::vector<std::string> files) {
                if (files.empty()) return;
                if (auto* sg = activeGroup()) {
                    auto next = sg->oscParams;
                    next.wavetableFile = files.front();
                    m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                        m_ctrl.getProjectManager(), sg->id, "oscParams", sg->oscParams.toJson(), next.toJson()));
                }
            });
    });

    // Extra row: Pluck
    m_pluckExtraRow = m_oscCard->emplaceChild<guik::Widget>(&m_app);
    m_pluckExtraRow->style().direction = guik::FlexDirection::Row;
    m_pluckExtraRow->setVisible(false);
    m_pluckDampSlider = m_pluckExtraRow->emplaceChild<guik::Slider>(&m_app);
    m_pluckDampSlider->setLabel("Damping");
    m_pluckDampSlider->setRange(0.0, 1.0);
    m_pluckDampSlider->style().flex_grow = 1.0f;
    m_pluckDampSlider->onValueCommitted.connect([this](double v) {
        if (m_syncing) return;
        if (auto* sg = activeGroup()) {
            auto next = sg->oscParams;
            next.damping = v;
            m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                m_ctrl.getProjectManager(), sg->id, "oscParams", sg->oscParams.toJson(), next.toJson()));
        }
    });

    // Filter Card
    m_filterCard = col1->emplaceChild<guik::Card>("Filter", &m_app);
    m_filterCard->style().direction = guik::FlexDirection::Column;
    m_filterCard->setPadding(guik::SpacingToken::Sm);
    m_filterCard->setGap(guik::SpacingToken::Xs);

    auto* fltHeaderRow = m_filterCard->emplaceChild<guik::Widget>(&m_app);
    fltHeaderRow->style().direction = guik::FlexDirection::Row;
    fltHeaderRow->style().align_items = guik::AlignItems::Center;
    fltHeaderRow->setGap(guik::SpacingToken::Xs);

    m_filterToggle = fltHeaderRow->emplaceChild<guik::Toggle>(ds::tr("Sampling", "Filter"), &m_app);
    m_filterToggle->onValueChanged.connect([this](bool on) {
        if (m_syncing) return;
        if (auto* sg = activeGroup()) {
            m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                m_ctrl.getProjectManager(), sg->id, "filterEnabled", sg->filterEnabled, on));
        }
    });

    m_filterButtons.clear();
    for (const auto& fOpt : kFilterOptions) {
        auto* btn = fltHeaderRow->emplaceChild<guik::Button>("", guik::ButtonVariant::Ghost, &m_app);
        btn->setIconOnly(fOpt.icon, fOpt.tooltip);
        const std::string fType = fOpt.id;
        btn->onClick.connect([this, fType]() {
            if (auto* sg = activeGroup()) {
                m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                    m_ctrl.getProjectManager(), sg->id, "filterType", sg->filterType, fType));
            }
        });
        m_filterButtons.emplace_back(fOpt.id, btn);
    }

    m_filterPlot = m_filterCard->emplaceChild<guik::FilterResponsePlot>(&m_app);
    m_filterPlot->style().height = 74.0f;

    auto* fltKnobRow = m_filterCard->emplaceChild<guik::Widget>(&m_app);
    fltKnobRow->style().direction = guik::FlexDirection::Row;
    fltKnobRow->style().justify_content = guik::JustifyContent::SpaceAround;
    fltKnobRow->setGap(guik::SpacingToken::Xs);

    m_cutoffKnob = makeCompactKnob(m_app, fltKnobRow, "Cutoff", "Hz", 20.0, 20000.0, 1000.0, guik::RangeScale::Logarithmic);
    m_resoKnob = makeCompactKnob(m_app, fltKnobRow, "Reso", "Q", 0.5, 12.0, 1.0);
    m_envDepthKnob = makeCompactKnob(m_app, fltKnobRow, "Env", "", -1.0, 1.0, 0.0);
    m_envDepthKnob->setBipolar(true);
    m_keyTrackKnob = makeCompactKnob(m_app, fltKnobRow, "KeyTrk", "", 0.0, 1.0, 0.0);

    auto connectFilterKnob = [this](guik::Knob* k, const std::string& prop) {
        k->onValueCommitted.connect([this, prop](double v) {
            if (m_syncing) return;
            auto* sg = activeGroup();
            if (!sg) return;
            double oldV = 0.0;
            if (prop == "filterCutoff") oldV = sg->filterCutoff;
            else if (prop == "filterResonance") oldV = sg->filterResonance;
            else if (prop == "filterEnvDepth") oldV = sg->filterEnvDepth;
            else if (prop == "filterKeyTrack") oldV = sg->filterKeyTrack;
            m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                m_ctrl.getProjectManager(), sg->id, prop, oldV, v));
        });
    };
    connectFilterKnob(m_cutoffKnob, "filterCutoff");
    connectFilterKnob(m_resoKnob, "filterResonance");
    connectFilterKnob(m_envDepthKnob, "filterEnvDepth");
    connectFilterKnob(m_keyTrackKnob, "filterKeyTrack");

    auto* addOscWideBtn = col1->emplaceChild<guik::Button>(ds::tr("Sampling", "AddOsc"), guik::ButtonVariant::Outline, &m_app);
    addOscWideBtn->setLeadingIcon("node_synth");
    addOscWideBtn->onClick.connect([this]() { addSampleGroup(true); });

    // =========================================================================
    // Column 2 (Center): Dual Envelopes (Amp + Mod) & Legato / Glide
    // =========================================================================
    auto* col2 = colsRow->emplaceChild<guik::Widget>(&m_app);
    col2->style().direction = guik::FlexDirection::Column;
    col2->style().flex_grow = 1.15f;
    col2->style().min_width = 280.0f;
    col2->setGap(guik::SpacingToken::Sm);

    auto* envCard = col2->emplaceChild<guik::Card>("Envelopes (ADSR)", &m_app);
    envCard->style().direction = guik::FlexDirection::Column;
    envCard->setPadding(guik::SpacingToken::Sm);
    envCard->setGap(guik::SpacingToken::Xs);

    auto makeAdsrBlock = [&](const std::string& caption,
                             const std::string& propName,
                             guik::ADSREnvelopeEditor*& outEd,
                             guik::Knob*& kA,
                             guik::Knob*& kD,
                             guik::Knob*& kS,
                             guik::Knob*& kR) {
        auto* lbl = envCard->emplaceChild<guik::Label>(caption, &m_app);
        lbl->setRole(guik::TextRole::Caption);

        outEd = envCard->emplaceChild<guik::ADSREnvelopeEditor>(&m_app);
        outEd->style().height = 72.0f;
        outEd->onEnvelopeCommitted.connect([this, propName](float a, float d, float s, float r) {
            if (m_syncing) return;
            auto* sg = activeGroup();
            if (!sg) return;
            ADSR oldE = (propName == "ampEnv") ? sg->ampEnv : sg->modEnv;
            ADSR nextE = oldE;
            nextE.attack = envVisualToSec(a);
            nextE.decay = envVisualToSec(d);
            nextE.sustain = static_cast<double>(std::clamp(s, 0.0f, 1.0f));
            nextE.release = envVisualToSec(r);
            m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                m_ctrl.getProjectManager(), sg->id, propName, oldE.toJson(), nextE.toJson()));
        });

        auto* row = envCard->emplaceChild<guik::Widget>(&m_app);
        row->style().direction = guik::FlexDirection::Row;
        row->style().justify_content = guik::JustifyContent::SpaceAround;
        row->setGap(guik::SpacingToken::Xs);

        kA = makeCompactKnob(m_app, row, "Attack", "s", 0.0, 5.0, 0.01);
        kD = makeCompactKnob(m_app, row, "Decay", "s", 0.0, 5.0, 0.25);
        kS = makeCompactKnob(m_app, row, "Sustain", "", 0.0, 1.0, 1.0);
        kR = makeCompactKnob(m_app, row, "Release", "s", 0.0, 5.0, 0.25);

        auto commitField = [this, propName](int fieldIdx, double v) {
            if (m_syncing) return;
            auto* sg = activeGroup();
            if (!sg) return;
            ADSR oldE = (propName == "ampEnv") ? sg->ampEnv : sg->modEnv;
            ADSR nextE = oldE;
            if (fieldIdx == 0) nextE.attack = v;
            else if (fieldIdx == 1) nextE.decay = v;
            else if (fieldIdx == 2) nextE.sustain = v;
            else nextE.release = v;
            m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                m_ctrl.getProjectManager(), sg->id, propName, oldE.toJson(), nextE.toJson()));
        };
        kA->onValueCommitted.connect([commitField](double v) { commitField(0, v); });
        kD->onValueCommitted.connect([commitField](double v) { commitField(1, v); });
        kS->onValueCommitted.connect([commitField](double v) { commitField(2, v); });
        kR->onValueCommitted.connect([commitField](double v) { commitField(3, v); });
    };

    makeAdsrBlock("Amplitude", "ampEnv", m_ampEnvEditor, m_ampA, m_ampD, m_ampS, m_ampR);
    envCard->emplaceChild<guik::Divider>(false, &m_app);
    makeAdsrBlock("Modulation", "modEnv", m_modEnvEditor, m_modA, m_modD, m_modS, m_modR);

    auto* glideCard = col2->emplaceChild<guik::Card>("Legato & Glide", &m_app);
    glideCard->style().direction = guik::FlexDirection::Row;
    glideCard->style().align_items = guik::AlignItems::Center;
    glideCard->setPadding(guik::SpacingToken::Sm);
    glideCard->setGap(guik::SpacingToken::Md);

    auto* gmField = glideCard->emplaceChild<guik::FormField>("Mode", guik::FormFieldLayout::Column, &m_app);
    gmField->style().flex_grow = 1.0f;
    m_glideModeCombo = gmField->setControl<guik::DropdownList>(&m_app);
    m_glideModeCombo->setOptions(kGlideModes);
    m_glideModeCombo->onSelectionChanged.connect([this](size_t idx, std::string_view) {
        if (m_syncing || idx >= kGlideModes.size()) return;
        auto* sg = activeGroup();
        if (!sg) return;
        auto* pm = m_ctrl.getProjectManager();
        const std::string mode = kGlideModes[idx];
        auto* undo = pm->getUndoStack();
        undo->beginMacro("Glide Mode");
        undo->push(std::make_unique<ModifyPropertyCommand>(pm, sg->id, "glideMode", sg->glideMode, mode));
        undo->push(std::make_unique<ModifyPropertyCommand>(pm, sg->id, "legatoEnabled", sg->legatoEnabled, mode != "off"));
        undo->endMacro();
    });

    m_glideKnob = makeCompactKnob(m_app, glideCard, "Glide", "s", 0.0, 1.0, 0.05);
    m_glideKnob->onValueCommitted.connect([this](double v) {
        if (m_syncing) return;
        if (auto* sg = activeGroup()) {
            m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                m_ctrl.getProjectManager(), sg->id, "glideTime", sg->glideTime, v));
        }
    });

    // =========================================================================
    // Column 3 (Right): Global LFO Editor + "+ Add LFO"
    // =========================================================================
    auto* col3 = colsRow->emplaceChild<guik::Widget>(&m_app);
    col3->style().direction = guik::FlexDirection::Column;
    col3->style().flex_grow = 0.9f;
    col3->style().min_width = 240.0f;
    col3->setGap(guik::SpacingToken::Sm);

    m_lfoCard = col3->emplaceChild<guik::Card>("LFO", &m_app);
    m_lfoCard->style().direction = guik::FlexDirection::Column;
    m_lfoCard->setPadding(guik::SpacingToken::Sm);
    m_lfoCard->setGap(guik::SpacingToken::Xs);

    auto* lfoShapesRow = m_lfoCard->emplaceChild<guik::Widget>(&m_app);
    lfoShapesRow->style().direction = guik::FlexDirection::Row;
    lfoShapesRow->style().justify_content = guik::JustifyContent::Center;
    lfoShapesRow->setGap(guik::SpacingToken::Xs);

    auto mutatePrimaryLfo = [this](const std::function<void(LFO&)>& mutator, const std::string& label) {
        auto* pm = m_ctrl.getProjectManager();
        auto* audio = pm ? pm->getAudioState() : nullptr;
        if (!audio) return;
        if (audio->getGlobalLfos().empty()) {
            LFO created;
            created.name = "LFO 1";
            mutator(created);
            pm->getUndoStack()->push(std::make_unique<AddLfoCommand>(pm, created));
            return;
        }
        const LFO oldLfo = audio->getGlobalLfos().front();
        LFO nextLfo = oldLfo;
        mutator(nextLfo);
        pm->getUndoStack()->push(std::make_unique<ModifyLfoCommand>(pm, oldLfo.id, oldLfo, nextLfo));
        (void)label;
    };

    m_lfoButtons.clear();
    for (const auto& lOpt : kLfoShapeOptions) {
        auto* btn = lfoShapesRow->emplaceChild<guik::Button>("", guik::ButtonVariant::Ghost, &m_app);
        btn->setIconOnly(lOpt.icon, lOpt.tooltip);
        const std::string shapeId = lOpt.id;
        btn->onClick.connect([mutatePrimaryLfo, shapeId]() {
            mutatePrimaryLfo([&](LFO& l) { l.shape = shapeId; }, "LFO Shape");
        });
        m_lfoButtons.emplace_back(lOpt.id, btn);
    }

    m_lfoEditor = m_lfoCard->emplaceChild<guik::LfoEditor>(&m_app);
    m_lfoEditor->style().height = 80.0f;

    auto* lfoKnobRow = m_lfoCard->emplaceChild<guik::Widget>(&m_app);
    lfoKnobRow->style().direction = guik::FlexDirection::Row;
    lfoKnobRow->style().justify_content = guik::JustifyContent::SpaceAround;
    lfoKnobRow->setGap(guik::SpacingToken::Xs);

    m_lfoRateKnob = makeCompactKnob(m_app, lfoKnobRow, "Rate", "Hz", 0.05, 20.0, 1.0);
    m_lfoDepthKnob = makeCompactKnob(m_app, lfoKnobRow, "Depth", "", 0.0, 1.0, 0.5);
    m_lfoPhaseKnob = makeCompactKnob(m_app, lfoKnobRow, "Phase", "", 0.0, 1.0, 0.0);

    m_lfoRateKnob->onValueCommitted.connect([this, mutatePrimaryLfo](double v) {
        if (m_syncing) return;
        mutatePrimaryLfo([v](LFO& l) { l.frequency = v; }, "LFO Rate");
    });
    m_lfoDepthKnob->onValueCommitted.connect([this, mutatePrimaryLfo](double v) {
        if (m_syncing) return;
        mutatePrimaryLfo([v](LFO& l) { l.amount = v; }, "LFO Depth");
    });
    m_lfoPhaseKnob->onValueCommitted.connect([this, mutatePrimaryLfo](double v) {
        if (m_syncing) return;
        mutatePrimaryLfo([v](LFO& l) { l.phase = v; }, "LFO Phase");
    });

    m_addLfoBtn = col3->emplaceChild<guik::Button>("+ Add LFO", guik::ButtonVariant::Outline, &m_app);
    m_addLfoBtn->setLeadingIcon("node_lfo");
    m_addLfoBtn->onClick.connect([this]() {
        auto* pm = m_ctrl.getProjectManager();
        if (!pm || !pm->getAudioState()) return;
        LFO lfo;
        lfo.name = "LFO " + std::to_string(pm->getAudioState()->getGlobalLfos().size() + 1);
        lfo.amount = 0.25;
        pm->getUndoStack()->push(std::make_unique<AddLfoCommand>(pm, lfo));
    });
}

SamplingWorkspaceView::~SamplingWorkspaceView() {
    if (m_alive) m_alive->store(false, std::memory_order_release);
}

void SamplingWorkspaceView::refreshLocalization() {
    if (m_addGrpBtn) m_addGrpBtn->setLabel(ds::tr("Sampling", "AddGroup"));
    if (m_addOscBtn) m_addOscBtn->setLabel(ds::tr("Sampling", "AddOsc"));
    if (m_delGrpBtn) m_delGrpBtn->setTooltipText(ds::tr("Sampling", "DeleteGroup"));
    if (m_importBtn) m_importBtn->setLabel(ds::tr("Sampling", "Import"));
    if (m_autoMapBtn) m_autoMapBtn->setLabel(ds::tr("Sampling", "AutoMap"));
    if (m_delZoneBtn) m_delZoneBtn->setTooltipText(ds::tr("Sampling", "DeleteZone"));
    if (m_filterToggle) m_filterToggle->setLabel(ds::tr("Sampling", "Filter"));
}

void SamplingWorkspaceView::scheduleRefresh() {
    if (m_refreshScheduled) return;
    m_refreshScheduled = true;
    auto alive = m_alive;
    m_app.post([this, alive]() {
        if (!alive->load(std::memory_order_acquire)) return;
        m_refreshScheduled = false;
        refresh();
    });
}

SampleGroup* SamplingWorkspaceView::activeGroup() const {
    auto* pm = m_ctrl.getProjectManager();
    if (!pm) return nullptr;
    if (!m_selection.selectedNodeId().isNull()) {
        if (Node* n = pm->getNode(m_selection.selectedNodeId()); n && n->type == "SampleGroup") {
            return static_cast<SampleGroup*>(n);
        }
    }
    for (const auto& id : m_groupIds) {
        if (Node* n = pm->getNode(id); n && n->type == "SampleGroup") {
            return static_cast<SampleGroup*>(n);
        }
    }
    return nullptr;
}

void SamplingWorkspaceView::ensureActiveGroupSelected() {
    if (!m_groupIds.empty()) {
        auto* pm = m_ctrl.getProjectManager();
        Node* sel = pm->getNode(m_selection.selectedNodeId());
        if (!sel || sel->type != "SampleGroup") {
            m_selection.selectNode(m_groupIds.front(), -1);
        }
    }
}

void SamplingWorkspaceView::refresh() {
    auto* pm = m_ctrl.getProjectManager();
    if (!pm) return;

    m_syncing = true;
    m_groupIds.clear();
    std::vector<std::string> groupNames;
    for (const auto& [id, node] : pm->getAllNodes()) {
        if (node && node->type == "SampleGroup") {
            const auto* sg = static_cast<const SampleGroup*>(node.get());
            m_groupIds.push_back(id);
            groupNames.push_back(sg->name.empty() ? "Sample Group" : sg->name);
        }
    }

    if (m_groupDropdown) m_groupDropdown->setOptions(groupNames);
    if (m_delGrpBtn) m_delGrpBtn->setEnabled(m_groupIds.size() > 1);

    SampleGroup* sg = activeGroup();
    if (sg && m_groupDropdown) {
        for (size_t i = 0; i < m_groupIds.size(); ++i) {
            if (m_groupIds[i] == sg->id) {
                m_groupDropdown->setSelectedIndex(i, false);
                break;
            }
        }
    }

    const bool isSynth = (sg != nullptr && sg->isOscillator);
    if (m_groupTypeBadge && m_groupTypeBadgeLabel) {
        const guik::Color bg = isSynth
            ? guik::Color::fromHex("#2ECC71")
            : m_app.tokens().color.accent.primary;
        m_groupTypeBadge->setBackground(bg);
        m_groupTypeBadgeLabel->setText(isSynth ? "SYNTH" : "GROUP");
        m_groupTypeBadgeLabel->setColor(guik::Color::accessibleInkFor(bg));
    }

    if (m_importBtn) m_importBtn->setVisible(!isSynth);
    if (m_mapModeCombo) m_mapModeCombo->setVisible(!isSynth);
    if (m_autoMapBtn) m_autoMapBtn->setVisible(!isSynth);
    if (m_delZoneBtn) m_delZoneBtn->setVisible(!isSynth);
    if (m_zoneNavGroup) m_zoneNavGroup->setVisible(!isSynth);

    std::vector<guik::SampleZone> uiZones;
    std::vector<guik::KeyRangeHighlight> highlights;
    if (sg) {
        uiZones.reserve(sg->zones.size());
        for (size_t i = 0; i < sg->zones.size(); ++i) {
            const auto& z = sg->zones[i];
            guik::SampleZone sz;
            sz.id = static_cast<uint64_t>(i + 1);
            sz.sample_name = filenameOnly(z.samplePath);
            sz.lo_note = static_cast<uint8_t>(std::clamp(z.loNote, 0, 127));
            sz.hi_note = static_cast<uint8_t>(std::clamp(z.hiNote, 0, 127));
            sz.root_note = static_cast<uint8_t>(std::clamp(z.rootNote, 0, 127));
            sz.lo_vel = static_cast<uint8_t>(std::clamp(z.loVel, 1, 127));
            sz.hi_vel = static_cast<uint8_t>(std::clamp(z.hiVel, 1, 127));
            sz.rr_group = static_cast<uint8_t>(std::clamp(z.seqPosition, 1, 32));
            sz.selected = (static_cast<int>(i) == m_selection.selectedZoneIndex() &&
                           m_selection.selectedNodeId() == sg->id);
            sz.is_keyswitch = (z.keySwitchNote >= 0);
            uiZones.push_back(std::move(sz));

            highlights.push_back({sz.lo_note, sz.hi_note, std::nullopt, false});
            if (z.keySwitchNote >= 0 && z.keySwitchNote <= 127) {
                const auto ks = static_cast<uint8_t>(z.keySwitchNote);
                highlights.push_back({ks, ks, std::nullopt, true});
            }
        }
        if (m_groupInfoLabel) {
            m_groupInfoLabel->setText(isSynth
                ? ("Osc: " + sg->oscParams.waveform)
                : (std::to_string(sg->zones.size()) + " zones"));
        }
    } else if (m_groupInfoLabel) {
        m_groupInfoLabel->setText("No sample group");
    }

    if (m_zoneEditor) {
        m_zoneEditor->setVisible(!isSynth);
        m_zoneEditor->setZones(std::move(uiZones));
    }
    if (m_keyboard) m_keyboard->setKeyHighlights(std::move(highlights));
    refreshSynthPanel(sg);

    m_syncing = false;
}

void SamplingWorkspaceView::refreshSynthPanel(const SampleGroup* sg) {
    if (!m_synthWorkspace) return;
    const bool show = (sg != nullptr && sg->isOscillator);
    m_synthWorkspace->setVisible(show);
    if (!show) return;

    if (m_oscCard) m_oscCard->setTitle("Oscillator — " + sg->oscParams.waveform);
    if (m_oscEnableToggle) m_oscEnableToggle->setChecked(sg->oscEnabled, false);
    for (const auto& [wfId, btn] : m_waveButtons) {
        if (btn) btn->setVariant(wfId == sg->oscParams.waveform ? guik::ButtonVariant::Primary : guik::ButtonVariant::Ghost);
    }
    if (m_waveformPlot) m_waveformPlot->setWaveform(toOscVisualWave(sg->oscParams.waveform));

    double oct = 0.0, semi = 0.0, fine = 0.0;
    decomposeTuning(sg->tuning, oct, semi, fine);
    if (m_octKnob) m_octKnob->setValue(oct, false);
    if (m_semiKnob) m_semiKnob->setValue(semi, false);
    if (m_fineKnob) m_fineKnob->setValue(fine, false);
    if (m_oscVolKnob) m_oscVolKnob->setValue(sg->volume, false);
    if (m_oscPanKnob) m_oscPanKnob->setValue(sg->pan, false);

    const std::string wfLow = ds::toLowerAscii(sg->oscParams.waveform);
    if (m_wtExtraRow) {
        m_wtExtraRow->setVisible(wfLow == "wavetable");
        if (m_wtPosSlider) m_wtPosSlider->setValue(sg->oscParams.wavetablePosition, false);
        if (m_wtPathPicker) m_wtPathPicker->setPath(sg->oscParams.wavetableFile, false);
    }
    if (m_pluckExtraRow) {
        m_pluckExtraRow->setVisible(wfLow == "pluck" || wfLow == "pluck1");
        if (m_pluckDampSlider) m_pluckDampSlider->setValue(sg->oscParams.damping, false);
    }

    if (m_filterCard) m_filterCard->setTitle("Filter — " + sg->filterType);
    if (m_filterToggle) m_filterToggle->setChecked(sg->filterEnabled, false);
    for (const auto& [fId, btn] : m_filterButtons) {
        if (btn) btn->setVariant(fId == sg->filterType ? guik::ButtonVariant::Primary : guik::ButtonVariant::Ghost);
    }
    if (m_filterPlot) {
        m_filterPlot->setCutoffHz(static_cast<float>(sg->filterCutoff));
        m_filterPlot->setCurveEvaluator([ft = sg->filterType, fc = sg->filterCutoff, q = sg->filterResonance](float freqHz) {
            return evalFilterResponseDb(ft, fc, q, freqHz);
        });
    }
    if (m_cutoffKnob) m_cutoffKnob->setValue(sg->filterCutoff, false);
    if (m_resoKnob) m_resoKnob->setValue(sg->filterResonance, false);
    if (m_envDepthKnob) m_envDepthKnob->setValue(sg->filterEnvDepth, false);
    if (m_keyTrackKnob) m_keyTrackKnob->setValue(sg->filterKeyTrack, false);

    if (m_ampEnvEditor) {
        m_ampEnvEditor->setParams(envSecToVisual(sg->ampEnv.attack),
                                  envSecToVisual(sg->ampEnv.decay),
                                  static_cast<float>(sg->ampEnv.sustain),
                                  envSecToVisual(sg->ampEnv.release));
    }
    if (m_ampA) m_ampA->setValue(sg->ampEnv.attack, false);
    if (m_ampD) m_ampD->setValue(sg->ampEnv.decay, false);
    if (m_ampS) m_ampS->setValue(sg->ampEnv.sustain, false);
    if (m_ampR) m_ampR->setValue(sg->ampEnv.release, false);

    if (m_modEnvEditor) {
        m_modEnvEditor->setParams(envSecToVisual(sg->modEnv.attack),
                                  envSecToVisual(sg->modEnv.decay),
                                  static_cast<float>(sg->modEnv.sustain),
                                  envSecToVisual(sg->modEnv.release));
    }
    if (m_modA) m_modA->setValue(sg->modEnv.attack, false);
    if (m_modD) m_modD->setValue(sg->modEnv.decay, false);
    if (m_modS) m_modS->setValue(sg->modEnv.sustain, false);
    if (m_modR) m_modR->setValue(sg->modEnv.release, false);

    if (m_glideModeCombo) {
        const std::string effMode = !sg->glideMode.empty() ? sg->glideMode : (sg->legatoEnabled ? "legato" : "off");
        m_glideModeCombo->setSelectedIndex(indexOfString(kGlideModes, effMode), false);
    }
    if (m_glideKnob) m_glideKnob->setValue(sg->glideTime, false);

    const auto* audio = m_ctrl.getProjectManager()->getAudioState();
    LFO primaryLfo;
    if (audio && !audio->getGlobalLfos().empty()) {
        primaryLfo = audio->getGlobalLfos().front();
    }
    if (m_lfoCard) m_lfoCard->setTitle("LFO — " + primaryLfo.shape);
    for (const auto& [sId, btn] : m_lfoButtons) {
        if (btn) btn->setVariant(sId == ds::toLowerAscii(primaryLfo.shape) ? guik::ButtonVariant::Primary : guik::ButtonVariant::Ghost);
    }
    if (m_lfoEditor) {
        m_lfoEditor->setShape(toLfoVisualShape(primaryLfo.shape));
        m_lfoEditor->setPhaseOffset(static_cast<float>(primaryLfo.phase));
    }
    if (m_lfoRateKnob) m_lfoRateKnob->setValue(primaryLfo.frequency, false);
    if (m_lfoDepthKnob) m_lfoDepthKnob->setValue(primaryLfo.amount, false);
    if (m_lfoPhaseKnob) m_lfoPhaseKnob->setValue(primaryLfo.phase, false);
}

void SamplingWorkspaceView::addSampleGroup(bool asOscillator) {
    auto* pm = m_ctrl.getProjectManager();
    auto group = std::make_unique<SampleGroup>();
    const size_t idx = m_groupIds.size() + 1;
    group->name = asOscillator ? ("Synth Osc " + std::to_string(idx)) : ("Group " + std::to_string(idx));
    group->isOscillator = asOscillator;
    if (asOscillator) {
        group->oscParams.waveform = "saw";
        group->ampEnv.attack = 0.01;
        group->ampEnv.decay = 0.25;
        group->ampEnv.sustain = 0.7;
        group->ampEnv.release = 0.3;
    }
    const ds::Uuid newId = group->id;
    const Point2D pos{120.0 + static_cast<double>(idx) * 28.0, 120.0 + static_cast<double>(idx) * 24.0};
    pm->getUndoStack()->push(std::make_unique<AddNodeCommand>(pm, std::move(group), pos));
    m_selection.selectNode(newId, -1);
}

void SamplingWorkspaceView::deleteActiveGroup() {
    auto* sg = activeGroup();
    if (!sg || m_groupIds.size() <= 1) return;
    auto* pm = m_ctrl.getProjectManager();
    const ds::Uuid delId = sg->id;
    pm->getUndoStack()->push(std::make_unique<RemoveNodeCommand>(pm, delId));
    m_selection.clearAll();
}

void SamplingWorkspaceView::importSamplesDialog() {
    guik::FileDialogs::openFiles(
        m_app,
        m_ownerWindow,
        {{"Audio Files (WAV, FLAC, AIFF)", "wav;flac;aif;aiff"}, {"All Files", "*"}},
        true,
        {},
        [this](std::vector<std::string> files) {
            if (!files.empty()) importSampleFiles(files);
        });
}

void SamplingWorkspaceView::importSampleFiles(const std::vector<std::string>& paths, int dropNote, int dropVel) {
    if (paths.empty()) return;
    SampleGroup* sg = activeGroup();
    if (!sg) {
        addSampleGroup(false);
        sg = activeGroup();
        if (!sg) return;
    }

    const auto mode = (m_mapModeCombo && m_mapModeCombo->selectedIndex() == 1)
                          ? AutoMapper::MappingMode::Percussive
                          : AutoMapper::MappingMode::Tonal;

    std::vector<Zone> mapped;
    if (paths.size() == 1 && dropNote >= 0) {
        Zone z;
        z.samplePath = paths.front();
        z.rootNote = std::clamp(dropNote, 0, 127);
        z.loNote = (mode == AutoMapper::MappingMode::Percussive) ? z.rootNote : std::clamp(dropNote - 2, 0, 127);
        z.hiNote = (mode == AutoMapper::MappingMode::Percussive) ? z.rootNote : std::clamp(dropNote + 2, 0, 127);
        z.loVel = (dropVel > 0) ? std::clamp(dropVel - 20, 1, 127) : 1;
        z.hiVel = (dropVel > 0) ? std::clamp(dropVel + 20, 1, 127) : 127;
        mapped.push_back(std::move(z));
    } else {
        mapped = AutoMapper::mapFiles(paths, mode, dropNote >= 0 ? dropNote : 60);
    }

    if (mapped.empty()) return;
    auto* pm = m_ctrl.getProjectManager();
    const int firstIdx = static_cast<int>(sg->zones.size());
    pm->getUndoStack()->push(std::make_unique<AddMultipleZonesCommand>(pm, sg->id, mapped));
    m_selection.selectZone(sg->id, firstIdx);
}

void SamplingWorkspaceView::autoMapActiveGroup() {
    auto* sg = activeGroup();
    if (!sg || sg->zones.empty()) return;

    std::vector<std::string> files;
    files.reserve(sg->zones.size());
    for (const auto& z : sg->zones) files.push_back(z.samplePath);

    const auto mode = (m_mapModeCombo && m_mapModeCombo->selectedIndex() == 1)
                          ? AutoMapper::MappingMode::Percussive
                          : AutoMapper::MappingMode::Tonal;

    const auto remapped = AutoMapper::mapFiles(files, mode, 60);
    if (remapped.size() != sg->zones.size()) return;

    std::vector<int> indices;
    std::vector<Zone> oldZones;
    for (size_t i = 0; i < sg->zones.size(); ++i) {
        indices.push_back(static_cast<int>(i));
        oldZones.push_back(sg->zones[i]);
    }
    auto* pm = m_ctrl.getProjectManager();
    pm->getUndoStack()->push(std::make_unique<ModifyMultipleZonesCommand>(pm, sg->id, indices, oldZones, remapped));
}

void SamplingWorkspaceView::deleteSelectedZone() {
    auto* sg = activeGroup();
    const int idx = m_selection.selectedZoneIndex();
    if (!sg || idx < 0 || idx >= static_cast<int>(sg->zones.size())) return;
    auto* pm = m_ctrl.getProjectManager();
    pm->getUndoStack()->push(std::make_unique<RemoveZoneCommand>(pm, sg->id, idx));
    m_selection.selectNode(sg->id, -1);
}

} // namespace ds::ui
