#pragma once

#include <nlohmann/json.hpp>
#include <string>
#include <vector>

#include "AudioNodeBase.h"

struct LfoNode : public Node {
    std::string shape = "sine"; // sine, square, saw, triangle, random
    double frequency = 1.0;
    double modAmount = 1.0;
    std::string scope = "global"; // "global" or "voice"
    double delayTime = 0.0;
    double phase = 0.0;

    void accept(INodeVisitor* v) const override { v->visit(this); }
    LfoNode() { type = "Lfo"; name = "LFO"; }

    [[nodiscard]] std::vector<PortDefinition> getPorts() const override {
        return {{"mod_out", PortDefinition::Output, PortDefinition::Control, false}};
    }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = Node::toJson();
        obj["shape"] = shape;
        obj["frequency"] = frequency;
        obj["modAmount"] = modAmount;
        obj["scope"] = scope;
        obj["delayTime"] = delayTime;
        obj["phase"] = phase;
        return obj;
    }

    void loadFromJson(const nlohmann::json& obj) override {
        Node::loadFromJson(obj);
        if (!obj.is_object()) return;
        shape = obj.value("shape", std::string("sine"));
        frequency = obj.value("frequency", 1.0);
        modAmount = obj.value("modAmount", 1.0);
        scope = obj.value("scope", std::string("global"));
        delayTime = obj.value("delayTime", 0.0);
        phase = obj.value("phase", 0.0);
    }
};

struct EnvelopeModNode : public Node {
    double attack = 0.01;
    double decay = 0.2;
    double sustain = 0.7;
    double release = 0.3;
    double attackCurve = 0.0;
    double decayCurve = 0.0;
    double releaseCurve = 0.0;
    std::string scope = "voice";

    void accept(INodeVisitor* v) const override { v->visit(this); }
    EnvelopeModNode() { type = "EnvelopeMod"; name = "Envelope"; }

    [[nodiscard]] std::vector<PortDefinition> getPorts() const override {
        return {
            {"midi_in", PortDefinition::Input, PortDefinition::Midi, true},
            {"mod_out", PortDefinition::Output, PortDefinition::Control, false}
        };
    }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = Node::toJson();
        obj["attack"] = attack;
        obj["decay"] = decay;
        obj["sustain"] = sustain;
        obj["release"] = release;
        obj["attackCurve"] = attackCurve;
        obj["decayCurve"] = decayCurve;
        obj["releaseCurve"] = releaseCurve;
        obj["scope"] = scope;
        return obj;
    }

    void loadFromJson(const nlohmann::json& obj) override {
        Node::loadFromJson(obj);
        if (!obj.is_object()) return;
        attack = obj.value("attack", 0.01);
        decay = obj.value("decay", 0.2);
        sustain = obj.value("sustain", 0.7);
        release = obj.value("release", 0.3);
        attackCurve = obj.value("attackCurve", 0.0);
        decayCurve = obj.value("decayCurve", 0.0);
        releaseCurve = obj.value("releaseCurve", 0.0);
        scope = obj.value("scope", std::string("voice"));
    }
};

struct MidiModNode : public Node {
    std::string sourceType = "cc"; // cc, velocity, keytrack, pitchbend, aftertouch
    int ccNumber = 1;

    void accept(INodeVisitor* v) const override { v->visit(this); }
    MidiModNode() { type = "MidiMod"; name = "MIDI CC 1"; }

    [[nodiscard]] std::vector<PortDefinition> getPorts() const override {
        return {{"mod_out", PortDefinition::Output, PortDefinition::Control, false}};
    }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = Node::toJson();
        obj["sourceType"] = sourceType;
        obj["ccNumber"] = ccNumber;
        return obj;
    }

    void loadFromJson(const nlohmann::json& obj) override {
        Node::loadFromJson(obj);
        if (!obj.is_object()) return;
        sourceType = obj.value("sourceType", std::string("cc"));
        ccNumber = obj.value("ccNumber", 1);
    }
};

struct MacroNode : public Node {
    double defaultValue = 0.5;
    double minValue = 0.0;
    double maxValue = 1.0;

    void accept(INodeVisitor* v) const override { v->visit(this); }
    MacroNode() { type = "Macro"; name = "Macro 1"; }

    [[nodiscard]] std::vector<PortDefinition> getPorts() const override {
        return {{"mod_out", PortDefinition::Output, PortDefinition::Control, false}};
    }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = Node::toJson();
        obj["defaultValue"] = defaultValue;
        obj["minValue"] = minValue;
        obj["maxValue"] = maxValue;
        return obj;
    }

    void loadFromJson(const nlohmann::json& obj) override {
        Node::loadFromJson(obj);
        if (!obj.is_object()) return;
        defaultValue = obj.value("defaultValue", 0.5);
        minValue = obj.value("minValue", 0.0);
        maxValue = obj.value("maxValue", 1.0);
    }
};

struct TagRuleNode : public Node {
    std::string tagName = "layer";
    int polyphony = 0; // 0 = unlimited
    std::string silencedByTags;
    std::string silencingMode = "fast";

    void accept(INodeVisitor* v) const override { v->visit(this); }
    TagRuleNode() { type = "TagRule"; name = "Tag Rule"; }

    [[nodiscard]] std::vector<PortDefinition> getPorts() const override {
        return {{"tag_out", PortDefinition::Output, PortDefinition::Control, false}};
    }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = Node::toJson();
        obj["tagName"] = tagName;
        obj["polyphony"] = polyphony;
        obj["silencedByTags"] = silencedByTags;
        obj["silencingMode"] = silencingMode;
        return obj;
    }

    void loadFromJson(const nlohmann::json& obj) override {
        Node::loadFromJson(obj);
        if (!obj.is_object()) return;
        tagName = obj.value("tagName", std::string("layer"));
        polyphony = obj.value("polyphony", 0);
        silencedByTags = obj.value("silencedByTags", std::string{});
        silencingMode = obj.value("silencingMode", std::string("fast"));
    }
};

struct NoteSequenceNode : public Node {
    int numSteps = 8;
    double stepLength = 0.25; // beats
    std::vector<int> notes = {0, 4, 7, 12, 7, 4, 0, -5};

    void accept(INodeVisitor* v) const override { v->visit(this); }
    NoteSequenceNode() { type = "NoteSequence"; name = "Note Sequence"; }

    [[nodiscard]] std::vector<PortDefinition> getPorts() const override {
        return {{"midi_out", PortDefinition::Output, PortDefinition::Midi, false}};
    }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = Node::toJson();
        obj["numSteps"] = numSteps;
        obj["stepLength"] = stepLength;
        obj["notes"] = notes;
        return obj;
    }

    void loadFromJson(const nlohmann::json& obj) override {
        Node::loadFromJson(obj);
        if (!obj.is_object()) return;
        numSteps = obj.value("numSteps", 8);
        stepLength = obj.value("stepLength", 0.25);
        if (obj.contains("notes") && obj["notes"].is_array()) {
            notes.clear();
            for (const auto& n : obj["notes"]) {
                if (n.is_number_integer()) notes.push_back(n.get<int>());
            }
            if (notes.empty()) notes = {0};
        }
    }
};
