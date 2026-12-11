#pragma once

#include <nlohmann/json.hpp>
#include <vector>

#include "common/Uuid.h"
#include "AudioNodeBase.h"

struct BusNode : public Node {
    double volume = 0.0;
    std::vector<ds::Uuid> insertEffects;
    ds::Uuid outputBusId; // Null means straight to master
    std::string auxOutputTarget; // Optional MAIN_OUTPUT / AUX_STEREO_OUTPUT_1..8
    int busIndex = 0;

    void accept(INodeVisitor* v) const override { v->visit(this); }
    BusNode() { type = "Bus"; }

    [[nodiscard]] std::vector<PortDefinition> getPorts() const override {
        return {
            {"audio_in", PortDefinition::Input, PortDefinition::Audio, true},
            {"mod_in", PortDefinition::Input, PortDefinition::Control, true},
            {"audio_out", PortDefinition::Output, PortDefinition::Audio, false},
            {"send_out", PortDefinition::Output, PortDefinition::Audio, false}
        };
    }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = Node::toJson();
        obj["volume"] = volume;
        nlohmann::json effectsArray = nlohmann::json::array();
        for (const auto& fx : insertEffects) {
            effectsArray.push_back(fx.toString());
        }
        obj["insertEffects"] = std::move(effectsArray);
        obj["outputBusId"] = outputBusId.toString(false);
        obj["auxOutputTarget"] = auxOutputTarget;
        obj["busIndex"] = busIndex;
        return obj;
    }

    void loadFromJson(const nlohmann::json& obj) override {
        Node::loadFromJson(obj);
        if (!obj.is_object()) return;
        volume = obj.value("volume", 0.0);
        if (obj.contains("outputBusId") && obj["outputBusId"].is_string()) {
            outputBusId = ds::Uuid::fromString(obj["outputBusId"].get<std::string>());
        }
        auxOutputTarget = obj.value("auxOutputTarget", std::string{});
        busIndex = obj.value("busIndex", 0);
        insertEffects.clear();
        if (obj.contains("insertEffects") && obj["insertEffects"].is_array()) {
            for (const auto& item : obj["insertEffects"]) {
                if (item.is_string()) {
                    const auto u = ds::Uuid::fromString(item.get<std::string>());
                    if (!u.isNull()) insertEffects.push_back(u);
                }
            }
        }
    }
};
