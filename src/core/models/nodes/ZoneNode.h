#pragma once

#include <nlohmann/json.hpp>
#include <string>

#include "Modulators.h"

struct Zone {
    std::string samplePath;
    int loNote = 0;
    int hiNote = 127;
    int rootNote = 60;
    int loVel = 1;
    int hiVel = 127;
    int seqPosition = 1; // Round Robins
    int keySwitchNote = -1; // -1 if unused
    std::string micLayer = "Close"; // Multi-Mic Mix

    double tuning = 0.0;
    double volume = 0.0;
    double pan = 0.0;

    // Bounds and Looping
    long long sampleStart = 0;
    long long sampleEnd = 0; // 0 means end of file
    bool loopEnabled = false;
    long long loopStart = 0;
    long long loopEnd = 0;
    long long loopCrossfade = 0;

    bool useLocalAmpEnv = false;
    ADSR ampEnv;

    [[nodiscard]] nlohmann::json toJson() const {
        nlohmann::json obj = {
            {"samplePath", samplePath},
            {"loNote", loNote},
            {"hiNote", hiNote},
            {"rootNote", rootNote},
            {"loVel", loVel},
            {"hiVel", hiVel},
            {"seqPosition", seqPosition},
            {"keySwitchNote", keySwitchNote},
            {"micLayer", micLayer},
            {"tuning", tuning},
            {"volume", volume},
            {"pan", pan},
            {"loopEnabled", loopEnabled},
            {"loopStart", loopStart},
            {"loopEnd", loopEnd},
            {"loopCrossfade", loopCrossfade},
            {"useLocalAmpEnv", useLocalAmpEnv},
            {"sampleStart", sampleStart},
            {"sampleEnd", sampleEnd}
        };
        if (useLocalAmpEnv) obj["ampEnv"] = ampEnv.toJson();
        return obj;
    }

    [[nodiscard]] static Zone fromJson(const nlohmann::json& zObj) {
        Zone zone;
        if (!zObj.is_object()) return zone;
        zone.samplePath = zObj.value("samplePath", std::string{});
        zone.loNote = zObj.value("loNote", 0);
        zone.hiNote = zObj.value("hiNote", 127);
        zone.rootNote = zObj.value("rootNote", 60);
        zone.loVel = zObj.value("loVel", 1);
        zone.hiVel = zObj.value("hiVel", 127);
        zone.seqPosition = zObj.value("seqPosition", 1);
        zone.keySwitchNote = zObj.value("keySwitchNote", -1);
        zone.micLayer = zObj.value("micLayer", std::string("Close"));
        zone.tuning = zObj.value("tuning", 0.0);
        zone.volume = zObj.value("volume", 0.0);
        zone.pan = zObj.value("pan", 0.0);
        zone.loopEnabled = zObj.value("loopEnabled", false);
        zone.loopStart = static_cast<long long>(zObj.value("loopStart", 0.0));
        zone.loopEnd = static_cast<long long>(zObj.value("loopEnd", 0.0));
        zone.loopCrossfade = static_cast<long long>(zObj.value("loopCrossfade", 0.0));
        zone.sampleStart = static_cast<long long>(zObj.value("sampleStart", 0.0));
        zone.sampleEnd = static_cast<long long>(zObj.value("sampleEnd", 0.0));
        zone.useLocalAmpEnv = zObj.value("useLocalAmpEnv", false);
        if (zone.useLocalAmpEnv && zObj.contains("ampEnv")) {
            zone.ampEnv = ADSR::fromJson(zObj["ampEnv"]);
        }
        return zone;
    }
};
