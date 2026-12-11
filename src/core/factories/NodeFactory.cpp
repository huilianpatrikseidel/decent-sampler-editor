#include "NodeFactory.h"

std::unique_ptr<Node> NodeFactory::createByType(const std::string& type) {
    if (type == "SampleGroup")     return std::make_unique<SampleGroup>();
    if (type == "Bus")             return std::make_unique<BusNode>();
    if (type == "Delay")           return std::make_unique<DelayNode>();
    if (type == "Reverb")          return std::make_unique<ReverbNode>();
    if (type == "Filter")          return std::make_unique<FilterNode>();
    if (type == "Chorus")          return std::make_unique<ChorusNode>();
    if (type == "Compressor")      return std::make_unique<CompressorNode>();
    if (type == "Gain")            return std::make_unique<GainNode>();
    if (type == "Phaser")          return std::make_unique<PhaserNode>();
    if (type == "PitchShifter")    return std::make_unique<PitchShifterNode>();
    if (type == "WaveFolder")      return std::make_unique<WaveFolderNode>();
    if (type == "WaveShaper")      return std::make_unique<WaveShaperNode>();
    if (type == "StereoSimulator") return std::make_unique<StereoSimulatorNode>();
    if (type == "BitCrusher")      return std::make_unique<BitCrusherNode>();
    if (type == "Equalizer")       return std::make_unique<EqualizerNode>();
    if (type == "MasterOutput")    return std::make_unique<MasterOutputNode>();
    if (type == "AuxOutput")       return std::make_unique<AuxOutputNode>();
    if (type == "Subgraph")        return std::make_unique<SubgraphNode>();
    if (type == "Lfo")             return std::make_unique<LfoNode>();
    if (type == "EnvelopeMod")     return std::make_unique<EnvelopeModNode>();
    if (type == "MidiMod")         return std::make_unique<MidiModNode>();
    if (type == "Macro")           return std::make_unique<MacroNode>();
    if (type == "TagRule")         return std::make_unique<TagRuleNode>();
    if (type == "NoteSequence")    return std::make_unique<NoteSequenceNode>();
    return nullptr;
}

std::unique_ptr<Node> NodeFactory::fromJson(const nlohmann::json& nodeObj) {
    if (!nodeObj.is_object()) return nullptr;
    const std::string type = nodeObj.value("type", std::string{});
    auto node = createByType(type);
    if (node) {
        node->loadFromJson(nodeObj);
    }
    return node;
}
