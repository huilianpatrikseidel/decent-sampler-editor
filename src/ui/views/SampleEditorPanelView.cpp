#include "ui/views/SampleEditorPanelView.h"

#include <algorithm>
#include <cmath>
#include <filesystem>

#include "commands/ModifyZonePropertyCommand.h"
#include "common/I18n.h"
#include "common/Utf8.h"
#include "thirdparty/miniaudio/miniaudio.h"

namespace ds::ui {

SampleEditorPanelView::SampleEditorPanelView(guik::ApplicationContext& app,
                                             guik::Widget* parent,
                                             ApplicationController& ctrl,
                                             SelectionState& selection)
    : m_app(app), m_ctrl(ctrl), m_selection(selection) {
    m_root = parent->emplaceChild<guik::Container>(&m_app);
    m_root->style().direction = guik::FlexDirection::Column;
    m_root->style().flex_grow = 1.0f;
    m_root->setPadding(guik::SpacingToken::Sm);
    m_root->setGap(guik::SpacingToken::Sm);

    // Header row: sample path + info + audition, pitch detect, auto-loop (wrapped cleanly so no collisions)
    auto* topRow = m_root->emplaceChild<guik::Widget>(&m_app);
    topRow->style().direction = guik::FlexDirection::Row;
    topRow->style().flex_wrap = guik::FlexWrap::Wrap;
    topRow->style().align_items = guik::AlignItems::Center;
    topRow->setGap(guik::SpacingToken::Sm);

    m_fileLabel = topRow->emplaceChild<guik::Label>(ds::tr("SampleEditor", "SelectPrompt"), &m_app);
    m_fileLabel->setRole(guik::TextRole::SectionTitle);
    m_fileLabel->style().flex_grow = 1.0f;
    m_fileLabel->style().min_width = 160.0f;

    m_infoLabel = topRow->emplaceChild<guik::Label>("", &m_app);
    m_infoLabel->setRole(guik::TextRole::Caption);

    auto* actionRow = topRow->emplaceChild<guik::Widget>(&m_app);
    actionRow->style().direction = guik::FlexDirection::Row;
    actionRow->style().align_items = guik::AlignItems::Center;
    actionRow->style().flex_shrink = 0.0f;
    actionRow->setGap(guik::SpacingToken::Xs);

    m_auditionBtn = actionRow->emplaceChild<guik::Button>(ds::tr("SampleEditor", "Audition"), guik::ButtonVariant::Secondary, &m_app);
    m_auditionBtn->onClick.connect([this]() {
        SampleGroup* sg = nullptr;
        Zone* z = nullptr;
        int idx = -1;
        if (!getSelectedZone(sg, z, idx)) return;
        const int note = std::clamp(z->rootNote, 0, 127);
        const int vel = std::clamp((z->loVel + z->hiVel) / 2, 1, 127);
        m_ctrl.playNote(note, vel);
    });

    m_pitchBtn = actionRow->emplaceChild<guik::Button>(ds::tr("SampleEditor", "DetectPitch"), guik::ButtonVariant::Secondary, &m_app);
    m_pitchBtn->onClick.connect([this]() {
        SampleGroup* sg = nullptr;
        Zone* z = nullptr;
        int idx = -1;
        if (!getSelectedZone(sg, z, idx) || z->samplePath.empty()) return;
        auto* pm = m_ctrl.getProjectManager();
        const std::string resolved = pm ? pm->resolveAssetPath(z->samplePath) : z->samplePath;
        if (m_infoLabel) m_infoLabel->setText("Analyzing pitch...");
        m_ctrl.getAudioAnalyzer()->detectPitchAsync(resolved);
    });

    m_loopBtn = actionRow->emplaceChild<guik::Button>(ds::tr("SampleEditor", "AutoLoop"), guik::ButtonVariant::Secondary, &m_app);
    m_loopBtn->onClick.connect([this]() {
        SampleGroup* sg = nullptr;
        Zone* z = nullptr;
        int idx = -1;
        if (!getSelectedZone(sg, z, idx) || z->samplePath.empty()) return;
        auto* pm = m_ctrl.getProjectManager();
        const std::string resolved = pm ? pm->resolveAssetPath(z->samplePath) : z->samplePath;
        if (m_infoLabel) m_infoLabel->setText("Finding seamless loop...");
        m_ctrl.getAudioAnalyzer()->findBestLoopAsync(resolved);
    });

    // Main body: Waveform + Zone trim/gain controls
    auto* body = m_root->emplaceChild<guik::Widget>(&m_app);
    body->style().direction = guik::FlexDirection::Row;
    body->style().flex_grow = 1.0f;
    body->style().min_height = 0.0f;
    body->setGap(guik::SpacingToken::Md);

    m_waveform = body->emplaceChild<guik::WaveformDisplay>(&m_app);
    m_waveform->style().flex_grow = 1.0f;

    m_waveform->onSampleRangeChanged.connect([this](size_t startS, size_t endS) {
        if (m_syncing) return;
        SampleGroup* sg = nullptr;
        Zone* z = nullptr;
        int idx = -1;
        if (!getSelectedZone(sg, z, idx)) return;
        auto* undo = m_ctrl.getProjectManager()->getUndoStack();
        undo->beginMacro("Trim Sample Range");
        undo->push(std::make_unique<ModifyZonePropertyCommand>(
            m_ctrl.getProjectManager(), sg->id, idx, "sampleStart", z->sampleStart, static_cast<long long>(startS)));
        undo->push(std::make_unique<ModifyZonePropertyCommand>(
            m_ctrl.getProjectManager(), sg->id, idx, "sampleEnd", z->sampleEnd, static_cast<long long>(endS)));
        undo->endMacro();
    });

    m_waveform->onLoopRegionChanged.connect([this](size_t loopS, size_t loopE, size_t xfade) {
        if (m_syncing) return;
        SampleGroup* sg = nullptr;
        Zone* z = nullptr;
        int idx = -1;
        if (!getSelectedZone(sg, z, idx)) return;
        auto* undo = m_ctrl.getProjectManager()->getUndoStack();
        undo->beginMacro("Edit Loop Region");
        undo->push(std::make_unique<ModifyZonePropertyCommand>(
            m_ctrl.getProjectManager(), sg->id, idx, "loopStart", z->loopStart, static_cast<long long>(loopS)));
        undo->push(std::make_unique<ModifyZonePropertyCommand>(
            m_ctrl.getProjectManager(), sg->id, idx, "loopEnd", z->loopEnd, static_cast<long long>(loopE)));
        undo->push(std::make_unique<ModifyZonePropertyCommand>(
            m_ctrl.getProjectManager(), sg->id, idx, "loopCrossfade", z->loopCrossfade, static_cast<long long>(xfade)));
        undo->endMacro();
    });

    // Right mini-column for per-zone Volume / Pan / Tuning + Loop/Trim/Xfade numeric controls
    auto* rightCol = body->emplaceChild<guik::ScrollView>(&m_app);
    rightCol->style().width = 256.0f;
    rightCol->style().min_height = 0.0f;

    auto* rightInner = rightCol->emplaceChild<guik::Widget>(&m_app);
    rightInner->style().direction = guik::FlexDirection::Column;
    rightInner->setPadding(guik::SpacingToken::Xxs);
    rightInner->setGap(guik::SpacingToken::Xs);

    m_loopToggle = rightInner->emplaceChild<guik::Toggle>(ds::tr("SampleEditor", "Loop"), &m_app);
    m_loopToggle->onValueChanged.connect([this](bool enabled) {
        if (m_syncing) return;
        SampleGroup* sg = nullptr;
        Zone* z = nullptr;
        int idx = -1;
        if (!getSelectedZone(sg, z, idx)) return;
        m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyZonePropertyCommand>(
            m_ctrl.getProjectManager(), sg->id, idx, "loopEnabled", z->loopEnabled, enabled));
    });

    auto addZoneSlider = [&](const std::string& label, const std::string& suffix,
                             double minV, double maxV, double defV, const std::string& prop) -> guik::Slider* {
        auto* ff = rightInner->emplaceChild<guik::FormField>(label, guik::FormFieldLayout::Column, &m_app);
        auto* sl = ff->setControl<guik::Slider>(&m_app);
        sl->setRange(minV, maxV);
        sl->setDefaultValue(defV);
        sl->setValueSuffix(suffix);
        sl->setShowValue(true);
        sl->setDecimals(1);
        sl->onValueCommitted.connect([this, prop](double v) {
            if (m_syncing) return;
            SampleGroup* sg = nullptr;
            Zone* z = nullptr;
            int idx = -1;
            if (!getSelectedZone(sg, z, idx)) return;
            double oldV = 0.0;
            if (prop == "volume") oldV = z->volume;
            else if (prop == "pan") oldV = z->pan;
            else if (prop == "tuning") oldV = z->tuning;
            m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyZonePropertyCommand>(
                m_ctrl.getProjectManager(), sg->id, idx, prop, oldV, v));
        });
        return sl;
    };

    m_volSlider = addZoneSlider("Zone Volume", " dB", -48.0, 12.0, 0.0, "volume");
    m_panSlider = addZoneSlider("Zone Pan", " %", -100.0, 100.0, 0.0, "pan");
    m_tuneSlider = addZoneSlider("Zone Tuning", " st", -24.0, 24.0, 0.0, "tuning");

    auto addZoneFrameStepper = [&](const std::string& label, const std::string& unit, const std::string& prop) -> guik::InputStepper* {
        auto* st = rightInner->emplaceChild<guik::InputStepper>(&m_app);
        st->setLabel(label);
        st->setSuffix(unit.empty() ? "" : (" " + unit));
        st->setRange(0.0, 10000000.0, 64.0);
        st->onValueCommitted.connect([this, prop](double v) {
            if (m_syncing) return;
            SampleGroup* sg = nullptr;
            Zone* z = nullptr;
            int idx = -1;
            if (!getSelectedZone(sg, z, idx)) return;
            long long oldV = 0;
            if (prop == "sampleStart") oldV = z->sampleStart;
            else if (prop == "sampleEnd") oldV = z->sampleEnd;
            else if (prop == "loopCrossfade") oldV = z->loopCrossfade;
            m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyZonePropertyCommand>(
                m_ctrl.getProjectManager(), sg->id, idx, prop, oldV, static_cast<long long>(std::llround(v))));
        });
        return st;
    };

    m_startStep = addZoneFrameStepper("Start", "smpl", "sampleStart");
    m_endStep = addZoneFrameStepper("End", "smpl", "sampleEnd");
    m_xfadeStep = addZoneFrameStepper("Xfade", "smpl", "loopCrossfade");

    // Analyzer results
    auto* analyzer = m_ctrl.getAudioAnalyzer();
    m_connections.push_back(ds::connectScoped(analyzer->onPitchDetected, [this](const std::string& path, int midiNote, double cents) {
        SampleGroup* sg = nullptr;
        Zone* z = nullptr;
        int idx = -1;
        auto* pm = m_ctrl.getProjectManager();
        if (!getSelectedZone(sg, z, idx)) return;
        const std::string resolved = pm ? pm->resolveAssetPath(z->samplePath) : z->samplePath;
        if (z->samplePath != path && resolved != path) return;
        auto* undo = pm->getUndoStack();
        undo->beginMacro("Apply Detected Pitch");
        undo->push(std::make_unique<ModifyZonePropertyCommand>(
            pm, sg->id, idx, "rootNote", z->rootNote, std::clamp(midiNote, 0, 127)));
        undo->push(std::make_unique<ModifyZonePropertyCommand>(
            pm, sg->id, idx, "tuning", z->tuning, -cents / 100.0));
        undo->endMacro();
        if (m_infoLabel) {
            m_infoLabel->setText("Root MIDI " + std::to_string(midiNote) + " (" +
                                 ds::formatDouble(-cents, 1) + " cents)");
        }
    }));

    m_connections.push_back(ds::connectScoped(analyzer->onLoopDetected, [this](const std::string& path, double startS, double endS) {
        SampleGroup* sg = nullptr;
        Zone* z = nullptr;
        int idx = -1;
        auto* pm = m_ctrl.getProjectManager();
        if (!getSelectedZone(sg, z, idx)) return;
        const std::string resolved = pm ? pm->resolveAssetPath(z->samplePath) : z->samplePath;
        if (z->samplePath != path && resolved != path) return;
        auto* undo = m_ctrl.getProjectManager()->getUndoStack();
        undo->beginMacro("Apply Auto-Loop");
        undo->push(std::make_unique<ModifyZonePropertyCommand>(
            m_ctrl.getProjectManager(), sg->id, idx, "loopEnabled", z->loopEnabled, true));
        undo->push(std::make_unique<ModifyZonePropertyCommand>(
            m_ctrl.getProjectManager(), sg->id, idx, "loopStart", z->loopStart, static_cast<long long>(startS)));
        undo->push(std::make_unique<ModifyZonePropertyCommand>(
            m_ctrl.getProjectManager(), sg->id, idx, "loopEnd", z->loopEnd, static_cast<long long>(endS)));
        undo->endMacro();
        if (m_infoLabel) m_infoLabel->setText("Auto-loop applied");
    }));

    m_connections.push_back(ds::connectScoped(m_selection.onSelectionChanged, [this]() { scheduleRefresh(); }));
    auto* pm = m_ctrl.getProjectManager();
    m_connections.push_back(ds::connectScoped(pm->onNodeModified, [this](const ds::Uuid&, const std::string&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onProjectLoaded, [this]() { m_loadedPath.clear(); scheduleRefresh(); }));

    refresh();
}

SampleEditorPanelView::~SampleEditorPanelView() {
    if (m_alive) m_alive->store(false, std::memory_order_release);
}

void SampleEditorPanelView::refreshLocalization() {
    if (m_auditionBtn) m_auditionBtn->setLabel(ds::tr("SampleEditor", "Audition"));
    if (m_loopToggle) m_loopToggle->setLabel(ds::tr("SampleEditor", "Loop"));
    if (m_pitchBtn) m_pitchBtn->setLabel(ds::tr("SampleEditor", "DetectPitch"));
    if (m_loopBtn) m_loopBtn->setLabel(ds::tr("SampleEditor", "AutoLoop"));
    scheduleRefresh();
}

void SampleEditorPanelView::scheduleRefresh() {
    if (m_refreshScheduled) return;
    m_refreshScheduled = true;
    auto alive = m_alive;
    m_app.post([this, alive]() {
        if (!alive->load(std::memory_order_acquire)) return;
        m_refreshScheduled = false;
        refresh();
    });
}

bool SampleEditorPanelView::getSelectedZone(SampleGroup*& outGroup, Zone*& outZone, int& outIdx) const {
    auto* pm = m_ctrl.getProjectManager();
    if (!pm) return false;
    Node* n = pm->getNode(m_selection.selectedNodeId());
    if (!n || n->type != "SampleGroup") return false;
    auto* sg = static_cast<SampleGroup*>(n);
    const int idx = m_selection.selectedZoneIndex();
    if (idx < 0 || idx >= static_cast<int>(sg->zones.size())) return false;
    outGroup = sg;
    outZone = &sg->zones[static_cast<size_t>(idx)];
    outIdx = idx;
    return true;
}

void SampleEditorPanelView::loadWaveformForPathAsync(const std::string& path) {
    if (path == m_loadedPath) return;
    m_loadedPath = path;
    const uint64_t gen = ++m_loadGeneration;
    m_peakData.reset();
    m_totalFrames = 0;

    if (path.empty()) {
        if (m_waveform) m_waveform->setPeakData(nullptr);
        return;
    }

    auto alive = m_alive;
    m_app.taskPool().submitTask(
        guik::TaskPriority::Normal,
        "DecodeWaveform",
        [this, alive, path, gen](const guik::CancellationToken& cancel,
                                 std::function<void(guik::TaskProgress)>) {
            if (cancel.isCancelled()) return;
            ma_decoder_config cfg = ma_decoder_config_init(ma_format_f32, 1, 0);
            ma_decoder decoder{};
#ifdef _WIN32
            const std::wstring wpath = ds::toWide(path);
            if (ma_decoder_init_file_w(wpath.c_str(), &cfg, &decoder) != MA_SUCCESS) {
                return;
            }
#else
            if (ma_decoder_init_file(path.c_str(), &cfg, &decoder) != MA_SUCCESS) {
                return;
            }
#endif
            ma_uint64 lengthFrames = 0;
            ma_decoder_get_length_in_pcm_frames(&decoder, &lengthFrames);
            const ma_uint64 maxFrames =
                std::min<ma_uint64>(lengthFrames > 0 ? lengthFrames : 44100ULL * 30ULL, 44100ULL * 60ULL);
            std::vector<float> samples(static_cast<size_t>(maxFrames));
            ma_uint64 framesRead = 0;
            ma_decoder_read_pcm_frames(&decoder, samples.data(), maxFrames, &framesRead);
            const double sr =
                (decoder.outputSampleRate > 0) ? static_cast<double>(decoder.outputSampleRate) : 44100.0;
            ma_decoder_uninit(&decoder);

            if (cancel.isCancelled()) return;
            samples.resize(static_cast<size_t>(framesRead));
            std::shared_ptr<const guik::WaveformPeakData> peaks;
            if (!samples.empty()) {
                peaks = guik::WaveformPeakData::buildFromSamples(samples, sr);
            }

            const size_t totalF = static_cast<size_t>(framesRead);
            m_app.post([this, alive, gen, totalF, peaks = std::move(peaks)]() {
                if (!alive->load(std::memory_order_acquire) || gen != m_loadGeneration) return;
                m_totalFrames = totalF;
                m_peakData = peaks;
                if (m_waveform) m_waveform->setPeakData(m_peakData);
                refresh();
            });
        });
}

void SampleEditorPanelView::refresh() {
    m_syncing = true;
    SampleGroup* sg = nullptr;
    Zone* z = nullptr;
    int idx = -1;

    if (!getSelectedZone(sg, z, idx)) {
        if (m_fileLabel) m_fileLabel->setText(ds::tr("SampleEditor", "SelectPrompt"));
        if (m_infoLabel) m_infoLabel->setText("");
        if (m_waveform) m_waveform->setPeakData(nullptr);
        m_loadedPath.clear();
        m_syncing = false;
        return;
    }

    const auto* pm = m_ctrl.getProjectManager();
    const std::string resolvedPath = pm ? pm->resolveAssetPath(z->samplePath) : z->samplePath;
    const auto p = ds::pathFromUtf8(z->samplePath);
    if (m_fileLabel) {
        m_fileLabel->setText(z->samplePath.empty() ? "(No audio file)" : ds::pathToUtf8(p.filename()));
        m_fileLabel->setTooltipText(z->samplePath);
    }

    loadWaveformForPathAsync(resolvedPath);

    if (m_infoLabel) {
        m_infoLabel->setText("Root " + std::to_string(z->rootNote) + " | Range " +
                             std::to_string(z->loNote) + "-" + std::to_string(z->hiNote) +
                             " | " + std::to_string(m_totalFrames) + " frames");
    }
    if (m_loopToggle) m_loopToggle->setChecked(z->loopEnabled, false);
    if (m_volSlider) m_volSlider->setValue(z->volume, false);
    if (m_panSlider) m_panSlider->setValue(z->pan, false);
    if (m_tuneSlider) m_tuneSlider->setValue(z->tuning, false);
    if (m_startStep) m_startStep->setValue(static_cast<double>(z->sampleStart), false);
    if (m_endStep) m_endStep->setValue(static_cast<double>(z->sampleEnd), false);
    if (m_xfadeStep) m_xfadeStep->setValue(static_cast<double>(z->loopCrossfade), false);

    if (m_waveform) {
        const size_t endFrame = (z->sampleEnd > 0) ? static_cast<size_t>(z->sampleEnd) : m_totalFrames;
        m_waveform->setSampleRange(static_cast<size_t>(std::max<long long>(0, z->sampleStart)), endFrame);
        m_waveform->setLoopRegion(
            static_cast<size_t>(std::max<long long>(0, z->loopStart)),
            static_cast<size_t>(z->loopEnd > 0 ? z->loopEnd : static_cast<long long>(endFrame)),
            static_cast<size_t>(std::max<long long>(0, z->loopCrossfade)),
            z->loopEnabled);
    }

    m_syncing = false;
}

} // namespace ds::ui
