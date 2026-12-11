#pragma once

#include <nlohmann/json.hpp>
#include <string>

#include "common/Uuid.h"

struct ADSR {
    double attack = 0.0;
    double decay = 0.0;
    double sustain = 1.0;
    double release = 0.1;
    double attackCurve = 0.0;
    double decayCurve = 0.0;
    double releaseCurve = 0.0;

    [[nodiscard]] nlohmann::json toJson() const {
        return {
            {"attack", attack},
            {"decay", decay},
            {"sustain", sustain},
            {"release", release},
            {"attackCurve", attackCurve},
            {"decayCurve", decayCurve},
            {"releaseCurve", releaseCurve}
        };
    }

    [[nodiscard]] static ADSR fromJson(const nlohmann::json& obj) {
        ADSR e;
        if (!obj.is_object()) return e;
        e.attack = obj.value("attack", 0.0);
        e.decay = obj.value("decay", 0.0);
        e.sustain = obj.value("sustain", 1.0);
        e.release = obj.value("release", 0.1);
        e.attackCurve = obj.value("attackCurve", 0.0);
        e.decayCurve = obj.value("decayCurve", 0.0);
        e.releaseCurve = obj.value("releaseCurve", 0.0);
        return e;
    }
};

struct LFO {
    ds::Uuid id;
    std::string name = "LFO";
    std::string shape = "sine";
    double frequency = 1.0;
    double amount = 0.0;
    std::string scope = "global"; // "global" or "voice"
    double delayTime = 0.0;
    double phase = 0.0;
    bool enabled = true;

    LFO() : id(ds::Uuid::createUuid()) {}

    [[nodiscard]] nlohmann::json toJson() const {
        return {
            {"id", id.toString(false)},
            {"name", name},
            {"shape", shape},
            {"frequency", frequency},
            {"amount", amount},
            {"scope", scope},
            {"delayTime", delayTime},
            {"phase", phase},
            {"enabled", enabled}
        };
    }

    [[nodiscard]] static LFO fromJson(const nlohmann::json& obj) {
        LFO lfo;
        if (!obj.is_object()) return lfo;
        if (obj.contains("id") && obj["id"].is_string()) {
            const auto parsed = ds::Uuid::fromString(obj["id"].get<std::string>());
            if (!parsed.isNull()) lfo.id = parsed;
        }
        lfo.name = obj.value("name", std::string("LFO"));
        lfo.shape = obj.value("shape", std::string("sine"));
        lfo.frequency = obj.value("frequency", 1.0);
        lfo.amount = obj.value("amount", 0.0);
        lfo.scope = obj.value("scope", std::string("global"));
        lfo.delayTime = obj.value("delayTime", 0.0);
        lfo.phase = obj.value("phase", 0.0);
        lfo.enabled = obj.value("enabled", true);
        return lfo;
    }
};
