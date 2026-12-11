#pragma once

#include <cstdint>
#include <nlohmann/json.hpp>
#include <string>
#include <string_view>
#include <vector>

#include "AudioNodeBase.h"

enum class SubgraphKind : uint8_t {
    Generic = 0,
    SynthRack,
    MultiBandEq,
    FxRack
};

[[nodiscard]] inline std::string subgraphKindToString(SubgraphKind k) {
    switch (k) {
        case SubgraphKind::SynthRack:   return "SynthRack";
        case SubgraphKind::MultiBandEq: return "MultiBandEq";
        case SubgraphKind::FxRack:      return "FxRack";
        default:                        return "Generic";
    }
}

[[nodiscard]] inline SubgraphKind subgraphKindFromString(std::string_view s) {
    if (s == "SynthRack")   return SubgraphKind::SynthRack;
    if (s == "MultiBandEq") return SubgraphKind::MultiBandEq;
    if (s == "FxRack")      return SubgraphKind::FxRack;
    return SubgraphKind::Generic;
}

struct SubgraphNode : public Node {
    static constexpr const char* kInnerAudioInPort  = "sub_audio_in";
    static constexpr const char* kInnerMidiInPort   = "sub_midi_in";
    static constexpr const char* kInnerModInPort    = "sub_mod_in";
    static constexpr const char* kInnerAudioOutPort = "sub_audio_out";

    SubgraphKind kind = SubgraphKind::Generic;
    std::string accentTag = "SUBGRAPH";

    void accept(INodeVisitor* v) const override { v->visit(this); }
    SubgraphNode() {
        type = "Subgraph";
        name = "Subgraph";
    }

    [[nodiscard]] static bool isInnerBoundaryPort(std::string_view portName) noexcept {
        return portName == kInnerAudioInPort || portName == kInnerMidiInPort ||
               portName == kInnerModInPort || portName == kInnerAudioOutPort;
    }

    [[nodiscard]] std::vector<PortDefinition> getPorts() const override {
        return {
            // Outer ports (visible at parent scope)
            {"midi_in", PortDefinition::Input, PortDefinition::Midi, true},
            {"audio_in", PortDefinition::Input, PortDefinition::Audio, true},
            {"mod_in", PortDefinition::Input, PortDefinition::Control, true},
            {"audio_out", PortDefinition::Output, PortDefinition::Audio, false},
            // Inner boundary ports (used when inside this Subgraph scope)
            {kInnerAudioInPort, PortDefinition::Output, PortDefinition::Audio, false},
            {kInnerMidiInPort, PortDefinition::Output, PortDefinition::Midi, false},
            {kInnerModInPort, PortDefinition::Output, PortDefinition::Control, false},
            {kInnerAudioOutPort, PortDefinition::Input, PortDefinition::Audio, true}
        };
    }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = Node::toJson();
        obj["kind"] = subgraphKindToString(kind);
        obj["accentTag"] = accentTag;
        return obj;
    }

    void loadFromJson(const nlohmann::json& obj) override {
        Node::loadFromJson(obj);
        if (!obj.is_object()) return;
        kind = subgraphKindFromString(obj.value("kind", std::string("Generic")));
        accentTag = obj.value("accentTag", std::string("SUBGRAPH"));
    }
};
