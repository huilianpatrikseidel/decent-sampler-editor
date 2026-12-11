#include "ui/views/GroupSettingsPanelView.h"

#include <algorithm>

#include "commands/ModifyPropertyCommand.h"
#include "common/I18n.h"

namespace ds::ui {

namespace {

const std::vector<std::string> kTriggerModes = {"attack", "release", "first", "legato"};
const std::vector<std::string> kSeqModes = {"normal", "round_robin", "random", "true_random"};

constexpr float kMaxEnvVisualSec = 5.0f;

float secToVisual(double sec) noexcept {
    return std::clamp(static_cast<float>(sec) / kMaxEnvVisualSec * 0.45f, 0.002f, 0.45f);
}

double visualToSec(float v) noexcept {
    return static_cast<double>(std::clamp(v, 0.001f, 0.45f)) / 0.45 * static_cast<double>(kMaxEnvVisualSec);
}

size_t findIdx(const std::vector<std::string>& list, const std::string& v) {
    for (size_t i = 0; i < list.size(); ++i) {
        if (list[i] == v) return i;
    }
    return 0;
}

} // namespace

GroupSettingsPanelView::GroupSettingsPanelView(guik::ApplicationContext& app,
                                               guik::Widget* parent,
                                               ApplicationController& ctrl,
                                               SelectionState& selection)
    : m_app(app), m_ctrl(ctrl), m_selection(selection) {
    m_root = parent->emplaceChild<guik::Container>(&m_app);
    m_root->style().direction = guik::FlexDirection::Column;
    m_root->style().flex_grow = 1.0f;
    m_root->setPadding(guik::SpacingToken::Sm);
    m_root->setGap(guik::SpacingToken::Sm);

    m_titleLabel = m_root->emplaceChild<guik::Label>(ds::tr("GroupSettings", "Title"), &m_app);
    m_titleLabel->setRole(guik::TextRole::SectionTitle);

    auto* cols = m_root->emplaceChild<guik::Widget>(&m_app);
    cols->style().direction = guik::FlexDirection::Row;
    cols->style().flex_grow = 1.0f;
    cols->setGap(guik::SpacingToken::Md);

    // Col 1: ADSR envelope
    auto* envCol = cols->emplaceChild<guik::Widget>(&m_app);
    envCol->style().direction = guik::FlexDirection::Column;
    envCol->style().flex_grow = 1.3f;
    envCol->setGap(guik::SpacingToken::Xs);

    m_envLabel = envCol->emplaceChild<guik::Label>(ds::tr("GroupSettings", "AmpEnv"), &m_app);
    m_envLabel->setRole(guik::TextRole::FieldLabel);

    m_adsr = envCol->emplaceChild<guik::ADSREnvelopeEditor>(&m_app);
    m_adsr->style().flex_grow = 1.0f;
    m_adsr->onEnvelopeCommitted.connect([this](float a, float d, float s, float r) {
        if (m_syncing) return;
        auto* sg = activeGroup();
        if (!sg) return;
        ADSR next = sg->ampEnv;
        next.attack = visualToSec(a);
        next.decay = visualToSec(d);
        next.sustain = static_cast<double>(std::clamp(s, 0.0f, 1.0f));
        next.release = visualToSec(r);
        m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
            m_ctrl.getProjectManager(), sg->id, "ampEnv", sg->ampEnv.toJson(), next.toJson()));
    });

    // Col 2: Mix & Playback sliders
    auto* mixCol = cols->emplaceChild<guik::Widget>(&m_app);
    mixCol->style().direction = guik::FlexDirection::Column;
    mixCol->style().flex_grow = 1.0f;
    mixCol->setGap(guik::SpacingToken::Sm);

    auto makeSlider = [&](guik::Widget* host, const std::string& label, const std::string& suffix,
                          double lo, double hi, double defV, const std::string& prop) -> guik::Slider* {
        auto* ff = host->emplaceChild<guik::FormField>(label, guik::FormFieldLayout::Column, &m_app);
        auto* sl = ff->setControl<guik::Slider>(&m_app);
        sl->setRange(lo, hi);
        sl->setDefaultValue(defV);
        sl->setValueSuffix(suffix);
        sl->setShowValue(true);
        sl->setDecimals(prop == "ampVelTrack" ? 2 : 1);
        sl->onValueCommitted.connect([this, prop](double v) {
            if (m_syncing) return;
            auto* sg = activeGroup();
            if (!sg) return;
            double oldV = 0.0;
            if (prop == "volume") oldV = sg->volume;
            else if (prop == "pan") oldV = sg->pan;
            else if (prop == "tuning") oldV = sg->tuning;
            else if (prop == "glideTime") oldV = sg->glideTime;
            else if (prop == "ampVelTrack") oldV = sg->ampVelTrack;
            m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                m_ctrl.getProjectManager(), sg->id, prop, oldV, v));
        });
        return sl;
    };

    m_volSlider = makeSlider(mixCol, "Group Volume", " dB", -48.0, 12.0, 0.0, "volume");
    m_panSlider = makeSlider(mixCol, "Group Pan", " %", -100.0, 100.0, 0.0, "pan");
    m_tuneSlider = makeSlider(mixCol, "Group Tuning", " st", -24.0, 24.0, 0.0, "tuning");
    m_velTrackSlider = makeSlider(mixCol, "Vel Track", "", 0.0, 1.0, 1.0, "ampVelTrack");

    // Col 3: Trigger, Round-Robin, CC64, Legato, Voice Mutually-Exclusive Tags
    auto* behCol = cols->emplaceChild<guik::Widget>(&m_app);
    behCol->style().direction = guik::FlexDirection::Column;
    behCol->style().flex_grow = 1.2f;
    behCol->setGap(guik::SpacingToken::Xs);

    auto* trigField = behCol->emplaceChild<guik::FormField>("Trigger", guik::FormFieldLayout::Row, &m_app);
    trigField->setLabelWidth(88.0f);
    m_triggerCombo = trigField->setControl<guik::DropdownList>(&m_app);
    m_triggerCombo->setOptions(kTriggerModes);
    m_triggerCombo->onSelectionChanged.connect([this](size_t idx, std::string_view) {
        if (m_syncing) return;
        auto* sg = activeGroup();
        if (!sg || idx >= kTriggerModes.size()) return;
        m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
            m_ctrl.getProjectManager(), sg->id, "trigger", sg->trigger, kTriggerModes[idx]));
    });

    auto* seqField = behCol->emplaceChild<guik::FormField>("Seq Mode", guik::FormFieldLayout::Row, &m_app);
    seqField->setLabelWidth(88.0f);
    auto* seqRow = seqField->setControl<guik::Widget>(&m_app);
    seqRow->style().direction = guik::FlexDirection::Row;
    seqRow->setGap(guik::SpacingToken::Xs);
    m_seqModeCombo = seqRow->emplaceChild<guik::DropdownList>(&m_app);
    m_seqModeCombo->style().flex_grow = 1.0f;
    m_seqModeCombo->setOptions(kSeqModes);
    m_seqModeCombo->onSelectionChanged.connect([this](size_t idx, std::string_view) {
        if (m_syncing) return;
        auto* sg = activeGroup();
        if (!sg || idx >= kSeqModes.size()) return;
        m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
            m_ctrl.getProjectManager(), sg->id, "seqMode", sg->seqMode, kSeqModes[idx]));
    });

    m_seqLengthStep = seqRow->emplaceChild<guik::InputStepper>(&m_app);
    m_seqLengthStep->setLabel("Len");
    m_seqLengthStep->setRange(1.0, 32.0, 1.0);
    m_seqLengthStep->style().width = 104.0f;
    m_seqLengthStep->setTooltipText("Round-robin sequence length (seqLength)");
    m_seqLengthStep->onValueCommitted.connect([this](double v) {
        if (m_syncing) return;
        if (auto* sg = activeGroup()) {
            m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                m_ctrl.getProjectManager(), sg->id, "seqLength", sg->seqLength, static_cast<int>(v)));
        }
    });

    auto* ccRow = behCol->emplaceChild<guik::Widget>(&m_app);
    ccRow->style().direction = guik::FlexDirection::Row;
    ccRow->setGap(guik::SpacingToken::Sm);

    m_loCC64 = ccRow->emplaceChild<guik::InputStepper>(&m_app);
    m_loCC64->setLabel("CC64 Lo");
    m_loCC64->setRange(0.0, 127.0, 1.0);
    m_loCC64->style().flex_grow = 1.0f;
    m_loCC64->setTooltipText("Minimum sustain pedal CC64 value (0..127)");
    m_loCC64->onValueCommitted.connect([this](double v) {
        if (m_syncing) return;
        if (auto* sg = activeGroup()) {
            m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                m_ctrl.getProjectManager(), sg->id, "loCC64", sg->loCC64, static_cast<int>(v)));
        }
    });

    m_hiCC64 = ccRow->emplaceChild<guik::InputStepper>(&m_app);
    m_hiCC64->setLabel("CC64 Hi");
    m_hiCC64->setRange(0.0, 127.0, 1.0);
    m_hiCC64->style().flex_grow = 1.0f;
    m_hiCC64->setTooltipText("Maximum sustain pedal CC64 value (0..127)");
    m_hiCC64->onValueCommitted.connect([this](double v) {
        if (m_syncing) return;
        if (auto* sg = activeGroup()) {
            m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                m_ctrl.getProjectManager(), sg->id, "hiCC64", sg->hiCC64, static_cast<int>(v)));
        }
    });

    auto* legRow = behCol->emplaceChild<guik::Widget>(&m_app);
    legRow->style().direction = guik::FlexDirection::Row;
    legRow->style().align_items = guik::AlignItems::Center;
    legRow->style().min_height = 36.0f;
    legRow->setGap(guik::SpacingToken::Sm);

    m_legatoToggle = legRow->emplaceChild<guik::Toggle>("Legato", &m_app);
    m_legatoToggle->style().min_width = 92.0f;
    m_legatoToggle->style().flex_shrink = 0.0f;
    m_legatoToggle->onValueChanged.connect([this](bool on) {
        if (m_syncing) return;
        if (auto* sg = activeGroup()) {
            m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                m_ctrl.getProjectManager(), sg->id, "legatoEnabled", sg->legatoEnabled, on));
        }
    });

    auto* glideField = legRow->emplaceChild<guik::FormField>("Glide", guik::FormFieldLayout::Row, &m_app);
    glideField->setLabelWidth(44.0f);
    glideField->style().flex_grow = 1.0f;
    glideField->style().min_width = 120.0f;
    m_glideSlider = glideField->setControl<guik::Slider>(&m_app);
    m_glideSlider->setRange(0.0, 1.0);
    m_glideSlider->setValueSuffix(" s");
    m_glideSlider->setShowValue(true);
    m_glideSlider->setDecimals(2);
    m_glideSlider->onValueCommitted.connect([this](double v) {
        if (m_syncing) return;
        if (auto* sg = activeGroup()) {
            m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                m_ctrl.getProjectManager(), sg->id, "glideTime", sg->glideTime, v));
        }
    });

    auto* tagsField = behCol->emplaceChild<guik::FormField>("Tags", guik::FormFieldLayout::Row, &m_app);
    tagsField->setLabelWidth(88.0f);
    m_tagsBox = tagsField->setControl<guik::Textbox>("e.g. hihat,open", &m_app);
    m_tagsBox->onValueCommitted.connect([this](std::string_view t) {
        if (m_syncing) return;
        if (auto* sg = activeGroup()) {
            m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                m_ctrl.getProjectManager(), sg->id, "customTags", sg->customTags, std::string(t)));
        }
    });

    auto* silField = behCol->emplaceChild<guik::FormField>("Silenced By", guik::FormFieldLayout::Row, &m_app);
    silField->setLabelWidth(88.0f);
    m_silencedByBox = silField->setControl<guik::Textbox>("e.g. closed", &m_app);
    m_silencedByBox->onValueCommitted.connect([this](std::string_view t) {
        if (m_syncing) return;
        if (auto* sg = activeGroup()) {
            m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                m_ctrl.getProjectManager(), sg->id, "silencedByTags", sg->silencedByTags, std::string(t)));
        }
    });

    m_connections.push_back(ds::connectScoped(m_selection.onSelectionChanged, [this]() { scheduleRefresh(); }));
    auto* pm = m_ctrl.getProjectManager();
    m_connections.push_back(ds::connectScoped(pm->onNodeModified, [this](const ds::Uuid&, const std::string&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onProjectLoaded, [this]() { scheduleRefresh(); }));

    refresh();
}

GroupSettingsPanelView::~GroupSettingsPanelView() {
    if (m_alive) m_alive->store(false, std::memory_order_release);
}

void GroupSettingsPanelView::refreshLocalization() {
    if (m_envLabel) m_envLabel->setText(ds::tr("GroupSettings", "AmpEnv"));
    refresh();
}

void GroupSettingsPanelView::scheduleRefresh() {
    if (m_refreshScheduled) return;
    m_refreshScheduled = true;
    auto alive = m_alive;
    m_app.post([this, alive]() {
        if (!alive->load(std::memory_order_acquire)) return;
        m_refreshScheduled = false;
        refresh();
    });
}

SampleGroup* GroupSettingsPanelView::activeGroup() const {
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

void GroupSettingsPanelView::refresh() {
    m_syncing = true;
    SampleGroup* sg = activeGroup();
    if (!sg) {
        if (m_titleLabel) m_titleLabel->setText(ds::tr("GroupSettings", "Title"));
        m_syncing = false;
        return;
    }

    if (m_titleLabel) {
        m_titleLabel->setText(ds::tr("GroupSettings", "Title") + " — " + (sg->name.empty() ? "SampleGroup" : sg->name));
    }
    if (m_adsr) {
        m_adsr->setParams(secToVisual(sg->ampEnv.attack),
                          secToVisual(sg->ampEnv.decay),
                          static_cast<float>(sg->ampEnv.sustain),
                          secToVisual(sg->ampEnv.release));
    }
    if (m_volSlider) m_volSlider->setValue(sg->volume, false);
    if (m_panSlider) m_panSlider->setValue(sg->pan, false);
    if (m_tuneSlider) m_tuneSlider->setValue(sg->tuning, false);
    if (m_velTrackSlider) m_velTrackSlider->setValue(sg->ampVelTrack, false);
    if (m_triggerCombo) m_triggerCombo->setSelectedIndex(findIdx(kTriggerModes, sg->trigger), false);
    if (m_seqModeCombo) m_seqModeCombo->setSelectedIndex(findIdx(kSeqModes, sg->seqMode), false);
    if (m_seqLengthStep) m_seqLengthStep->setValue(static_cast<double>(std::max(1, sg->seqLength)), false);
    if (m_loCC64) m_loCC64->setValue(static_cast<double>(sg->loCC64), false);
    if (m_hiCC64) m_hiCC64->setValue(static_cast<double>(sg->hiCC64), false);
    if (m_legatoToggle) m_legatoToggle->setChecked(sg->legatoEnabled, false);
    if (m_glideSlider) m_glideSlider->setValue(sg->glideTime, false);
    if (m_tagsBox) m_tagsBox->setText(!sg->tags.empty() ? sg->tags : sg->customTags, false);
    if (m_silencedByBox) m_silencedByBox->setText(sg->silencedByTags, false);

    m_syncing = false;
}

} // namespace ds::ui
