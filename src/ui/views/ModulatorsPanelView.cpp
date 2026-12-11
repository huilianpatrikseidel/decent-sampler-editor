#include "ui/views/ModulatorsPanelView.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "commands/ModifyPropertyCommand.h"
#include "common/I18n.h"
#include "common/Utf8.h"

namespace ds::ui {

namespace {

const std::vector<std::string> kLfoShapes = {"sine", "triangle", "saw", "square"};
const std::vector<std::string> kDestinations = {"Pitch", "Volume", "Pan", "Cutoff", "Resonance"};
const std::vector<std::string> kTranslations = {"linear", "table", "fixed_value"};
const std::vector<std::string> kSeqRates = {"0.5x", "1x (1/4)", "2x (1/8)", "4x (1/16)"};
const std::vector<std::string> kSeqDirections = {"Forward", "Reverse", "Ping-Pong", "Random"};
constexpr std::array<double, 4> kSeqRateVals = {0.5, 1.0, 2.0, 4.0};
constexpr std::array<int, 4> kDefaultLaneNotes = {72, 67, 64, 60}; // C5, G4, E4, C4

constexpr float kMaxEnvVisualSec = 5.0f;

float secToVisual(double sec) noexcept {
    return std::clamp(static_cast<float>(sec) / kMaxEnvVisualSec * 0.45f, 0.002f, 0.45f);
}

double visualToSec(float v) noexcept {
    return static_cast<double>(std::clamp(v, 0.001f, 0.45f)) / 0.45 * static_cast<double>(kMaxEnvVisualSec);
}

guik::LfoVisualShape toVisualShape(const std::string& shape) {
    if (shape == "triangle") return guik::LfoVisualShape::Triangle;
    if (shape == "saw") return guik::LfoVisualShape::Saw;
    if (shape == "square") return guik::LfoVisualShape::Square;
    return guik::LfoVisualShape::Sine;
}

size_t indexOfStr(const std::vector<std::string>& list, const std::string& v) {
    for (size_t i = 0; i < list.size(); ++i) {
        if (list[i] == v) return i;
    }
    return 0;
}

int noteToLane(int midiNote, const std::vector<int>& laneNotes) noexcept {
    int bestLane = 0;
    int bestDist = 999;
    for (size_t l = 0; l < laneNotes.size(); ++l) {
        const int d = std::abs(laneNotes[l] - midiNote);
        if (d < bestDist) {
            bestDist = d;
            bestLane = static_cast<int>(l);
        }
    }
    return bestLane;
}

} // namespace

// ============================================================================
// ModulatorsPanelView
// ============================================================================
ModulatorsPanelView::ModulatorsPanelView(guik::ApplicationContext& app,
                                         guik::Widget* parent,
                                         ApplicationController& ctrl,
                                         SelectionState& selection)
    : m_app(app), m_ctrl(ctrl), m_selection(selection) {
    m_root = parent->emplaceChild<guik::Container>(&m_app);
    m_root->style().direction = guik::FlexDirection::Row;
    m_root->style().flex_grow = 1.0f;
    m_root->setPadding(guik::SpacingToken::Sm);
    m_root->setGap(guik::SpacingToken::Md);

    // Left: Global LFOs
    auto* lfoCol = m_root->emplaceChild<guik::Widget>(&m_app);
    lfoCol->style().direction = guik::FlexDirection::Column;
    lfoCol->style().flex_grow = 1.1f;
    lfoCol->setGap(guik::SpacingToken::Xs);

    auto* lfoHeader = lfoCol->emplaceChild<guik::Widget>(&m_app);
    lfoHeader->style().direction = guik::FlexDirection::Row;
    lfoHeader->style().align_items = guik::AlignItems::Center;
    lfoHeader->setGap(guik::SpacingToken::Xs);

    m_lfoTitleLbl = lfoHeader->emplaceChild<guik::Label>(ds::tr("Modulators", "GlobalLfos"), &m_app);
    m_lfoTitleLbl->setRole(guik::TextRole::SectionTitle);
    m_lfoTitleLbl->style().flex_grow = 1.0f;

    m_addLfoBtn = lfoHeader->emplaceChild<guik::Button>(ds::tr("Modulators", "AddLfo"), guik::ButtonVariant::Secondary, &m_app);
    m_addLfoBtn->onClick.connect([this]() { addLfo(); });

    m_remLfoBtn = lfoHeader->emplaceChild<guik::Button>(ds::tr("Modulators", "Remove"), guik::ButtonVariant::Secondary, &m_app);
    m_remLfoBtn->onClick.connect([this]() { removeSelectedLfo(); });

    auto* lfoBody = lfoCol->emplaceChild<guik::Widget>(&m_app);
    lfoBody->style().direction = guik::FlexDirection::Row;
    lfoBody->style().flex_grow = 1.0f;
    lfoBody->setGap(guik::SpacingToken::Sm);

    m_lfoList = lfoBody->emplaceChild<guik::Listbox>(&m_app);
    m_lfoList->style().width = 150.0f;
    m_lfoList->setEmptyMessage(ds::tr("Modulators", "NoLfos"));
    m_lfoList->onSelectionChanged.connect([this](size_t idx) {
        m_selectedLfoIdx = static_cast<int>(idx);
        refresh();
    });

    auto* lfoEditorCol = lfoBody->emplaceChild<guik::Widget>(&m_app);
    lfoEditorCol->style().direction = guik::FlexDirection::Column;
    lfoEditorCol->style().flex_grow = 1.0f;
    lfoEditorCol->setGap(guik::SpacingToken::Xs);

    m_lfoPreview = lfoEditorCol->emplaceChild<guik::LfoEditor>(&m_app);
    m_lfoPreview->style().height = 56.0f;

    auto* shapeField = lfoEditorCol->emplaceChild<guik::FormField>(ds::tr("Modulators", "Shape"), guik::FormFieldLayout::Row, &m_app);
    shapeField->setLabelWidth(64.0f);
    m_shapeCombo = shapeField->setControl<guik::DropdownList>(&m_app);
    m_shapeCombo->setOptions(kLfoShapes);
    m_shapeCombo->onSelectionChanged.connect([this](size_t idx, std::string_view) {
        if (m_syncing || idx >= kLfoShapes.size()) return;
        const auto& lfos = m_ctrl.getProjectManager()->getAudioState()->getGlobalLfos();
        if (m_selectedLfoIdx < 0 || m_selectedLfoIdx >= static_cast<int>(lfos.size())) return;
        LFO updated = lfos[static_cast<size_t>(m_selectedLfoIdx)];
        updated.shape = kLfoShapes[idx];
        m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyLfoCommand>(
            m_ctrl.getProjectManager(), updated.id, lfos[static_cast<size_t>(m_selectedLfoIdx)], updated));
    });

    m_freqSlider = lfoEditorCol->emplaceChild<guik::Slider>(&m_app);
    m_freqSlider->setLabel(ds::tr("Modulators", "Rate"));
    m_freqSlider->setRange(0.05, 20.0);
    m_freqSlider->setValueSuffix(" Hz");
    m_freqSlider->setShowValue(true);
    m_freqSlider->setDecimals(2);
    m_freqSlider->onValueCommitted.connect([this](double v) {
        if (m_syncing) return;
        const auto& lfos = m_ctrl.getProjectManager()->getAudioState()->getGlobalLfos();
        if (m_selectedLfoIdx < 0 || m_selectedLfoIdx >= static_cast<int>(lfos.size())) return;
        LFO updated = lfos[static_cast<size_t>(m_selectedLfoIdx)];
        updated.frequency = v;
        m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyLfoCommand>(
            m_ctrl.getProjectManager(), updated.id, lfos[static_cast<size_t>(m_selectedLfoIdx)], updated));
    });

    m_amountSlider = lfoEditorCol->emplaceChild<guik::Slider>(&m_app);
    m_amountSlider->setLabel(ds::tr("Modulators", "Depth"));
    m_amountSlider->setRange(0.0, 1.0);
    m_amountSlider->setShowValue(true);
    m_amountSlider->setDecimals(2);
    m_amountSlider->onValueCommitted.connect([this](double v) {
        if (m_syncing) return;
        const auto& lfos = m_ctrl.getProjectManager()->getAudioState()->getGlobalLfos();
        if (m_selectedLfoIdx < 0 || m_selectedLfoIdx >= static_cast<int>(lfos.size())) return;
        LFO updated = lfos[static_cast<size_t>(m_selectedLfoIdx)];
        updated.amount = v;
        m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyLfoCommand>(
            m_ctrl.getProjectManager(), updated.id, lfos[static_cast<size_t>(m_selectedLfoIdx)], updated));
    });

    // Right: Active Group Mod Matrix Routings + Mod Env ADSR
    auto* modCol = m_root->emplaceChild<guik::Widget>(&m_app);
    modCol->style().direction = guik::FlexDirection::Column;
    modCol->style().flex_grow = 1.4f;
    modCol->setGap(guik::SpacingToken::Xs);

    auto* modHeader = modCol->emplaceChild<guik::Widget>(&m_app);
    modHeader->style().direction = guik::FlexDirection::Row;
    modHeader->style().align_items = guik::AlignItems::Center;
    modHeader->setGap(guik::SpacingToken::Xs);

    m_modTitleLbl = modHeader->emplaceChild<guik::Label>(ds::tr("Modulators", "GroupRoutings"), &m_app);
    m_modTitleLbl->setRole(guik::TextRole::SectionTitle);
    m_modTitleLbl->style().flex_grow = 1.0f;

    m_addRtBtn = modHeader->emplaceChild<guik::Button>(ds::tr("Modulators", "AddRoute"), guik::ButtonVariant::Secondary, &m_app);
    m_addRtBtn->onClick.connect([this]() { addRouting(); });

    m_remRtBtn = modHeader->emplaceChild<guik::Button>(ds::tr("Modulators", "Remove"), guik::ButtonVariant::Ghost, &m_app);
    m_remRtBtn->onClick.connect([this]() { removeSelectedRouting(); });

    auto* modBody = modCol->emplaceChild<guik::Widget>(&m_app);
    modBody->style().direction = guik::FlexDirection::Row;
    modBody->style().flex_grow = 1.0f;
    modBody->setGap(guik::SpacingToken::Sm);

    auto* rtLeft = modBody->emplaceChild<guik::Widget>(&m_app);
    rtLeft->style().direction = guik::FlexDirection::Column;
    rtLeft->style().flex_grow = 1.2f;
    rtLeft->setGap(guik::SpacingToken::Xs);

    m_routingList = rtLeft->emplaceChild<guik::Listbox>(&m_app);
    m_routingList->style().flex_grow = 1.0f;
    m_routingList->setEmptyMessage(ds::tr("Modulators", "NoRoutings"));
    m_routingList->onSelectionChanged.connect([this](size_t idx) {
        m_selectedRoutingIdx = static_cast<int>(idx);
        syncRoutingEditor();
    });

    // Routing editor row
    auto* rtEditRow = rtLeft->emplaceChild<guik::Widget>(&m_app);
    rtEditRow->style().direction = guik::FlexDirection::Row;
    rtEditRow->style().align_items = guik::AlignItems::Center;
    rtEditRow->setGap(guik::SpacingToken::Xs);

    m_rtSourceCombo = rtEditRow->emplaceChild<guik::DropdownList>(&m_app);
    m_rtSourceCombo->style().width = 110.0f;
    m_rtSourceCombo->onSelectionChanged.connect([this](size_t idx, std::string_view) {
        if (m_syncing || idx >= m_sourceOptions.size()) return;
        const auto* sg = activeGroup();
        if (!sg || m_selectedRoutingIdx < 0 || m_selectedRoutingIdx >= static_cast<int>(sg->routings.size())) return;
        ModRouting updated = sg->routings[static_cast<size_t>(m_selectedRoutingIdx)];
        updated.source = m_sourceOptions[idx];
        updated.sourceId = {};
        for (const auto& lfo : m_ctrl.getProjectManager()->getAudioState()->getGlobalLfos()) {
            if (lfo.name == updated.source) {
                updated.sourceId = lfo.id;
                break;
            }
        }
        commitRoutingEdit(updated);
    });

    m_rtDestCombo = rtEditRow->emplaceChild<guik::DropdownList>(&m_app);
    m_rtDestCombo->style().width = 100.0f;
    m_rtDestCombo->setOptions(kDestinations);
    m_rtDestCombo->onSelectionChanged.connect([this](size_t idx, std::string_view) {
        if (m_syncing || idx >= kDestinations.size()) return;
        const auto* sg = activeGroup();
        if (!sg || m_selectedRoutingIdx < 0 || m_selectedRoutingIdx >= static_cast<int>(sg->routings.size())) return;
        ModRouting updated = sg->routings[static_cast<size_t>(m_selectedRoutingIdx)];
        updated.destination = kDestinations[idx];
        commitRoutingEdit(updated);
    });

    m_rtAmountSlider = rtEditRow->emplaceChild<guik::Slider>(&m_app);
    m_rtAmountSlider->style().flex_grow = 1.0f;
    m_rtAmountSlider->setLabel(ds::tr("Modulators", "Amount"));
    m_rtAmountSlider->setRange(-1.0, 1.0);
    m_rtAmountSlider->setDefaultValue(0.25);
    m_rtAmountSlider->setShowValue(true);
    m_rtAmountSlider->setDecimals(2);
    m_rtAmountSlider->onValueCommitted.connect([this](double v) {
        if (m_syncing) return;
        const auto* sg = activeGroup();
        if (!sg || m_selectedRoutingIdx < 0 || m_selectedRoutingIdx >= static_cast<int>(sg->routings.size())) return;
        ModRouting updated = sg->routings[static_cast<size_t>(m_selectedRoutingIdx)];
        updated.amount = v;
        commitRoutingEdit(updated);
    });

    m_rtTransCombo = rtEditRow->emplaceChild<guik::DropdownList>(&m_app);
    m_rtTransCombo->style().width = 96.0f;
    m_rtTransCombo->setOptions(kTranslations);
    m_rtTransCombo->onSelectionChanged.connect([this](size_t idx, std::string_view) {
        if (m_syncing || idx >= kTranslations.size()) return;
        const auto* sg = activeGroup();
        if (!sg || m_selectedRoutingIdx < 0 || m_selectedRoutingIdx >= static_cast<int>(sg->routings.size())) return;
        ModRouting updated = sg->routings[static_cast<size_t>(m_selectedRoutingIdx)];
        updated.translation = kTranslations[idx];
        commitRoutingEdit(updated);
    });

    // Mod Envelope ADSR column
    auto* envRight = modBody->emplaceChild<guik::Widget>(&m_app);
    envRight->style().direction = guik::FlexDirection::Column;
    envRight->style().width = 180.0f;
    envRight->setGap(guik::SpacingToken::Xs);

    auto* envLbl = envRight->emplaceChild<guik::Label>(ds::tr("Modulators", "ModEnv"), &m_app);
    envLbl->setRole(guik::TextRole::FieldLabel);

    m_modEnvEditor = envRight->emplaceChild<guik::ADSREnvelopeEditor>(&m_app);
    m_modEnvEditor->style().flex_grow = 1.0f;
    m_modEnvEditor->style().max_height = 156.0f;
    m_modEnvEditor->onEnvelopeCommitted.connect([this](float a, float d, float s, float r) {
        if (m_syncing) return;
        auto* sg = activeGroup();
        if (!sg) return;
        ADSR next = sg->modEnv;
        next.attack = visualToSec(a);
        next.decay = visualToSec(d);
        next.sustain = static_cast<double>(std::clamp(s, 0.0f, 1.0f));
        next.release = visualToSec(r);
        m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
            m_ctrl.getProjectManager(), sg->id, "modEnv", sg->modEnv.toJson(), next.toJson()));
    });

    auto* pm = m_ctrl.getProjectManager();
    m_connections.push_back(ds::connectScoped(pm->getAudioState()->onGlobalLfoChanged, [this]() { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->getAudioState()->onGlobalMacrosChanged, [this]() { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onProjectLoaded, [this]() { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onNodeModified, [this](const ds::Uuid&, const std::string&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(m_selection.onSelectionChanged, [this]() { scheduleRefresh(); }));

    refresh();
}

ModulatorsPanelView::~ModulatorsPanelView() {
    if (m_alive) m_alive->store(false, std::memory_order_release);
}

void ModulatorsPanelView::refreshLocalization() {
    if (m_lfoTitleLbl) m_lfoTitleLbl->setText(ds::tr("Modulators", "GlobalLfos"));
    if (m_addLfoBtn) m_addLfoBtn->setLabel(ds::tr("Modulators", "AddLfo"));
    if (m_remLfoBtn) m_remLfoBtn->setLabel(ds::tr("Modulators", "Remove"));
    if (m_lfoList) m_lfoList->setEmptyMessage(ds::tr("Modulators", "NoLfos"));
    if (m_freqSlider) m_freqSlider->setLabel(ds::tr("Modulators", "Rate"));
    if (m_amountSlider) m_amountSlider->setLabel(ds::tr("Modulators", "Depth"));
    if (m_modTitleLbl) m_modTitleLbl->setText(ds::tr("Modulators", "GroupRoutings"));
    if (m_addRtBtn) m_addRtBtn->setLabel(ds::tr("Modulators", "AddRoute"));
    if (m_remRtBtn) m_remRtBtn->setLabel(ds::tr("Modulators", "Remove"));
    if (m_routingList) m_routingList->setEmptyMessage(ds::tr("Modulators", "NoRoutings"));
    if (m_rtAmountSlider) m_rtAmountSlider->setLabel(ds::tr("Modulators", "Amount"));
}

void ModulatorsPanelView::scheduleRefresh() {
    if (m_refreshScheduled) return;
    m_refreshScheduled = true;
    auto alive = m_alive;
    m_app.post([this, alive]() {
        if (!alive->load(std::memory_order_acquire)) return;
        m_refreshScheduled = false;
        refresh();
    });
}

SampleGroup* ModulatorsPanelView::activeGroup() const {
    auto* pm = m_ctrl.getProjectManager();
    if (!pm) return nullptr;
    if (Node* n = pm->getNode(m_selection.selectedNodeId()); n && n->type == "SampleGroup") {
        return static_cast<SampleGroup*>(n);
    }
    for (const auto& [id, node] : pm->getAllNodes()) {
        if (node && node->type == "SampleGroup") return static_cast<SampleGroup*>(node.get());
    }
    return nullptr;
}

void ModulatorsPanelView::addLfo() {
    auto* pm = m_ctrl.getProjectManager();
    const auto count = pm->getAudioState()->getGlobalLfos().size();
    LFO lfo;
    lfo.name = "LFO " + std::to_string(count + 1);
    lfo.shape = "sine";
    lfo.frequency = 2.0;
    lfo.amount = 0.5;
    pm->getUndoStack()->push(std::make_unique<AddLfoCommand>(pm, lfo));
    m_selectedLfoIdx = static_cast<int>(count);
    refresh();
}

void ModulatorsPanelView::removeSelectedLfo() {
    auto* pm = m_ctrl.getProjectManager();
    const auto& lfos = pm->getAudioState()->getGlobalLfos();
    if (m_selectedLfoIdx < 0 || m_selectedLfoIdx >= static_cast<int>(lfos.size())) return;
    pm->getUndoStack()->push(std::make_unique<RemoveLfoCommand>(pm, lfos[static_cast<size_t>(m_selectedLfoIdx)]));
    m_selectedLfoIdx = std::max(0, m_selectedLfoIdx - 1);
    refresh();
}

void ModulatorsPanelView::addRouting() {
    auto* sg = activeGroup();
    if (!sg) return;
    nlohmann::json oldArr = nlohmann::json::array();
    for (const auto& r : sg->routings) oldArr.push_back(r.toJson());

    ModRouting nr;
    const auto& lfos = m_ctrl.getProjectManager()->getAudioState()->getGlobalLfos();
    if (!lfos.empty()) {
        const size_t idx = (m_selectedLfoIdx >= 0 && m_selectedLfoIdx < static_cast<int>(lfos.size()))
                               ? static_cast<size_t>(m_selectedLfoIdx)
                               : 0;
        nr.sourceId = lfos[idx].id;
        nr.source = lfos[idx].name;
    } else {
        nr.source = "LFO1";
    }
    nr.destination = "Pitch";
    nr.amount = 0.25;

    nlohmann::json newArr = oldArr;
    newArr.push_back(nr.toJson());
    m_selectedRoutingIdx = static_cast<int>(sg->routings.size());
    m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
        m_ctrl.getProjectManager(), sg->id, "routings", std::move(oldArr), std::move(newArr)));
}

void ModulatorsPanelView::removeSelectedRouting() {
    auto* sg = activeGroup();
    if (!sg || m_selectedRoutingIdx < 0 || m_selectedRoutingIdx >= static_cast<int>(sg->routings.size())) return;
    nlohmann::json oldArr = nlohmann::json::array();
    nlohmann::json newArr = nlohmann::json::array();
    for (size_t i = 0; i < sg->routings.size(); ++i) {
        oldArr.push_back(sg->routings[i].toJson());
        if (static_cast<int>(i) != m_selectedRoutingIdx) newArr.push_back(sg->routings[i].toJson());
    }
    m_selectedRoutingIdx = std::max(0, m_selectedRoutingIdx - 1);
    m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
        m_ctrl.getProjectManager(), sg->id, "routings", std::move(oldArr), std::move(newArr)));
}

void ModulatorsPanelView::commitRoutingEdit(const ModRouting& updated) {
    auto* sg = activeGroup();
    if (!sg || m_selectedRoutingIdx < 0 || m_selectedRoutingIdx >= static_cast<int>(sg->routings.size())) return;
    nlohmann::json oldArr = nlohmann::json::array();
    nlohmann::json newArr = nlohmann::json::array();
    for (size_t i = 0; i < sg->routings.size(); ++i) {
        oldArr.push_back(sg->routings[i].toJson());
        newArr.push_back(static_cast<int>(i) == m_selectedRoutingIdx ? updated.toJson() : sg->routings[i].toJson());
    }
    m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
        m_ctrl.getProjectManager(), sg->id, "routings", std::move(oldArr), std::move(newArr)));
}

void ModulatorsPanelView::syncRoutingEditor() {
    m_syncing = true;
    const auto* as = m_ctrl.getProjectManager()->getAudioState();
    m_sourceOptions.clear();
    std::vector<std::string> sourceLabels;
    for (const auto& l : as->getGlobalLfos()) {
        m_sourceOptions.push_back(l.name);
        sourceLabels.push_back(l.name);
    }
    for (const char* builtin : {"LFO1", "LFO2", "Env1", "Env2", "Velocity", "ModWheel", "PitchBend", "Aftertouch"}) {
        if (std::find(m_sourceOptions.begin(), m_sourceOptions.end(), builtin) == m_sourceOptions.end()) {
            m_sourceOptions.emplace_back(builtin);
            sourceLabels.emplace_back(builtin);
        }
    }
    for (const auto& mac : as->getGlobalMacros()) {
        m_sourceOptions.push_back("MACRO_" + mac.id.toString(false));
        sourceLabels.push_back("Macro: " + mac.name);
    }
    if (m_rtSourceCombo) m_rtSourceCombo->setOptions(sourceLabels);

    const auto* sg = activeGroup();
    if (sg && !sg->routings.empty()) {
        if (m_selectedRoutingIdx < 0 || m_selectedRoutingIdx >= static_cast<int>(sg->routings.size())) {
            m_selectedRoutingIdx = 0;
        }
        const auto& r = sg->routings[static_cast<size_t>(m_selectedRoutingIdx)];
        if (m_routingList) m_routingList->setSelectedIndex(static_cast<size_t>(m_selectedRoutingIdx), false);
        if (m_rtSourceCombo) m_rtSourceCombo->setSelectedIndex(indexOfStr(m_sourceOptions, r.source), false);
        if (m_rtDestCombo) m_rtDestCombo->setSelectedIndex(indexOfStr(kDestinations, r.destination), false);
        if (m_rtAmountSlider) m_rtAmountSlider->setValue(r.amount, false);
        if (m_rtTransCombo) m_rtTransCombo->setSelectedIndex(indexOfStr(kTranslations, r.translation), false);
    } else {
        m_selectedRoutingIdx = -1;
    }
    m_syncing = false;
}

void ModulatorsPanelView::refresh() {
    m_syncing = true;
    const auto& lfos = m_ctrl.getProjectManager()->getAudioState()->getGlobalLfos();
    std::vector<std::string> lfoNames;
    for (const auto& l : lfos) {
        lfoNames.push_back(l.name + " (" + ds::formatDouble(l.frequency, 2) + " Hz)");
    }
    if (m_lfoList) m_lfoList->setItems(lfoNames);

    if (!lfos.empty()) {
        if (m_selectedLfoIdx < 0 || m_selectedLfoIdx >= static_cast<int>(lfos.size())) m_selectedLfoIdx = 0;
        if (m_lfoList) m_lfoList->setSelectedIndex(static_cast<size_t>(m_selectedLfoIdx), false);
        const auto& sel = lfos[static_cast<size_t>(m_selectedLfoIdx)];
        if (m_lfoPreview) m_lfoPreview->setShape(toVisualShape(sel.shape));
        if (m_shapeCombo) m_shapeCombo->setSelectedIndex(indexOfStr(kLfoShapes, sel.shape), false);
        if (m_freqSlider) m_freqSlider->setValue(sel.frequency, false);
        if (m_amountSlider) m_amountSlider->setValue(sel.amount, false);
    } else {
        m_selectedLfoIdx = -1;
    }

    std::vector<std::string> rtLabels;
    if (const auto* sg = activeGroup()) {
        for (const auto& r : sg->routings) {
            rtLabels.push_back(r.source + " -> " + r.destination + " (" + ds::formatDouble(r.amount, 2) + ")");
        }
        if (m_modEnvEditor) {
            m_modEnvEditor->setParams(secToVisual(sg->modEnv.attack),
                                      secToVisual(sg->modEnv.decay),
                                      static_cast<float>(sg->modEnv.sustain),
                                      secToVisual(sg->modEnv.release));
        }
    }
    if (m_routingList) m_routingList->setItems(rtLabels);
    m_syncing = false;
    syncRoutingEditor();
}

// ============================================================================
// MacrosPanelView
// ============================================================================
MacrosPanelView::MacrosPanelView(guik::ApplicationContext& app,
                                 guik::Widget* parent,
                                 ApplicationController& ctrl,
                                 SelectionState& selection)
    : m_app(app), m_ctrl(ctrl), m_selection(selection) {
    m_root = parent->emplaceChild<guik::Container>(&m_app);
    m_root->style().direction = guik::FlexDirection::Column;
    m_root->style().flex_grow = 1.0f;
    m_root->setPadding(guik::SpacingToken::Sm);
    m_root->setGap(guik::SpacingToken::Sm);

    auto* header = m_root->emplaceChild<guik::Widget>(&m_app);
    header->style().direction = guik::FlexDirection::Row;
    header->style().align_items = guik::AlignItems::Center;
    header->setGap(guik::SpacingToken::Sm);

    m_titleLbl = header->emplaceChild<guik::Label>(ds::tr("Macros", "Heading"), &m_app);
    m_titleLbl->setRole(guik::TextRole::SectionTitle);
    m_titleLbl->style().flex_grow = 1.0f;

    m_addBtn = header->emplaceChild<guik::Button>(ds::tr("Macros", "AddMacro"), guik::ButtonVariant::Secondary, &m_app);
    m_addBtn->style().flex_shrink = 0.0f;
    m_addBtn->setLeadingIcon("plus");
    m_addBtn->onClick.connect([this]() {
        auto* pm = m_ctrl.getProjectManager();
        GlobalMacro m;
        m.name = "Macro " + std::to_string(pm->getAudioState()->getGlobalMacros().size() + 1);
        m.value = 0.5;
        pm->getUndoStack()->push(std::make_unique<AddMacroCommand>(pm, m));
    });

    m_knobsScroll = m_root->emplaceChild<guik::ScrollView>(&m_app);
    m_knobsScroll->style().flex_grow = 1.0f;
    m_knobsScroll->style().min_height = 0.0f;

    m_knobsRow = m_knobsScroll->emplaceChild<guik::Widget>(&m_app);
    m_knobsRow->style().direction = guik::FlexDirection::Row;
    m_knobsRow->style().flex_wrap = guik::FlexWrap::Wrap;
    m_knobsRow->style().align_items = guik::AlignItems::FlexStart;
    m_knobsRow->setGap(guik::SpacingToken::Md);

    auto* pm = m_ctrl.getProjectManager();
    m_connections.push_back(ds::connectScoped(pm->getAudioState()->onGlobalMacrosChanged, [this]() {
        if (!m_suppressRebuild) scheduleRefresh();
    }));
    m_connections.push_back(ds::connectScoped(pm->onProjectLoaded, [this]() { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onNodeModified, [this](const ds::Uuid&, const std::string& prop) {
        if (prop == "routings") scheduleRefresh();
    }));

    refresh();
}

MacrosPanelView::~MacrosPanelView() {
    if (m_alive) m_alive->store(false, std::memory_order_release);
}

void MacrosPanelView::refreshLocalization() {
    if (m_titleLbl) m_titleLbl->setText(ds::tr("Macros", "Heading"));
    if (m_addBtn) m_addBtn->setLabel(ds::tr("Macros", "AddMacro"));
    scheduleRefresh();
}

void MacrosPanelView::scheduleRefresh() {
    if (m_refreshScheduled) return;
    m_refreshScheduled = true;
    auto alive = m_alive;
    m_app.post([this, alive]() {
        if (!alive->load(std::memory_order_acquire)) return;
        m_refreshScheduled = false;
        refresh();
    });
}

void MacrosPanelView::refresh() {
    if (!m_knobsRow) return;
    m_syncing = true;
    m_knobsRow->clearChildren();
    m_knobById.clear();

    auto* pm = m_ctrl.getProjectManager();
    const auto& macros = pm->getAudioState()->getGlobalMacros();
    if (macros.empty()) {
        auto* empty = m_knobsRow->emplaceChild<guik::Label>(ds::tr("Macros", "Empty"), &m_app);
        empty->setRole(guik::TextRole::Caption);
    } else {
        for (const auto& m : macros) {
            auto* card = m_knobsRow->emplaceChild<guik::Card>("", &m_app);
            card->style().direction = guik::FlexDirection::Column;
            card->style().align_items = guik::AlignItems::Center;
            card->style().width = 168.0f;
            card->setPadding(guik::SpacingToken::Sm);
            card->setGap(guik::SpacingToken::Xs);

            const ds::Uuid id = m.id;
            const std::string macroSrcTag = "MACRO_" + id.toString(false);
            int boundCount = 0;
            for (const auto& [nid, n] : pm->getAllNodes()) {
                if (n && n->type == "SampleGroup") {
                    for (const auto& r : static_cast<const SampleGroup*>(n.get())->routings) {
                        if (r.source == macroSrcTag) ++boundCount;
                    }
                }
            }

            auto* nameBox = card->emplaceChild<guik::Textbox>("", &m_app);
            nameBox->style().width = 148.0f;
            nameBox->setText(m.name, false);
            nameBox->onValueCommitted.connect([this, id](std::string_view nextName) {
                if (m_syncing) return;
                auto* pmLocal = m_ctrl.getProjectManager();
                const auto& curList = pmLocal->getAudioState()->getGlobalMacros();
                for (const auto& cur : curList) {
                    if (cur.id == id && cur.name != nextName) {
                        GlobalMacro next = cur;
                        next.name = std::string(nextName);
                        pmLocal->getUndoStack()->push(std::make_unique<ModifyMacroCommand>(pmLocal, id, cur, next));
                        break;
                    }
                }
            });

            auto* knob = card->emplaceChild<guik::Knob>(
                std::to_string(boundCount) + " links", guik::KnobStyle::ArcWithValue, &m_app);
            knob->style().width = 76.0f;
            knob->style().height = 82.0f;
            knob->setShowValue(true);
            knob->setDecimals(2);
            knob->setRange(0.0, 1.0);
            knob->setValue(m.value, false);
            m_knobById[id] = knob;

            auto dragStartVal = std::make_shared<double>(m.value);
            knob->onDragStart.connect([this, id, dragStartVal](double) {
                const auto& curList = m_ctrl.getProjectManager()->getAudioState()->getGlobalMacros();
                for (const auto& cur : curList) {
                    if (cur.id == id) {
                        *dragStartVal = cur.value;
                        break;
                    }
                }
            });
            knob->onValueChanged.connect([this, id](double val, double) {
                if (m_syncing) return;
                // Live-update value without triggering a widget tree rebuild mid-drag!
                m_suppressRebuild = true;
                auto* as = m_ctrl.getProjectManager()->getAudioState();
                for (const auto& cur : as->getGlobalMacros()) {
                    if (cur.id == id) {
                        GlobalMacro next = cur;
                        next.value = val;
                        as->updateGlobalMacro(id, next);
                        break;
                    }
                }
                m_suppressRebuild = false;
            });
            knob->onValueCommitted.connect([this, id, dragStartVal](double val) {
                if (m_syncing) return;
                auto* pmLocal = m_ctrl.getProjectManager();
                for (const auto& cur : pmLocal->getAudioState()->getGlobalMacros()) {
                    if (cur.id == id) {
                        GlobalMacro before = cur;
                        before.value = *dragStartVal;
                        GlobalMacro after = cur;
                        after.value = val;
                        m_suppressRebuild = true;
                        pmLocal->getUndoStack()->push(std::make_unique<ModifyMacroCommand>(pmLocal, id, before, after));
                        m_suppressRebuild = false;
                        *dragStartVal = val;
                        break;
                    }
                }
            });

            auto* btnRow = card->emplaceChild<guik::Widget>(&m_app);
            btnRow->style().direction = guik::FlexDirection::Row;
            btnRow->style().width = 148.0f;
            btnRow->setGap(guik::SpacingToken::Xs);

            auto* bindBtn = btnRow->emplaceChild<guik::Button>("Bind", guik::ButtonVariant::Secondary, &m_app);
            bindBtn->setLeadingIcon("plus");
            bindBtn->setTooltipText("Bind macro to active group cutoff");
            bindBtn->style().flex_grow = 1.0f;
            bindBtn->onClick.connect([this, macroSrcTag]() {
                auto* pmLocal = m_ctrl.getProjectManager();
                SampleGroup* sg = nullptr;
                if (Node* n = pmLocal->getNode(m_selection.selectedNodeId()); n && n->type == "SampleGroup") {
                    sg = static_cast<SampleGroup*>(n);
                } else {
                    for (const auto& [nid, nptr] : pmLocal->getAllNodes()) {
                        if (nptr && nptr->type == "SampleGroup") { sg = static_cast<SampleGroup*>(nptr.get()); break; }
                    }
                }
                if (!sg) return;
                nlohmann::json oldArr = nlohmann::json::array();
                for (const auto& r : sg->routings) oldArr.push_back(r.toJson());
                ModRouting r;
                r.source = macroSrcTag;
                r.destination = "Cutoff";
                r.amount = 0.5;
                nlohmann::json newArr = oldArr;
                newArr.push_back(r.toJson());
                pmLocal->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                    pmLocal, sg->id, "routings", std::move(oldArr), std::move(newArr)));
            });

            auto* delBtn = btnRow->emplaceChild<guik::Button>("", guik::ButtonVariant::Ghost, &m_app);
            delBtn->setIconOnly("trash", "Remove Macro");
            delBtn->onClick.connect([this, id]() {
                auto* pmLocal = m_ctrl.getProjectManager();
                for (const auto& cur : pmLocal->getAudioState()->getGlobalMacros()) {
                    if (cur.id == id) {
                        pmLocal->getUndoStack()->push(std::make_unique<RemoveMacroCommand>(pmLocal, cur));
                        break;
                    }
                }
            });
        }
    }
    m_syncing = false;
}

// ============================================================================
// SequencerPanelView (Section 4.3 Redesign + BUG-17)
// ============================================================================
SequencerPanelView::SequencerPanelView(guik::ApplicationContext& app,
                                       guik::Widget* parent,
                                       ApplicationController& ctrl,
                                       SelectionState& selection)
    : m_app(app), m_ctrl(ctrl), m_selection(selection), m_gridCells(4 * 16) {
    m_root = parent->emplaceChild<guik::Container>(&m_app);
    m_root->style().direction = guik::FlexDirection::Column;
    m_root->style().flex_grow = 1.0f;
    m_root->style().min_height = 0.0f;
    m_root->setPadding(guik::SpacingToken::Sm);
    m_root->setGap(guik::SpacingToken::Xs);

    auto* bar = m_root->emplaceChild<guik::Widget>(&m_app);
    bar->style().direction = guik::FlexDirection::Row;
    bar->style().flex_wrap = guik::FlexWrap::Wrap;
    bar->style().align_items = guik::AlignItems::Center;
    bar->setGap(guik::SpacingToken::Sm);

    m_playBtn = bar->emplaceChild<guik::Button>(ds::tr("Sequencer", "Play"), guik::ButtonVariant::Primary, &m_app);
    m_playBtn->onClick.connect([this]() {
        auto* seq = m_ctrl.getPlaybackSequencer();
        if (!seq) return;
        if (seq->isPlaying()) {
            seq->stop();
            m_playBtn->setLabel(ds::tr("Sequencer", "Play"));
        } else {
            syncSequenceToEngine(false);
            seq->play();
            m_playBtn->setLabel(ds::tr("Sequencer", "Stop"));
        }
    });

    m_bpmStepper = bar->emplaceChild<guik::InputStepper>(&m_app);
    m_bpmStepper->setLabel("BPM");
    m_bpmStepper->setSuffix(" bpm");
    m_bpmStepper->setRange(40.0, 240.0, 1.0);
    m_bpmStepper->setValue(120.0, false);
    m_bpmStepper->style().width = 136.0f;
    m_bpmStepper->onValueCommitted.connect([this](double bpm) {
        if (m_syncing) return;
        m_ctrl.getProjectManager()->getAudioState()->setEditorBpm(bpm);
        syncSequenceToEngine(false);
    });

    m_stepsStepper = bar->emplaceChild<guik::InputStepper>(&m_app);
    m_stepsStepper->setLabel("Steps");
    m_stepsStepper->setRange(4.0, 64.0, 1.0);
    m_stepsStepper->setValue(16.0, false);
    m_stepsStepper->style().width = 122.0f;
    m_stepsStepper->onValueCommitted.connect([this](double v) {
        if (m_syncing) return;
        const size_t nextSteps = static_cast<size_t>(std::clamp(static_cast<int>(std::llround(v)), 4, 64));
        if (nextSteps != m_stepsCount) {
            std::vector<SeqCell> resized(m_lanes * nextSteps);
            const size_t copyCols = std::min(m_stepsCount, nextSteps);
            for (size_t l = 0; l < m_lanes; ++l) {
                for (size_t s = 0; s < copyCols; ++s) {
                    resized[l * nextSteps + s] = m_gridCells[l * m_stepsCount + s];
                }
            }
            m_stepsCount = nextSteps;
            m_gridCells = std::move(resized);
            if (m_stepGrid) {
                m_stepGrid->setDimensions(m_lanes, m_stepsCount);
                m_stepGrid->style().min_width = std::max(520.0f, static_cast<float>(m_stepsCount) * 32.0f);
                for (size_t l = 0; l < m_lanes; ++l) {
                    for (size_t s = 0; s < m_stepsCount; ++s) {
                        const auto& c = m_gridCells[l * m_stepsCount + s];
                        m_stepGrid->setStepData(l, s, c.velocity, c.gate, c.probability);
                    }
                }
            }
            syncSequenceToEngine(true);
        }
    });

    m_rateCombo = bar->emplaceChild<guik::DropdownList>(&m_app);
    m_rateCombo->setOptions(kSeqRates);
    m_rateCombo->setSelectedIndex(2, false);
    m_rateCombo->style().width = 114.0f;
    m_rateCombo->setTooltipText("Step division / rate multiplier");
    m_rateCombo->onSelectionChanged.connect([this](size_t, std::string_view) {
        if (!m_syncing) syncSequenceToEngine(true);
    });

    m_swingStepper = bar->emplaceChild<guik::InputStepper>(&m_app);
    m_swingStepper->setLabel("Swing");
    m_swingStepper->setSuffix("%");
    m_swingStepper->setRange(0.0, 75.0, 1.0);
    m_swingStepper->setValue(0.0, false);
    m_swingStepper->style().width = 124.0f;
    m_swingStepper->onValueCommitted.connect([this](double) {
        if (!m_syncing) syncSequenceToEngine(true);
    });

    m_dirCombo = bar->emplaceChild<guik::DropdownList>(&m_app);
    m_dirCombo->setOptions(kSeqDirections);
    m_dirCombo->setSelectedIndex(0, false);
    m_dirCombo->style().width = 112.0f;
    m_dirCombo->setTooltipText("Playback direction");
    m_dirCombo->onSelectionChanged.connect([this](size_t, std::string_view) {
        if (!m_syncing) syncSequenceToEngine(true);
    });

    m_clearBtn = bar->emplaceChild<guik::Button>(ds::tr("Sequencer", "Clear"), guik::ButtonVariant::Ghost, &m_app);
    m_clearBtn->onClick.connect([this]() {
        for (auto& c : m_gridCells) c.velocity = 0.0f;
        for (size_t l = 0; l < m_lanes; ++l) {
            for (size_t s = 0; s < m_stepsCount; ++s) {
                if (m_stepGrid) m_stepGrid->setStepData(l, s, 0.0f, 0.8f, 1.0f);
            }
        }
        syncSequenceToEngine(true);
    });

    // Sequencer body: Left per-lane Note + Mute + Solo controls | Right horizontally scrollable StepSequencer grid
    auto* seqBody = m_root->emplaceChild<guik::Widget>(&m_app);
    seqBody->style().direction = guik::FlexDirection::Row;
    seqBody->style().flex_grow = 1.0f;
    seqBody->style().min_height = 0.0f;
    seqBody->setGap(guik::SpacingToken::Xs);

    m_laneControlsCol = seqBody->emplaceChild<guik::Widget>(&m_app);
    m_laneControlsCol->style().direction = guik::FlexDirection::Column;
    m_laneControlsCol->style().width = 178.0f;
    m_laneControlsCol->style().flex_shrink = 0.0f;
    m_laneControlsCol->style().padding = {20.0f, 0.0f, 0.0f, 0.0f}; // Align with 20px top step ruler
    m_laneControlsCol->setGap(guik::SpacingToken::Xxs);

    auto* gridScroll = seqBody->emplaceChild<guik::ScrollView>(&m_app);
    gridScroll->style().flex_grow = 1.0f;
    gridScroll->style().min_width = 0.0f;
    gridScroll->style().min_height = 0.0f;
    gridScroll->setScrollXEnabled(true);
    gridScroll->setScrollYEnabled(false);

    m_stepGrid = gridScroll->emplaceChild<guik::StepSequencer>(m_lanes, m_stepsCount, &m_app);
    m_stepGrid->style().flex_grow = 1.0f;
    m_stepGrid->style().min_width = 520.0f;
    m_stepGrid->onStepDataChanged.connect([this](size_t lane, size_t step, float vel, float gate, float prob) {
        if (lane < m_lanes && step < m_stepsCount) {
            m_gridCells[lane * m_stepsCount + step] = {vel, gate, prob};
            syncSequenceToEngine(true);
        }
    });

    if (auto* seq = m_ctrl.getPlaybackSequencer()) {
        m_connections.push_back(ds::connectScoped(seq->onStepChanged, [this](int step) {
            if (m_stepGrid) m_stepGrid->setActiveStep(step);
        }));
    }

    auto* pm = m_ctrl.getProjectManager();
    m_connections.push_back(ds::connectScoped(pm->onProjectLoaded, [this]() { refresh(); }));
    m_connections.push_back(ds::connectScoped(pm->getAudioState()->onAudioStateModified, [this]() {
        if (!m_syncing) refresh();
    }));
    rebuildLaneControls();
    refresh();
}

void SequencerPanelView::rebuildLaneControls() {
    if (!m_laneControlsCol) return;
    m_laneControlsCol->clearChildren();
    for (size_t l = 0; l < m_lanes; ++l) {
        auto* row = m_laneControlsCol->emplaceChild<guik::Widget>(&m_app);
        row->style().direction = guik::FlexDirection::Row;
        row->style().flex_grow = 1.0f;
        row->style().align_items = guik::AlignItems::Center;
        row->setGap(guik::SpacingToken::Xxs);

        auto* noteStep = row->emplaceChild<guik::InputStepper>(&m_app);
        noteStep->setLabel("N");
        noteStep->setRange(0.0, 127.0, 1.0);
        noteStep->setValue(static_cast<double>(m_laneNotes[l]), false);
        noteStep->style().flex_grow = 1.0f;
        noteStep->style().min_width = 88.0f;
        noteStep->setTooltipText("Lane MIDI Pitch (0..127)");
        noteStep->onValueCommitted.connect([this, l](double v) {
            if (m_syncing || l >= m_laneNotes.size()) return;
            m_laneNotes[l] = std::clamp(static_cast<int>(std::llround(v)), 0, 127);
            if (m_stepGrid) m_stepGrid->setLaneNote(l, static_cast<uint8_t>(m_laneNotes[l]));
            syncSequenceToEngine(true);
        });

        const bool muted = (l < m_laneMuted.size()) && m_laneMuted[l];
        auto* muteBtn = row->emplaceChild<guik::Button>(
            "M", muted ? guik::ButtonVariant::Danger : guik::ButtonVariant::Ghost, &m_app);
        muteBtn->style().width = 26.0f;
        muteBtn->setTooltipText("Mute lane");
        muteBtn->onClick.connect([this, l]() {
            if (l < m_laneMuted.size()) {
                m_laneMuted[l] = !m_laneMuted[l];
                rebuildLaneControls();
                syncSequenceToEngine(true);
            }
        });

        const bool soloed = (l < m_laneSoloed.size()) && m_laneSoloed[l];
        auto* soloBtn = row->emplaceChild<guik::Button>(
            "S", soloed ? guik::ButtonVariant::Primary : guik::ButtonVariant::Ghost, &m_app);
        soloBtn->style().width = 26.0f;
        soloBtn->setTooltipText("Solo lane");
        soloBtn->onClick.connect([this, l]() {
            if (l < m_laneSoloed.size()) {
                m_laneSoloed[l] = !m_laneSoloed[l];
                rebuildLaneControls();
                syncSequenceToEngine(true);
            }
        });
    }
}

void SequencerPanelView::refreshLocalization() {
    auto* seq = m_ctrl.getPlaybackSequencer();
    if (m_playBtn) {
        m_playBtn->setLabel((seq && seq->isPlaying())
                                ? ds::tr("Sequencer", "Stop")
                                : ds::tr("Sequencer", "Play"));
    }
    if (m_clearBtn) m_clearBtn->setLabel(ds::tr("Sequencer", "Clear"));
}

void SequencerPanelView::syncSequenceToEngine(bool persistToModel) {
    auto* pm = m_ctrl.getProjectManager();
    auto* seq = m_ctrl.getPlaybackSequencer();

    ds::Uuid groupId = m_selection.selectedNodeId();
    if (Node* n = pm->getNode(groupId); !n || n->type != "SampleGroup") {
        groupId = {};
        for (const auto& [id, node] : pm->getAllNodes()) {
            if (node && node->type == "SampleGroup") {
                groupId = id;
                break;
            }
        }
    }

    bool anySolo = false;
    for (bool s : m_laneSoloed) if (s) { anySolo = true; break; }

    std::vector<SequenceStep> activeEngineSteps;
    std::vector<SequenceStep> allPersistedSteps;
    const double swingVal = m_swingStepper ? (m_swingStepper->value() / 100.0) : 0.0;
    for (size_t s = 0; s < m_stepsCount; ++s) {
        for (size_t l = 0; l < m_lanes; ++l) {
            const auto& cell = m_gridCells[l * m_stepsCount + s];
            if (cell.velocity > 0.01f) {
                SequenceStep st;
                const double posOffset = ((s % 2) == 1) ? (swingVal * 0.5) : 0.0;
                st.position = static_cast<double>(s) + posOffset;
                st.note = (l < m_laneNotes.size()) ? m_laneNotes[l] : kDefaultLaneNotes[l % 4];
                st.velocity = static_cast<double>(cell.velocity);
                st.gate = static_cast<double>(cell.gate);
                st.length = std::max(0.1, static_cast<double>(cell.gate));
                st.probability = static_cast<double>(cell.probability);
                st.lane = static_cast<int>(l);
                allPersistedSteps.push_back(st);

                const bool laneAudible = (!m_laneMuted[l]) && (!anySolo || m_laneSoloed[l]);
                if (laneAudible) activeEngineSteps.push_back(st);
            }
        }
    }

    const size_t rateIdx = m_rateCombo ? m_rateCombo->selectedIndex() : 2;
    const double rate = (rateIdx < kSeqRateVals.size()) ? kSeqRateVals[rateIdx] : 2.0;
    const double bpm = m_bpmStepper ? m_bpmStepper->value() : 120.0;
    const size_t dirIdx = m_dirCombo ? m_dirCombo->selectedIndex() : 0;
    const std::string dirStr = (dirIdx < kSeqDirections.size()) ? kSeqDirections[dirIdx] : "Forward";

    if (seq) {
        seq->setTargetGroup(groupId);
        seq->setSequenceAndRate(activeEngineSteps, bpm, rate);
    }

    if (persistToModel) {
        m_syncing = true;
        auto oldSeqs = pm->getAudioState()->getNoteSequences();
        auto newSeqs = oldSeqs;
        if (newSeqs.empty()) {
            NoteSequence ns;
            ns.name = "Pattern 1";
            ns.length = static_cast<int>(m_stepsCount);
            ns.stepsCount = static_cast<int>(m_stepsCount);
            ns.rate = rate;
            ns.swing = swingVal;
            ns.direction = dirStr;
            ns.laneNotes = m_laneNotes;
            ns.laneMuted = m_laneMuted;
            ns.laneSoloed = m_laneSoloed;
            ns.steps = std::move(allPersistedSteps);
            newSeqs.push_back(std::move(ns));
        } else {
            newSeqs[0].length = static_cast<int>(m_stepsCount);
            newSeqs[0].stepsCount = static_cast<int>(m_stepsCount);
            newSeqs[0].rate = rate;
            newSeqs[0].swing = swingVal;
            newSeqs[0].direction = dirStr;
            newSeqs[0].laneNotes = m_laneNotes;
            newSeqs[0].laneMuted = m_laneMuted;
            newSeqs[0].laneSoloed = m_laneSoloed;
            newSeqs[0].steps = std::move(allPersistedSteps);
        }
        pm->getUndoStack()->push(std::make_unique<SetNoteSequencesCommand>(
            pm, std::move(oldSeqs), std::move(newSeqs)));
        m_syncing = false;
    }
}

void SequencerPanelView::refresh() {
    m_syncing = true;
    auto* as = m_ctrl.getProjectManager()->getAudioState();
    const double bpm = as->getEditorBpm();
    if (m_bpmStepper) m_bpmStepper->setValue(bpm, false);

    const auto& seqs = as->getNoteSequences();
    if (!seqs.empty()) {
        const auto& ns = seqs.front();
        m_stepsCount = static_cast<size_t>(std::clamp(ns.stepsCount > 0 ? ns.stepsCount : 16, 4, 64));
        if (m_stepsStepper) m_stepsStepper->setValue(static_cast<double>(m_stepsCount), false);
        if (m_swingStepper) m_swingStepper->setValue(std::clamp(ns.swing * 100.0, 0.0, 75.0), false);
        if (m_dirCombo) m_dirCombo->setSelectedIndex(indexOfStr(kSeqDirections, ns.direction), false);
        if (ns.laneNotes.size() >= m_lanes) m_laneNotes = ns.laneNotes;
        if (ns.laneMuted.size() >= m_lanes) m_laneMuted = ns.laneMuted;
        if (ns.laneSoloed.size() >= m_lanes) m_laneSoloed = ns.laneSoloed;

        m_gridCells.assign(m_lanes * m_stepsCount, SeqCell{});
        size_t rateIdx = 2;
        double bestDiff = 999.0;
        for (size_t i = 0; i < kSeqRateVals.size(); ++i) {
            const double d = std::abs(kSeqRateVals[i] - ns.rate);
            if (d < bestDiff) {
                bestDiff = d;
                rateIdx = i;
            }
        }
        if (m_rateCombo) m_rateCombo->setSelectedIndex(rateIdx, false);
        for (const auto& st : ns.steps) {
            const int step = std::clamp(static_cast<int>(std::floor(st.position + 0.25)), 0, static_cast<int>(m_stepsCount) - 1);
            const int lane = (st.lane >= 0 && static_cast<size_t>(st.lane) < m_lanes)
                                 ? st.lane
                                 : noteToLane(st.note, m_laneNotes);
            m_gridCells[static_cast<size_t>(lane) * m_stepsCount + static_cast<size_t>(step)] = {
                static_cast<float>(std::clamp(st.velocity, 0.0, 1.0)),
                static_cast<float>(std::clamp(st.gate, 0.1, 1.0)),
                static_cast<float>(std::clamp(st.probability, 0.0, 1.0))
            };
        }
    } else {
        m_stepsCount = 16;
        m_gridCells.assign(m_lanes * m_stepsCount, SeqCell{});
        if (m_stepsStepper) m_stepsStepper->setValue(16.0, false);
        if (m_swingStepper) m_swingStepper->setValue(0.0, false);
    }

    if (m_stepGrid) {
        m_stepGrid->setDimensions(m_lanes, m_stepsCount);
        m_stepGrid->style().min_width = std::max(520.0f, static_cast<float>(m_stepsCount) * 32.0f);
        for (size_t l = 0; l < m_lanes; ++l) {
            if (l < m_laneNotes.size()) m_stepGrid->setLaneNote(l, static_cast<uint8_t>(m_laneNotes[l]));
            for (size_t s = 0; s < m_stepsCount; ++s) {
                const auto& cell = m_gridCells[l * m_stepsCount + s];
                m_stepGrid->setStepData(l, s, cell.velocity, cell.gate, cell.probability);
            }
        }
    }
    rebuildLaneControls();

    m_syncing = false;
    syncSequenceToEngine(false);
}

} // namespace ds::ui
