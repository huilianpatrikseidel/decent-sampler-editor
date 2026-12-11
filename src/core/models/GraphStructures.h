#pragma once

#include <nlohmann/json.hpp>
#include <string>

#include "common/Uuid.h"

struct Point2D {
    double x{0.0};
    double y{0.0};
    constexpr bool operator==(const Point2D&) const noexcept = default;
};

// Modulation / Send Edge Parameters attached to a Graph Connection
struct ModConnectionParams {
    std::string targetParam = "cutoff";
    double modAmount = 1.0;
    bool bipolar = false;
    std::string translation = "linear"; // "linear", "table", "fixed_value"
    std::string translationTable;
    double translationValue = 1.0;
    std::string modBehavior = "add";    // "add", "multiply", "set"
    double sendGain = 1.0;              // Linear send gain for parallel audio sends

    [[nodiscard]] nlohmann::json toJson() const {
        return {
            {"targetParam", targetParam},
            {"modAmount", modAmount},
            {"bipolar", bipolar},
            {"translation", translation},
            {"translationTable", translationTable},
            {"translationValue", translationValue},
            {"modBehavior", modBehavior},
            {"sendGain", sendGain}
        };
    }

    [[nodiscard]] static ModConnectionParams fromJson(const nlohmann::json& obj) {
        ModConnectionParams p;
        if (!obj.is_object()) return p;
        p.targetParam = obj.value("targetParam", std::string("cutoff"));
        p.modAmount = obj.value("modAmount", 1.0);
        p.bipolar = obj.value("bipolar", false);
        p.translation = obj.value("translation", std::string("linear"));
        p.translationTable = obj.value("translationTable", std::string{});
        p.translationValue = obj.value("translationValue", 1.0);
        p.modBehavior = obj.value("modBehavior", std::string("add"));
        p.sendGain = obj.value("sendGain", 1.0);
        return p;
    }
};

// Connections (Wires/Edges) for Node Graph
struct Connection {
    ds::Uuid sourceId;
    std::string sourcePort;
    ds::Uuid targetId;
    std::string targetPort;
    ModConnectionParams params;

    bool operator==(const Connection& other) const {
        return sourceId == other.sourceId && sourcePort == other.sourcePort &&
               targetId == other.targetId && targetPort == other.targetPort;
    }

    [[nodiscard]] nlohmann::json toJson() const {
        return {
            {"sourceId", sourceId.toString()},
            {"sourcePort", sourcePort},
            {"targetId", targetId.toString()},
            {"targetPort", targetPort},
            {"params", params.toJson()}
        };
    }

    [[nodiscard]] static Connection fromJson(const nlohmann::json& obj) {
        Connection c;
        if (!obj.is_object()) return c;
        c.sourceId = ds::Uuid::fromString(obj.value("sourceId", std::string{}));
        c.sourcePort = obj.value("sourcePort", std::string{});
        c.targetId = ds::Uuid::fromString(obj.value("targetId", std::string{}));
        c.targetPort = obj.value("targetPort", std::string{});
        if (obj.contains("params") && obj["params"].is_object()) {
            c.params = ModConnectionParams::fromJson(obj["params"]);
        }
        return c;
    }
};

// Port definitions for Node Graph
struct PortDefinition {
    std::string name;
    enum Direction { Input, Output } direction{Input};
    enum Type { Audio, Midi, Control } type{Audio};
    bool allowMultiInput = false;
};

// Mod Matrix Routing
struct ModRouting {
    ds::Uuid sourceId;
    std::string source;      // e.g. "LFO1", "Env2", "Velocity", "ModWheel"
    std::string destination; // e.g. "Pitch", "Volume", "Pan", "Cutoff"
    double amount = 0.0;     // -1.0 to 1.0
    bool bipolar = false;

    std::string translation = "linear"; // "linear", "table", "fixed_value"
    std::string translationTable;       // "0,33;0.5,1100;1.0,22000"
    double translationValue = 1.0;
    std::string modBehavior = "add";    // add, multiply, set

    [[nodiscard]] nlohmann::json toJson() const {
        return {
            {"sourceId", sourceId.toString()},
            {"source", source},
            {"destination", destination},
            {"amount", amount},
            {"bipolar", bipolar},
            {"translation", translation},
            {"translationTable", translationTable},
            {"translationValue", translationValue},
            {"modBehavior", modBehavior}
        };
    }

    [[nodiscard]] static ModRouting fromJson(const nlohmann::json& obj) {
        ModRouting r;
        if (!obj.is_object()) return r;
        if (obj.contains("sourceId") && obj["sourceId"].is_string()) {
            r.sourceId = ds::Uuid::fromString(obj["sourceId"].get<std::string>());
        }
        r.source = obj.value("source", std::string{});
        r.destination = obj.value("destination", std::string{});
        r.amount = obj.value("amount", 0.0);
        r.bipolar = obj.value("bipolar", false);
        r.translation = obj.value("translation", std::string("linear"));
        r.translationTable = obj.value("translationTable", std::string{});
        r.translationValue = obj.value("translationValue", 1.0);
        r.modBehavior = obj.value("modBehavior", std::string("add"));
        return r;
    }
};
