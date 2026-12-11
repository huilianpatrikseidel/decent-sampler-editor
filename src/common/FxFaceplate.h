#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include <guik/guik.hpp>

namespace ds::ui_shared {

struct FxKnobDesc {
    int paramId{0};
    std::string propName;
    std::string label;
    std::string unit;
    double minVal{0.0};
    double maxVal{1.0};
    double defaultVal{0.5};
    bool logarithmic{false};
    int decimals{2};
};

[[nodiscard]] inline double normToFxValue(const FxKnobDesc& spec, double norm) noexcept {
    const double u = std::clamp(norm, 0.0, 1.0);
    if (spec.logarithmic && spec.minVal > 0.0 && spec.maxVal > spec.minVal) {
        return spec.minVal * std::pow(spec.maxVal / spec.minVal, u);
    }
    return spec.minVal + u * (spec.maxVal - spec.minVal);
}

[[nodiscard]] inline double fxValueToNorm(const FxKnobDesc& spec, double val) noexcept {
    if (spec.maxVal <= spec.minVal) return 0.0;
    const double c = std::clamp(val, spec.minVal, spec.maxVal);
    if (spec.logarithmic && spec.minVal > 0.0) {
        return std::clamp(std::log(c / spec.minVal) / std::log(spec.maxVal / spec.minVal), 0.0, 1.0);
    }
    return std::clamp((c - spec.minVal) / (spec.maxVal - spec.minVal), 0.0, 1.0);
}

[[nodiscard]] inline std::string formatFxParamValue(double v, std::string_view unit, int decimals) {
    char buf[64]{};
    std::snprintf(buf, sizeof(buf), "%.*f", std::clamp(decimals, 0, 4), v);
    std::string out(buf);
    if (!unit.empty()) {
        out.push_back(' ');
        out.append(unit);
    }
    return out;
}

[[nodiscard]] inline std::vector<FxKnobDesc> fxFaceplateSchemaForType(std::string_view type) {
    if (type == "Compressor") {
        return {
            {0, "threshold",  "Threshold",  "dB", -60.0, 0.0,   -12.0, false, 1},
            {1, "ratio",      "Ratio",      ":1", 1.0,   20.0,  4.0,   false, 1},
            {2, "attack",     "Attack",     "ms", 0.1,   200.0, 5.0,   true,  1},
            {3, "release",    "Release",    "ms", 5.0,   1000.0,100.0, true,  0},
            {4, "inputGain",  "In Gain",    "dB", -24.0, 24.0,  0.0,   false, 1},
            {5, "outputGain", "Out Gain",   "dB", -24.0, 24.0,  0.0,   false, 1},
        };
    }
    if (type == "Delay") {
        return {
            {0, "time",         "Delay Time",    "s", 0.01,  2.0, 0.5, false, 2},
            {1, "feedback",     "Feedback",      "",  0.0,   0.98,0.3, false, 2},
            {2, "wetLevel",     "Wet Level",     "",  0.0,   1.0, 0.5, false, 2},
            {3, "stereoOffset", "Stereo Offset", "s", -0.5,  0.5, 0.0, false, 2},
        };
    }
    if (type == "Reverb") {
        return {
            {0, "size",     "Room Size", "", 0.0, 1.0, 0.5, false, 2},
            {1, "damp",     "Damping",   "", 0.0, 1.0, 0.5, false, 2},
            {2, "wetLevel", "Wet Level", "", 0.0, 1.0, 0.5, false, 2},
        };
    }
    if (type == "Filter") {
        return {
            {1, "cutoff",    "Cutoff",    "Hz", 20.0, 20000.0, 1000.0, true,  0},
            {2, "resonance", "Resonance", "Q",  0.5,  12.0,    1.0,    false, 2},
        };
    }
    if (type == "Chorus") {
        return {
            {0, "rate",  "Rate",  "Hz", 0.1, 10.0, 1.0, false, 2},
            {1, "depth", "Depth", "",   0.0, 1.0,  0.5, false, 2},
            {2, "mix",   "Mix",   "",   0.0, 1.0,  0.5, false, 2},
        };
    }
    if (type == "Gain") {
        return {
            {0, "level", "Gain Level", "dB", -48.0, 24.0, 0.0, false, 1},
        };
    }
    if (type == "Phaser") {
        return {
            {0, "mix",             "Mix",         "",   0.0,  1.0,    0.5,   false, 2},
            {1, "modDepth",        "Mod Depth",   "",   0.0,  1.0,    0.2,   false, 2},
            {2, "modRate",         "Mod Rate",    "Hz", 0.05, 10.0,   0.2,   false, 2},
            {3, "centerFrequency", "Center Freq", "Hz", 50.0, 8000.0, 400.0, true,  0},
            {4, "feedback",        "Feedback",    "",   0.0,  0.95,   0.7,   false, 2},
        };
    }
    if (type == "PitchShifter") {
        return {
            {0, "pitchShift", "Pitch Shift", "st", -24.0, 24.0, 0.0, false, 1},
            {1, "mix",        "Mix",         "",   0.0,   1.0,  0.5, false, 2},
        };
    }
    if (type == "WaveFolder") {
        return {
            {0, "drive",     "Drive",     "", 0.1,  10.0, 1.0,  false, 2},
            {1, "threshold", "Threshold", "", 0.05, 1.0,  0.25, false, 2},
        };
    }
    if (type == "WaveShaper") {
        return {
            {0, "drive",       "Drive",        "", 0.1, 10.0, 1.0, false, 2},
            {1, "driveBoost",  "Drive Boost",  "", 0.1, 10.0, 1.0, false, 2},
            {2, "outputLevel", "Output Level", "", 0.0, 1.0,  0.1, false, 2},
        };
    }
    if (type == "StereoSimulator") {
        return {
            {1, "width",     "Width",      "",   0.0,   1.0,  0.5,   false, 2},
            {2, "delayTime", "Delay Time", "s",  0.001, 0.04, 0.005, false, 3},
            {3, "modRate",   "Mod Rate",   "Hz", 0.05,  5.0,  0.5,   false, 2},
            {4, "modDepth",  "Mod Depth",  "",   0.0,   1.0,  0.3,   false, 2},
        };
    }
    if (type == "BitCrusher") {
        return {
            {0, "bitDepth",            "Bit Depth",  "bit", 1.0, 24.0, 24.0, false, 0},
            {1, "sampleRateReduction", "Downsample", "x",   1.0, 64.0, 1.0,  false, 0},
            {2, "mix",                 "Mix",        "",    0.0, 1.0,  1.0,  false, 2},
        };
    }
    return {};
}

inline guik::Widget* buildFxKnobGrid(
    guik::ApplicationContext& app,
    guik::Widget* host,
    const std::vector<FxKnobDesc>& specs,
    const std::function<double(const FxKnobDesc&)>& getter,
    const std::function<void(const FxKnobDesc&, double)>& onCommit) {
    auto* row = host->emplaceChild<guik::Widget>(&app);
    row->style().direction = guik::FlexDirection::Row;
    row->style().justify_content = guik::JustifyContent::SpaceAround;
    row->style().align_items = guik::AlignItems::Center;
    row->setGap(guik::SpacingToken::Sm);

    for (const auto& spec : specs) {
        auto* card = row->emplaceChild<guik::Card>("", &app);
        card->style().direction = guik::FlexDirection::Column;
        card->style().align_items = guik::AlignItems::Center;
        card->style().justify_content = guik::JustifyContent::Center;
        card->style().flex_grow = 1.0f;
        card->style().min_width = 84.0f;
        card->setPadding(guik::SpacingToken::Sm);
        card->setGap(guik::SpacingToken::Xs);

        auto* nameLbl = card->emplaceChild<guik::Label>(spec.label, &app);
        nameLbl->setRole(guik::TextRole::Caption);
        nameLbl->setAlign(guik::TextAlignH::Center);

        const double curVal = getter ? getter(spec) : spec.defaultVal;
        auto* knob = card->emplaceChild<guik::Knob>("", guik::KnobStyle::FlatArc, &app);
        knob->setRange(spec.minVal, spec.maxVal, (spec.decimals == 0) ? 1.0 : 0.0);
        knob->setDefaultValue(spec.defaultVal);
        knob->setScale(spec.logarithmic ? guik::RangeScale::Logarithmic : guik::RangeScale::Linear);
        knob->setValue(curVal, false);
        knob->setShowValue(false);
        knob->style().width = 58.0f;
        knob->style().height = 58.0f;

        auto* readout = card->emplaceChild<guik::Label>(
            formatFxParamValue(curVal, spec.unit, spec.decimals), &app);
        readout->setRole(guik::TextRole::MonoValue);
        readout->setAlign(guik::TextAlignH::Center);

        knob->onValueChanged.connect([readout, spec](double val, double) {
            if (readout) readout->setText(formatFxParamValue(val, spec.unit, spec.decimals));
        });
        knob->onValueCommitted.connect([spec, onCommit](double val) {
            if (onCommit) onCommit(spec, val);
        });
    }
    return row;
}

} // namespace ds::ui_shared
