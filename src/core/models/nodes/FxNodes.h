#pragma once

#include <nlohmann/json.hpp>
#include <string>
#include <vector>

#include "AudioNodeBase.h"

struct DelayNode : public Node {
    double time = 0.5;
    double feedback = 0.3;
    double wetLevel = 0.5;
    double stereoOffset = 0.0;

    void accept(INodeVisitor* v) const override { v->visit(this); }
    DelayNode() { type = "Delay"; }
    [[nodiscard]] std::vector<PortDefinition> getPorts() const override {
        return {{"audio_in", PortDefinition::Input, PortDefinition::Audio, true},
                {"mod_in", PortDefinition::Input, PortDefinition::Control, true},
                {"audio_out", PortDefinition::Output, PortDefinition::Audio, false}};
    }
    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = Node::toJson();
        obj["time"] = time;
        obj["feedback"] = feedback;
        obj["wetLevel"] = wetLevel;
        obj["stereoOffset"] = stereoOffset;
        return obj;
    }
    void loadFromJson(const nlohmann::json& obj) override {
        Node::loadFromJson(obj);
        if (!obj.is_object()) return;
        time = obj.value("time", 0.5);
        feedback = obj.value("feedback", 0.3);
        wetLevel = obj.value("wetLevel", 0.5);
        stereoOffset = obj.value("stereoOffset", 0.0);
    }
};

struct ReverbNode : public Node {
    double size = 0.5;
    double damp = 0.5;
    double wetLevel = 0.5;
    std::string irPath; // For Convolution Reverb

    void accept(INodeVisitor* v) const override { v->visit(this); }
    ReverbNode() { type = "Reverb"; }
    [[nodiscard]] std::vector<PortDefinition> getPorts() const override {
        return {{"audio_in", PortDefinition::Input, PortDefinition::Audio, true},
                {"mod_in", PortDefinition::Input, PortDefinition::Control, true},
                {"audio_out", PortDefinition::Output, PortDefinition::Audio, false}};
    }
    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = Node::toJson();
        obj["size"] = size;
        obj["damp"] = damp;
        obj["wetLevel"] = wetLevel;
        obj["irPath"] = irPath;
        return obj;
    }
    void loadFromJson(const nlohmann::json& obj) override {
        Node::loadFromJson(obj);
        if (!obj.is_object()) return;
        size = obj.value("size", 0.5);
        damp = obj.value("damp", 0.5);
        wetLevel = obj.value("wetLevel", 0.5);
        irPath = obj.value("irPath", std::string{});
    }
};

struct FilterNode : public Node {
    std::string filterType = "LowPass";
    double cutoff = 1000.0;
    double resonance = 1.0;

    void accept(INodeVisitor* v) const override { v->visit(this); }
    FilterNode() { type = "Filter"; }
    [[nodiscard]] std::vector<PortDefinition> getPorts() const override {
        return {{"audio_in", PortDefinition::Input, PortDefinition::Audio, true},
                {"mod_in", PortDefinition::Input, PortDefinition::Control, true},
                {"audio_out", PortDefinition::Output, PortDefinition::Audio, false}};
    }
    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = Node::toJson();
        obj["filterType"] = filterType;
        obj["cutoff"] = cutoff;
        obj["resonance"] = resonance;
        return obj;
    }
    void loadFromJson(const nlohmann::json& obj) override {
        Node::loadFromJson(obj);
        if (!obj.is_object()) return;
        filterType = obj.value("filterType", std::string("LowPass"));
        cutoff = obj.value("cutoff", 1000.0);
        resonance = obj.value("resonance", 1.0);
    }
};

struct ChorusNode : public Node {
    double rate = 1.0;
    double depth = 0.5;
    double mix = 0.5;

    void accept(INodeVisitor* v) const override { v->visit(this); }
    ChorusNode() { type = "Chorus"; }
    [[nodiscard]] std::vector<PortDefinition> getPorts() const override {
        return {{"audio_in", PortDefinition::Input, PortDefinition::Audio, true},
                {"mod_in", PortDefinition::Input, PortDefinition::Control, true},
                {"audio_out", PortDefinition::Output, PortDefinition::Audio, false}};
    }
    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = Node::toJson();
        obj["rate"] = rate;
        obj["depth"] = depth;
        obj["mix"] = mix;
        return obj;
    }
    void loadFromJson(const nlohmann::json& obj) override {
        Node::loadFromJson(obj);
        if (!obj.is_object()) return;
        rate = obj.value("rate", 1.0);
        depth = obj.value("depth", 0.5);
        mix = obj.value("mix", 0.5);
    }
};

struct GainNode : public Node {
    double level = 0.0;
    std::string levelUnit = "decibels"; // or "linear"

    void accept(INodeVisitor* v) const override { v->visit(this); }
    GainNode() { type = "Gain"; }
    [[nodiscard]] std::vector<PortDefinition> getPorts() const override {
        return {{"audio_in", PortDefinition::Input, PortDefinition::Audio, true},
                {"mod_in", PortDefinition::Input, PortDefinition::Control, true},
                {"audio_out", PortDefinition::Output, PortDefinition::Audio, false}};
    }
    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = Node::toJson();
        obj["level"] = level;
        obj["levelUnit"] = levelUnit;
        return obj;
    }
    void loadFromJson(const nlohmann::json& obj) override {
        Node::loadFromJson(obj);
        if (!obj.is_object()) return;
        level = obj.value("level", 0.0);
        levelUnit = obj.value("levelUnit", std::string("decibels"));
    }
};

struct PhaserNode : public Node {
    double mix = 0.5;
    double modDepth = 0.2;
    double modRate = 0.2;
    double centerFrequency = 400.0;
    double feedback = 0.7;

    void accept(INodeVisitor* v) const override { v->visit(this); }
    PhaserNode() { type = "Phaser"; }
    [[nodiscard]] std::vector<PortDefinition> getPorts() const override {
        return {{"audio_in", PortDefinition::Input, PortDefinition::Audio, true},
                {"mod_in", PortDefinition::Input, PortDefinition::Control, true},
                {"audio_out", PortDefinition::Output, PortDefinition::Audio, false}};
    }
    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = Node::toJson();
        obj["mix"] = mix;
        obj["modDepth"] = modDepth;
        obj["modRate"] = modRate;
        obj["centerFrequency"] = centerFrequency;
        obj["feedback"] = feedback;
        return obj;
    }
    void loadFromJson(const nlohmann::json& obj) override {
        Node::loadFromJson(obj);
        if (!obj.is_object()) return;
        mix = obj.value("mix", 0.5);
        modDepth = obj.value("modDepth", 0.2);
        modRate = obj.value("modRate", 0.2);
        centerFrequency = obj.value("centerFrequency", 400.0);
        feedback = obj.value("feedback", 0.7);
    }
};

struct PitchShifterNode : public Node {
    double pitchShift = 0.0;
    double mix = 0.5;

    void accept(INodeVisitor* v) const override { v->visit(this); }
    PitchShifterNode() { type = "PitchShifter"; }
    [[nodiscard]] std::vector<PortDefinition> getPorts() const override {
        return {{"audio_in", PortDefinition::Input, PortDefinition::Audio, true},
                {"mod_in", PortDefinition::Input, PortDefinition::Control, true},
                {"audio_out", PortDefinition::Output, PortDefinition::Audio, false}};
    }
    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = Node::toJson();
        obj["pitchShift"] = pitchShift;
        obj["mix"] = mix;
        return obj;
    }
    void loadFromJson(const nlohmann::json& obj) override {
        Node::loadFromJson(obj);
        if (!obj.is_object()) return;
        pitchShift = obj.value("pitchShift", 0.0);
        mix = obj.value("mix", 0.5);
    }
};

struct WaveFolderNode : public Node {
    double drive = 1.0;
    double threshold = 0.25;

    void accept(INodeVisitor* v) const override { v->visit(this); }
    WaveFolderNode() { type = "WaveFolder"; }
    [[nodiscard]] std::vector<PortDefinition> getPorts() const override {
        return {{"audio_in", PortDefinition::Input, PortDefinition::Audio, true},
                {"mod_in", PortDefinition::Input, PortDefinition::Control, true},
                {"audio_out", PortDefinition::Output, PortDefinition::Audio, false}};
    }
    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = Node::toJson();
        obj["drive"] = drive;
        obj["threshold"] = threshold;
        return obj;
    }
    void loadFromJson(const nlohmann::json& obj) override {
        Node::loadFromJson(obj);
        if (!obj.is_object()) return;
        drive = obj.value("drive", 1.0);
        threshold = obj.value("threshold", 0.25);
    }
};

struct WaveShaperNode : public Node {
    double drive = 1.0;
    double driveBoost = 1.0;
    double outputLevel = 0.1;
    bool highQuality = true;

    void accept(INodeVisitor* v) const override { v->visit(this); }
    WaveShaperNode() { type = "WaveShaper"; }
    [[nodiscard]] std::vector<PortDefinition> getPorts() const override {
        return {{"audio_in", PortDefinition::Input, PortDefinition::Audio, true},
                {"mod_in", PortDefinition::Input, PortDefinition::Control, true},
                {"audio_out", PortDefinition::Output, PortDefinition::Audio, false}};
    }
    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = Node::toJson();
        obj["drive"] = drive;
        obj["driveBoost"] = driveBoost;
        obj["outputLevel"] = outputLevel;
        obj["highQuality"] = highQuality;
        return obj;
    }
    void loadFromJson(const nlohmann::json& obj) override {
        Node::loadFromJson(obj);
        if (!obj.is_object()) return;
        drive = obj.value("drive", 1.0);
        driveBoost = obj.value("driveBoost", 1.0);
        outputLevel = obj.value("outputLevel", 0.1);
        highQuality = obj.value("highQuality", true);
    }
};

struct StereoSimulatorNode : public Node {
    std::string algorithm = "adt";
    double width = 0.5;
    double delayTime = 0.005;
    double modRate = 0.5;
    double modDepth = 0.3;

    void accept(INodeVisitor* v) const override { v->visit(this); }
    StereoSimulatorNode() { type = "StereoSimulator"; }
    [[nodiscard]] std::vector<PortDefinition> getPorts() const override {
        return {{"audio_in", PortDefinition::Input, PortDefinition::Audio, true},
                {"mod_in", PortDefinition::Input, PortDefinition::Control, true},
                {"audio_out", PortDefinition::Output, PortDefinition::Audio, false}};
    }
    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = Node::toJson();
        obj["algorithm"] = algorithm;
        obj["width"] = width;
        obj["delayTime"] = delayTime;
        obj["modRate"] = modRate;
        obj["modDepth"] = modDepth;
        return obj;
    }
    void loadFromJson(const nlohmann::json& obj) override {
        Node::loadFromJson(obj);
        if (!obj.is_object()) return;
        algorithm = obj.value("algorithm", std::string("adt"));
        width = obj.value("width", 0.5);
        delayTime = obj.value("delayTime", 0.005);
        modRate = obj.value("modRate", 0.5);
        modDepth = obj.value("modDepth", 0.3);
    }
};

struct BitCrusherNode : public Node {
    int bitDepth = 24;
    int sampleRateReduction = 1;
    double mix = 1.0;

    void accept(INodeVisitor* v) const override { v->visit(this); }
    BitCrusherNode() { type = "BitCrusher"; }
    [[nodiscard]] std::vector<PortDefinition> getPorts() const override {
        return {{"audio_in", PortDefinition::Input, PortDefinition::Audio, true},
                {"mod_in", PortDefinition::Input, PortDefinition::Control, true},
                {"audio_out", PortDefinition::Output, PortDefinition::Audio, false}};
    }
    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = Node::toJson();
        obj["bitDepth"] = bitDepth;
        obj["sampleRateReduction"] = sampleRateReduction;
        obj["mix"] = mix;
        return obj;
    }
    void loadFromJson(const nlohmann::json& obj) override {
        Node::loadFromJson(obj);
        if (!obj.is_object()) return;
        bitDepth = obj.value("bitDepth", 24);
        sampleRateReduction = obj.value("sampleRateReduction", 1);
        mix = obj.value("mix", 1.0);
    }
};

struct EqBand {
    std::string type = "Peak";
    double freq = 1000.0;
    double gain = 0.0;
    double q = 1.0;

    [[nodiscard]] nlohmann::json toJson() const {
        return {{"type", type}, {"freq", freq}, {"gain", gain}, {"q", q}};
    }
    [[nodiscard]] static EqBand fromJson(const nlohmann::json& obj) {
        EqBand b;
        if (!obj.is_object()) return b;
        b.type = obj.value("type", std::string("Peak"));
        b.freq = obj.value("freq", 1000.0);
        b.gain = obj.value("gain", 0.0);
        b.q = obj.value("q", 1.0);
        return b;
    }
};

struct EqualizerNode : public Node {
    std::vector<EqBand> bands;

    void accept(INodeVisitor* v) const override { v->visit(this); }
    EqualizerNode() {
        type = "Equalizer";
        bands.push_back({"LowShelf", 100.0, 0.0, 1.0});
        bands.push_back({"Peak", 500.0, 0.0, 1.0});
        bands.push_back({"Peak", 2000.0, 0.0, 1.0});
        bands.push_back({"HighShelf", 8000.0, 0.0, 1.0});
    }
    [[nodiscard]] std::vector<PortDefinition> getPorts() const override {
        return {{"audio_in", PortDefinition::Input, PortDefinition::Audio, true},
                {"mod_in", PortDefinition::Input, PortDefinition::Control, true},
                {"audio_out", PortDefinition::Output, PortDefinition::Audio, false}};
    }
    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = Node::toJson();
        nlohmann::json arr = nlohmann::json::array();
        for (const auto& b : bands) arr.push_back(b.toJson());
        obj["bands"] = std::move(arr);
        return obj;
    }
    void loadFromJson(const nlohmann::json& obj) override {
        Node::loadFromJson(obj);
        if (!obj.is_object()) return;
        if (obj.contains("bands") && obj["bands"].is_array()) {
            bands.clear();
            for (const auto& item : obj["bands"]) {
                bands.push_back(EqBand::fromJson(item));
            }
        }
    }
};

struct CompressorNode : public Node {
    double threshold = -12.0;   // -60..0 dB
    double ratio = 4.0;         // 1..20 :1
    double attack = 5.0;        // 0.1..200 ms
    double release = 100.0;     // 5..1000 ms
    double inputGain = 0.0;     // -24..+24 dB
    double outputGain = 0.0;    // -24..+24 dB
    bool autoBypass = false;

    void accept(INodeVisitor* v) const override { v->visit(this); }
    CompressorNode() { type = "Compressor"; }

    [[nodiscard]] std::vector<PortDefinition> getPorts() const override {
        return {{"audio_in", PortDefinition::Input, PortDefinition::Audio, true},
                {"mod_in", PortDefinition::Input, PortDefinition::Control, true},
                {"audio_out", PortDefinition::Output, PortDefinition::Audio, false}};
    }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = Node::toJson();
        obj["threshold"] = threshold;
        obj["ratio"] = ratio;
        obj["attack"] = attack;
        obj["release"] = release;
        obj["inputGain"] = inputGain;
        obj["outputGain"] = outputGain;
        obj["autoBypass"] = autoBypass;
        return obj;
    }

    void loadFromJson(const nlohmann::json& obj) override {
        Node::loadFromJson(obj);
        if (!obj.is_object()) return;
        threshold = obj.value("threshold", -12.0);
        ratio = obj.value("ratio", 4.0);
        attack = obj.value("attack", 5.0);
        release = obj.value("release", 100.0);
        inputGain = obj.value("inputGain", 0.0);
        outputGain = obj.value("outputGain", 0.0);
        autoBypass = obj.value("autoBypass", false);
    }
};
