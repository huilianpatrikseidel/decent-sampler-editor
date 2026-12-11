#include "GuikEqualizerView.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "../src/Equalizer/Biquad.h"

namespace ds::plugins {

namespace {

constexpr int kMaxEqBands = 24;

Steinberg::Vst::ParamID bandParamId(int bandIdx, int offset) noexcept {
    return static_cast<Steinberg::Vst::ParamID>(bandIdx * 10 + offset);
}

std::string formatFreqText(double hz) {
    char buf[32]{};
    if (hz >= 1000.0) std::snprintf(buf, sizeof(buf), "%.2f kHz", hz / 1000.0);
    else std::snprintf(buf, sizeof(buf), "%.0f Hz", hz);
    return buf;
}

std::string formatDbText(double db) {
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%+.1f dB", db);
    return buf;
}

std::string formatQText(double q) {
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "Q %.2f", q);
    return buf;
}

} // namespace

GuikEqualizerView::GuikEqualizerView(Steinberg::Vst::EditController* controller)
    : GuikVst3PlugView(controller, 680, 420) {}

double GuikEqualizerView::evalBandFreqHz(int bandIdx) const noexcept {
    const double n = getParamNorm(bandParamId(bandIdx, 1));
    return 20.0 * std::pow(1000.0, n);
}

double GuikEqualizerView::evalBandGainDb(int bandIdx) const noexcept {
    const double n = getParamNorm(bandParamId(bandIdx, 2));
    return (n * 60.0) - 30.0;
}

double GuikEqualizerView::evalBandQ(int bandIdx) const noexcept {
    const double n = getParamNorm(bandParamId(bandIdx, 3));
    return 0.1 * std::pow(400.0, n);
}

int GuikEqualizerView::evalBandTypeIdx(int bandIdx) const noexcept {
    const double n = getParamNorm(bandParamId(bandIdx, 4));
    return std::clamp(static_cast<int>(std::lround(n * 6.0)), 0, 6);
}

void GuikEqualizerView::buildUi(guik::ApplicationContext& app, guik::Widget* contentHost) {
    auto* root = contentHost->emplaceChild<guik::Container>(&app);
    root->style().direction = guik::FlexDirection::Column;
    root->style().flex_grow = 1.0f;
    root->setPadding(guik::SpacingToken::Md);
    root->setGap(guik::SpacingToken::Sm);

    // Top bar: Title + Band selector + Enable + Filter Type
    auto* topBar = root->emplaceChild<guik::Widget>(&app);
    topBar->style().direction = guik::FlexDirection::Row;
    topBar->style().align_items = guik::AlignItems::Center;
    topBar->setGap(guik::SpacingToken::Sm);

    auto* titleLbl = topBar->emplaceChild<guik::Label>("EQUALIZER", &app);
    titleLbl->setRole(guik::TextRole::SectionTitle);
    titleLbl->style().flex_grow = 1.0f;

    m_bandCombo = topBar->emplaceChild<guik::DropdownList>(&app);
    std::vector<std::string> bandNames;
    bandNames.reserve(kMaxEqBands);
    for (int i = 0; i < kMaxEqBands; ++i) {
        bandNames.push_back("Band " + std::to_string(i + 1));
    }
    m_bandCombo->setOptions(std::move(bandNames));
    m_bandCombo->setSelectedIndex(0, false);
    m_bandCombo->style().width = 110.0f;
    m_bandCombo->onSelectionChanged.connect([this](size_t idx, std::string_view) {
        m_selectedBand = std::clamp(static_cast<int>(idx), 0, kMaxEqBands - 1);
        refreshBandControlsFromController();
    });

    m_enableToggle = topBar->emplaceChild<guik::Toggle>("Active", &app);
    m_enableToggle->onValueChanged.connect([this](bool checked) {
        if (m_syncing) return;
        setParamFromUi(bandParamId(m_selectedBand, 0), checked ? 1.0 : 0.0, true);
        refreshGraphFromController();
    });

    m_typeCombo = topBar->emplaceChild<guik::DropdownList>(&app);
    m_typeCombo->setOptions({"Peak", "LowShelf", "HighShelf", "LowPass", "HighPass", "BandPass", "Notch"});
    m_typeCombo->style().width = 120.0f;
    m_typeCombo->onSelectionChanged.connect([this](size_t idx, std::string_view) {
        if (m_syncing) return;
        const double norm = static_cast<double>(std::clamp<size_t>(idx, 0, 6)) / 6.0;
        setParamFromUi(bandParamId(m_selectedBand, 4), norm, true);
        refreshGraphFromController();
    });

    // Center: Interactive EqualizerGraph
    m_graph = root->emplaceChild<guik::EqualizerGraph>(&app);
    m_graph->style().flex_grow = 1.0f;
    m_graph->setCurveEvaluator([this](float freqHz) -> float {
        if (!controller()) return 0.0f;
        constexpr double kSampleRate = 44100.0;
        double totalMag = 1.0;
        for (int b = 0; b < kMaxEqBands; ++b) {
            if (getParamNorm(bandParamId(b, 0)) > 0.5) {
                BiquadFilter f;
                f.calculateCoefficients(
                    static_cast<FilterType>(evalBandTypeIdx(b)),
                    kSampleRate,
                    evalBandFreqHz(b),
                    evalBandQ(b),
                    evalBandGainDb(b));
                totalMag *= f.evaluateMagnitude(static_cast<double>(freqHz), kSampleRate);
            }
        }
        return static_cast<float>(20.0 * std::log10(std::max(totalMag, 1.0e-10)));
    });
    m_graph->onBandChanged.connect([this](size_t visualIdx, float freqHz, float gainDb) {
        if (m_syncing) return;
        // Map visualIdx back to nth enabled band, or m_selectedBand if none match
        int targetBand = m_selectedBand;
        size_t activeIdx = 0;
        for (int b = 0; b < kMaxEqBands; ++b) {
            if (getParamNorm(bandParamId(b, 0)) > 0.5) {
                if (activeIdx == visualIdx) {
                    targetBand = b;
                    break;
                }
                ++activeIdx;
            }
        }
        m_selectedBand = targetBand;
        const double normFreq = std::clamp(std::log(std::clamp(static_cast<double>(freqHz), 20.0, 20000.0) / 20.0) / std::log(1000.0), 0.0, 1.0);
        const double normGain = std::clamp((static_cast<double>(gainDb) + 30.0) / 60.0, 0.0, 1.0);
        setParamFromUi(bandParamId(targetBand, 1), normFreq, true);
        setParamFromUi(bandParamId(targetBand, 2), normGain, true);
        refreshBandControlsFromController();
    });

    // Bottom bar: Freq / Gain / Q Knobs for selected band
    auto* bottomBar = root->emplaceChild<guik::Card>("", &app);
    bottomBar->style().direction = guik::FlexDirection::Row;
    bottomBar->style().justify_content = guik::JustifyContent::SpaceAround;
    bottomBar->style().align_items = guik::AlignItems::Center;
    bottomBar->setPadding(guik::SpacingToken::Sm);
    bottomBar->setGap(guik::SpacingToken::Md);

    auto makeKnobCol = [&](const std::string& label, double defNorm, guik::Knob*& outKnob, guik::Label*& outLbl) {
        auto* col = bottomBar->emplaceChild<guik::Widget>(&app);
        col->style().direction = guik::FlexDirection::Column;
        col->style().align_items = guik::AlignItems::Center;
        col->setGap(guik::SpacingToken::Xs);
        auto* lbl = col->emplaceChild<guik::Label>(label, &app);
        lbl->setRole(guik::TextRole::Caption);
        outKnob = col->emplaceChild<guik::Knob>("", guik::KnobStyle::FlatArc, &app);
        outKnob->setRange(0.0, 1.0, 0.0);
        outKnob->setDefaultValue(defNorm);
        outKnob->style().width = 48.0f;
        outKnob->style().height = 48.0f;
        outLbl = col->emplaceChild<guik::Label>("", &app);
        outLbl->setRole(guik::TextRole::MonoValue);
    };

    makeKnobCol("Frequency", 0.5, m_freqKnob, m_freqLbl);
    makeKnobCol("Gain", 0.5, m_gainKnob, m_gainLbl);
    makeKnobCol("Resonance (Q)", 0.38, m_qKnob, m_qLbl);

    m_freqKnob->onDragStart.connect([this](double) {
        if (controller()) { m_freqDragging = true; controller()->beginEdit(bandParamId(m_selectedBand, 1)); }
    });
    m_freqKnob->onValueChanged.connect([this](double v, double) {
        if (m_syncing) return;
        setParamFromUi(bandParamId(m_selectedBand, 1), v, !m_freqDragging);
        if (m_freqLbl) m_freqLbl->setText(formatFreqText(evalBandFreqHz(m_selectedBand)));
        refreshGraphFromController();
    });
    m_freqKnob->onDragEnd.connect([this](double) {
        if (controller() && m_freqDragging) { m_freqDragging = false; controller()->endEdit(bandParamId(m_selectedBand, 1)); }
    });

    m_gainKnob->onDragStart.connect([this](double) {
        if (controller()) { m_gainDragging = true; controller()->beginEdit(bandParamId(m_selectedBand, 2)); }
    });
    m_gainKnob->onValueChanged.connect([this](double v, double) {
        if (m_syncing) return;
        setParamFromUi(bandParamId(m_selectedBand, 2), v, !m_gainDragging);
        if (m_gainLbl) m_gainLbl->setText(formatDbText(evalBandGainDb(m_selectedBand)));
        refreshGraphFromController();
    });
    m_gainKnob->onDragEnd.connect([this](double) {
        if (controller() && m_gainDragging) { m_gainDragging = false; controller()->endEdit(bandParamId(m_selectedBand, 2)); }
    });

    m_qKnob->onDragStart.connect([this](double) {
        if (controller()) { m_qDragging = true; controller()->beginEdit(bandParamId(m_selectedBand, 3)); }
    });
    m_qKnob->onValueChanged.connect([this](double v, double) {
        if (m_syncing) return;
        setParamFromUi(bandParamId(m_selectedBand, 3), v, !m_qDragging);
        if (m_qLbl) m_qLbl->setText(formatQText(evalBandQ(m_selectedBand)));
        refreshGraphFromController();
    });
    m_qKnob->onDragEnd.connect([this](double) {
        if (controller() && m_qDragging) { m_qDragging = false; controller()->endEdit(bandParamId(m_selectedBand, 3)); }
    });

    refreshBandControlsFromController();
    refreshGraphFromController();
}

void GuikEqualizerView::refreshBandControlsFromController() {
    if (!controller()) return;
    const bool prevSync = m_syncing;
    m_syncing = true;

    const bool enabled = getParamNorm(bandParamId(m_selectedBand, 0)) > 0.5;
    if (m_enableToggle) m_enableToggle->setChecked(enabled, false);
    if (m_typeCombo) m_typeCombo->setSelectedIndex(static_cast<size_t>(evalBandTypeIdx(m_selectedBand)), false);

    if (!m_freqDragging && m_freqKnob) m_freqKnob->setValue(getParamNorm(bandParamId(m_selectedBand, 1)), false);
    if (!m_gainDragging && m_gainKnob) m_gainKnob->setValue(getParamNorm(bandParamId(m_selectedBand, 2)), false);
    if (!m_qDragging && m_qKnob) m_qKnob->setValue(getParamNorm(bandParamId(m_selectedBand, 3)), false);

    if (m_freqLbl) m_freqLbl->setText(formatFreqText(evalBandFreqHz(m_selectedBand)));
    if (m_gainLbl) m_gainLbl->setText(formatDbText(evalBandGainDb(m_selectedBand)));
    if (m_qLbl) m_qLbl->setText(formatQText(evalBandQ(m_selectedBand)));

    m_syncing = prevSync;
}

void GuikEqualizerView::refreshGraphFromController() {
    if (!m_graph || !controller()) return;
    std::vector<guik::EqBandVisual> visuals;
    for (int b = 0; b < kMaxEqBands; ++b) {
        if (getParamNorm(bandParamId(b, 0)) > 0.5) {
            guik::EqBandVisual vis;
            vis.freq_hz = static_cast<float>(evalBandFreqHz(b));
            vis.gain_db = static_cast<float>(evalBandGainDb(b));
            vis.q = static_cast<float>(evalBandQ(b));
            vis.enabled = true;
            visuals.push_back(vis);
        }
    }
    m_graph->setBands(std::move(visuals));
}

void GuikEqualizerView::syncFromController() {
    refreshBandControlsFromController();
    refreshGraphFromController();
}

void GuikEqualizerView::onBeforeDetach() {
    if (controller()) {
        if (m_freqDragging) controller()->endEdit(bandParamId(m_selectedBand, 1));
        if (m_gainDragging) controller()->endEdit(bandParamId(m_selectedBand, 2));
        if (m_qDragging) controller()->endEdit(bandParamId(m_selectedBand, 3));
    }
    m_freqDragging = false;
    m_gainDragging = false;
    m_qDragging = false;
    m_bandCombo = nullptr;
    m_enableToggle = nullptr;
    m_typeCombo = nullptr;
    m_graph = nullptr;
    m_freqKnob = nullptr;
    m_freqLbl = nullptr;
    m_gainKnob = nullptr;
    m_gainLbl = nullptr;
    m_qKnob = nullptr;
    m_qLbl = nullptr;
}

} // namespace ds::plugins
