#pragma once

#include <nlohmann/json.hpp>
#include <string>
#include <vector>

#include "common/Uuid.h"

struct SequenceStep {
    double position = 0.0;
    double velocity = 1.0;
    int note = 60;
    double length = 1.0;
    double gate = 0.85;
    double probability = 1.0;
    int lane = 0;

    [[nodiscard]] nlohmann::json toJson() const {
        return {
            {"position", position},
            {"velocity", velocity},
            {"note", note},
            {"length", length},
            {"gate", gate},
            {"probability", probability},
            {"lane", lane}
        };
    }

    [[nodiscard]] static SequenceStep fromJson(const nlohmann::json& obj) {
        SequenceStep s;
        if (!obj.is_object()) return s;
        s.position = obj.value("position", 0.0);
        s.velocity = obj.value("velocity", 1.0);
        s.note = obj.value("note", 60);
        s.length = obj.value("length", 1.0);
        s.gate = obj.value("gate", 0.85);
        s.probability = obj.value("probability", 1.0);
        s.lane = obj.value("lane", 0);
        return s;
    }
};

struct NoteSequence {
    ds::Uuid id;
    std::string name = "arp";
    int length = 4;
    double rate = 1.0;
    int timeSignatureNumerator = 4;
    int timeSignatureDenominator = 4;
    int stepsCount = 16;
    double swing = 0.0;
    std::string direction = "Forward";
    std::vector<int> laneNotes = {72, 67, 64, 60};
    std::vector<std::string> laneTargets = {"", "", "", ""};
    std::vector<bool> laneMuted = {false, false, false, false};
    std::vector<bool> laneSoloed = {false, false, false, false};
    std::vector<SequenceStep> steps;

    NoteSequence() : id(ds::Uuid::createUuid()) {}

    [[nodiscard]] nlohmann::json toJson() const {
        nlohmann::json stepsArr = nlohmann::json::array();
        for (const auto& step : steps) {
            stepsArr.push_back(step.toJson());
        }
        return {
            {"id", id.toString()},
            {"name", name},
            {"length", length},
            {"rate", rate},
            {"tsNum", timeSignatureNumerator},
            {"tsDen", timeSignatureDenominator},
            {"stepsCount", stepsCount},
            {"swing", swing},
            {"direction", direction},
            {"laneNotes", laneNotes},
            {"laneTargets", laneTargets},
            {"laneMuted", laneMuted},
            {"laneSoloed", laneSoloed},
            {"steps", std::move(stepsArr)}
        };
    }

    [[nodiscard]] static NoteSequence fromJson(const nlohmann::json& obj) {
        NoteSequence s;
        if (!obj.is_object()) return s;
        if (obj.contains("id") && obj["id"].is_string()) {
            const auto parsed = ds::Uuid::fromString(obj["id"].get<std::string>());
            if (!parsed.isNull()) s.id = parsed;
        }
        s.name = obj.value("name", std::string("arp"));
        s.length = obj.value("length", 4);
        s.rate = obj.value("rate", 1.0);
        s.timeSignatureNumerator = obj.value("tsNum", 4);
        s.timeSignatureDenominator = obj.value("tsDen", 4);
        s.stepsCount = obj.value("stepsCount", 16);
        s.swing = obj.value("swing", 0.0);
        s.direction = obj.value("direction", std::string("Forward"));
        if (obj.contains("laneNotes") && obj["laneNotes"].is_array()) {
            s.laneNotes.clear();
            for (const auto& n : obj["laneNotes"]) if (n.is_number_integer()) s.laneNotes.push_back(n.get<int>());
        }
        if (obj.contains("laneTargets") && obj["laneTargets"].is_array()) {
            s.laneTargets.clear();
            for (const auto& t : obj["laneTargets"]) if (t.is_string()) s.laneTargets.push_back(t.get<std::string>());
        }
        if (obj.contains("laneMuted") && obj["laneMuted"].is_array()) {
            s.laneMuted.clear();
            for (const auto& m : obj["laneMuted"]) if (m.is_boolean()) s.laneMuted.push_back(m.get<bool>());
        }
        if (obj.contains("laneSoloed") && obj["laneSoloed"].is_array()) {
            s.laneSoloed.clear();
            for (const auto& m : obj["laneSoloed"]) if (m.is_boolean()) s.laneSoloed.push_back(m.get<bool>());
        }

        if (obj.contains("steps") && obj["steps"].is_array()) {
            for (const auto& item : obj["steps"]) {
                s.steps.push_back(SequenceStep::fromJson(item));
            }
        }
        return s;
    }
};
