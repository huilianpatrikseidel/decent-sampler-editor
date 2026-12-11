#pragma once

#include <nlohmann/json.hpp>
#include <vector>

#include "AudioNodeBase.h"

struct MasterOutputNode : public Node {
    double masterVolume = 0.0; // dB (-60..+12)
    double masterPan = 0.0;    // -100..+100

    void accept(INodeVisitor* v) const override { v->visit(this); }
    MasterOutputNode() {
        type = "MasterOutput";
        name = "Master Output";
        deletable = false;
    }

    [[nodiscard]] std::vector<PortDefinition> getPorts() const override {
        return {
            {"audio_in", PortDefinition::Input, PortDefinition::Audio, true},
            {"mod_in", PortDefinition::Input, PortDefinition::Control, true}
        };
    }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = Node::toJson();
        obj["masterVolume"] = masterVolume;
        obj["masterPan"] = masterPan;
        return obj;
    }

    void loadFromJson(const nlohmann::json& obj) override {
        Node::loadFromJson(obj);
        deletable = false; // Always enforce non-deletable on MasterOutput
        if (!obj.is_object()) return;
        masterVolume = obj.value("masterVolume", 0.0);
        masterPan = obj.value("masterPan", 0.0);
    }
};

struct AuxOutputNode : public Node {
    int outputIndex = 1; // Maps to AUX_STEREO_OUTPUT_1..8
    double volume = 0.0; // dB

    void accept(INodeVisitor* v) const override { v->visit(this); }
    AuxOutputNode() {
        type = "AuxOutput";
        name = "Aux Out 1";
    }

    [[nodiscard]] std::vector<PortDefinition> getPorts() const override {
        return {
            {"audio_in", PortDefinition::Input, PortDefinition::Audio, true}
        };
    }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = Node::toJson();
        obj["outputIndex"] = outputIndex;
        obj["volume"] = volume;
        return obj;
    }

    void loadFromJson(const nlohmann::json& obj) override {
        Node::loadFromJson(obj);
        if (!obj.is_object()) return;
        outputIndex = std::clamp(obj.value("outputIndex", 1), 1, 8);
        volume = obj.value("volume", 0.0);
    }
};
