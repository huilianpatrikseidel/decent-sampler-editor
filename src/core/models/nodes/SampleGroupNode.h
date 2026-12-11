#pragma once

#include <nlohmann/json.hpp>
#include <string>
#include <vector>

#include "common/Uuid.h"
#include "AudioNodeBase.h"
#include "Modulators.h"
#include "ZoneNode.h"

struct OscillatorParams {
    std::string waveform = "saw"; // sine, saw, square, triangle, noise, pluck, wavetable, harmonic, fm6op
    std::string wavetableFile;
    double wavetablePosition = 0.0;
    bool wavetableFrameInterpolation = true;
    std::string pluckType = "karplus_strong";
    double damping = 0.5;
    double pulseWidth = 0.5;
    int unisonVoices = 1;
    double detuneCents = 0.0;
    int fmAlgorithm = 0;
    std::vector<double> harmonicPartials = {1.0};

    [[nodiscard]] nlohmann::json toJson() const {
        return {
            {"waveform", waveform},
            {"wavetableFile", wavetableFile},
            {"wavetablePosition", wavetablePosition},
            {"wavetableFrameInterpolation", wavetableFrameInterpolation},
            {"pluckType", pluckType},
            {"damping", damping},
            {"pulseWidth", pulseWidth},
            {"unisonVoices", unisonVoices},
            {"detuneCents", detuneCents},
            {"fmAlgorithm", fmAlgorithm},
            {"harmonicPartials", harmonicPartials}
        };
    }

    [[nodiscard]] static OscillatorParams fromJson(const nlohmann::json& oObj) {
        OscillatorParams p;
        if (!oObj.is_object()) return p;
        p.waveform = oObj.value("waveform", std::string("saw"));
        p.wavetableFile = oObj.value("wavetableFile", std::string{});
        p.wavetablePosition = oObj.value("wavetablePosition", 0.0);
        p.wavetableFrameInterpolation = oObj.value("wavetableFrameInterpolation", true);
        p.pluckType = oObj.value("pluckType", std::string("karplus_strong"));
        p.damping = oObj.value("damping", 0.5);
        p.pulseWidth = oObj.value("pulseWidth", 0.5);
        p.unisonVoices = oObj.value("unisonVoices", 1);
        p.detuneCents = oObj.value("detuneCents", 0.0);
        p.fmAlgorithm = oObj.value("fmAlgorithm", 0);
        if (oObj.contains("harmonicPartials") && oObj["harmonicPartials"].is_array()) {
            p.harmonicPartials.clear();
            for (const auto& val : oObj["harmonicPartials"]) {
                if (val.is_number()) p.harmonicPartials.push_back(val.get<double>());
            }
            if (p.harmonicPartials.empty()) p.harmonicPartials = {1.0};
        }
        return p;
    }
};

struct SampleGroup : public Node {
    std::vector<Zone> zones;
    std::vector<ModRouting> routings;
    double volume = 0.0;
    double pan = 0.0;
    double tuning = 0.0;
    ADSR ampEnv;
    ADSR modEnv;

    bool isOscillator = false;
    bool isSynthContainer = false;
    ds::Uuid synthParentId;
    bool oscEnabled = true;
    OscillatorParams oscParams;

    bool filterEnabled = true;
    std::string filterType = "LowPass";
    double filterCutoff = 1000.0;
    double filterResonance = 1.0;
    double filterEnvDepth = 0.0;
    double filterKeyTrack = 0.0;

    std::vector<ds::Uuid> insertEffects;
    ds::Uuid outputBusId;

    std::string trigger = "attack"; // "attack", "release", "first", "legato"
    std::string seqMode = "normal"; // "normal", "round_robin", "random", "true_random"
    int seqLength = 0; // 0 = auto from zones
    int polyphony = 0; // 0 = unlimited
    int loCC64 = 0;
    int hiCC64 = 127;

    bool legatoEnabled = false;
    double glideTime = 0.05;
    std::string glideMode = "off"; // "off", "legato", "always"
    double ampVelTrack = 1.0;
    double pitchKeyTrack = 1.0;

    std::string customTags;
    std::string silencedByTags;
    std::string silencingMode = "fast";

    void accept(INodeVisitor* v) const override { v->visit(this); }
    SampleGroup() { type = "SampleGroup"; }

    [[nodiscard]] std::vector<PortDefinition> getPorts() const override {
        return {
            {"midi_in", PortDefinition::Input, PortDefinition::Midi, true},
            {"mod_in", PortDefinition::Input, PortDefinition::Control, true},
            {"audio_out", PortDefinition::Output, PortDefinition::Audio, false}
        };
    }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = Node::toJson();
        obj["volume"] = volume;
        obj["pan"] = pan;
        obj["tuning"] = tuning;
        obj["ampEnv"] = ampEnv.toJson();
        obj["modEnv"] = modEnv.toJson();
        obj["isOscillator"] = isOscillator;
        obj["isSynthContainer"] = isSynthContainer;
        obj["synthParentId"] = synthParentId.toString(false);
        obj["outputBusId"] = outputBusId.toString(false);
        obj["oscEnabled"] = oscEnabled;
        obj["oscParams"] = oscParams.toJson();

        obj["filterEnabled"] = filterEnabled;
        obj["filterType"] = filterType;
        obj["filterCutoff"] = filterCutoff;
        obj["filterResonance"] = filterResonance;
        obj["filterEnvDepth"] = filterEnvDepth;
        obj["filterKeyTrack"] = filterKeyTrack;

        obj["trigger"] = trigger;
        obj["seqMode"] = seqMode;
        obj["seqLength"] = seqLength;
        obj["polyphony"] = polyphony;
        obj["loCC64"] = loCC64;
        obj["hiCC64"] = hiCC64;
        obj["legatoEnabled"] = legatoEnabled;
        obj["glideTime"] = glideTime;
        obj["glideMode"] = glideMode;
        obj["ampVelTrack"] = ampVelTrack;
        obj["pitchKeyTrack"] = pitchKeyTrack;
        const std::string syncedTags = !tags.empty() ? tags : customTags;
        obj["tags"] = syncedTags;
        obj["customTags"] = syncedTags;
        obj["silencedByTags"] = silencedByTags;
        obj["silencingMode"] = silencingMode;

        nlohmann::json zonesArray = nlohmann::json::array();
        for (const auto& z : zones) zonesArray.push_back(z.toJson());
        obj["zones"] = std::move(zonesArray);

        nlohmann::json routingsArray = nlohmann::json::array();
        for (const auto& r : routings) routingsArray.push_back(r.toJson());
        obj["routings"] = std::move(routingsArray);

        nlohmann::json effectsArray = nlohmann::json::array();
        for (const auto& fx : insertEffects) effectsArray.push_back(fx.toString());
        obj["insertEffects"] = std::move(effectsArray);

        return obj;
    }

    void loadFromJson(const nlohmann::json& nodeObj) override {
        Node::loadFromJson(nodeObj);
        if (!nodeObj.is_object()) return;

        volume = nodeObj.value("volume", 0.0);
        pan = nodeObj.value("pan", 0.0);
        tuning = nodeObj.value("tuning", 0.0);

        if (nodeObj.contains("ampEnv")) ampEnv = ADSR::fromJson(nodeObj["ampEnv"]);
        if (nodeObj.contains("modEnv")) modEnv = ADSR::fromJson(nodeObj["modEnv"]);

        isOscillator = nodeObj.value("isOscillator", false);
        isSynthContainer = nodeObj.value("isSynthContainer", false);
        if (nodeObj.contains("synthParentId") && nodeObj["synthParentId"].is_string()) {
            synthParentId = ds::Uuid::fromString(nodeObj["synthParentId"].get<std::string>());
        }
        if (nodeObj.contains("outputBusId") && nodeObj["outputBusId"].is_string()) {
            outputBusId = ds::Uuid::fromString(nodeObj["outputBusId"].get<std::string>());
        }
        oscEnabled = nodeObj.value("oscEnabled", true);
        if (nodeObj.contains("oscParams")) oscParams = OscillatorParams::fromJson(nodeObj["oscParams"]);

        filterEnabled = nodeObj.value("filterEnabled", true);
        filterType = nodeObj.value("filterType", std::string("LowPass"));
        filterCutoff = nodeObj.value("filterCutoff", 1000.0);
        filterResonance = nodeObj.value("filterResonance", 1.0);
        filterEnvDepth = nodeObj.value("filterEnvDepth", 0.0);
        filterKeyTrack = nodeObj.value("filterKeyTrack", 0.0);

        trigger = nodeObj.value("trigger", std::string("attack"));
        seqMode = nodeObj.value("seqMode", std::string("normal"));
        seqLength = nodeObj.value("seqLength", 0);
        polyphony = nodeObj.value("polyphony", 0);
        loCC64 = nodeObj.value("loCC64", 0);
        hiCC64 = nodeObj.value("hiCC64", 127);
        legatoEnabled = nodeObj.value("legatoEnabled", false);
        glideTime = nodeObj.value("glideTime", 0.05);
        glideMode = nodeObj.value("glideMode", std::string(legatoEnabled ? "legato" : "off"));
        ampVelTrack = nodeObj.value("ampVelTrack", 1.0);
        pitchKeyTrack = nodeObj.value("pitchKeyTrack", 1.0);
        customTags = nodeObj.value("customTags", std::string{});
        if (tags.empty() && !customTags.empty()) tags = customTags;
        else if (customTags.empty() && !tags.empty()) customTags = tags;
        silencedByTags = nodeObj.value("silencedByTags", std::string{});
        silencingMode = nodeObj.value("silencingMode", std::string("fast"));

        if (nodeObj.contains("zones") && nodeObj["zones"].is_array()) {
            zones.clear();
            for (const auto& zObj : nodeObj["zones"]) {
                zones.push_back(Zone::fromJson(zObj));
            }
        }

        if (nodeObj.contains("routings") && nodeObj["routings"].is_array()) {
            routings.clear();
            for (const auto& rObj : nodeObj["routings"]) {
                routings.push_back(ModRouting::fromJson(rObj));
            }
        }

        if (nodeObj.contains("insertEffects") && nodeObj["insertEffects"].is_array()) {
            insertEffects.clear();
            for (const auto& item : nodeObj["insertEffects"]) {
                if (item.is_string()) {
                    const auto u = ds::Uuid::fromString(item.get<std::string>());
                    if (!u.isNull()) insertEffects.push_back(u);
                }
            }
        }
    }
};
