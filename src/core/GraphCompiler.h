#pragma once

#include <string>
#include <unordered_map>
#include <vector>

#include "common/Uuid.h"
#include "core/CoreLibExport.h"
#include "core/models/AudioNodes.h"

class ProjectManager;

struct CompiledSend {
    ds::Uuid targetId;
    std::string targetName; // "MAIN_OUTPUT", "BUS_1".."BUS_16", "AUX_STEREO_OUTPUT_1".."AUX_STEREO_OUTPUT_8"
    double gainLinear = 1.0;
};

struct CompiledGroupRoute {
    const SampleGroup* group = nullptr;
    std::vector<const Node*> insertEffects;
    std::vector<CompiledSend> sends;
    ds::Uuid primaryBusId;
};

struct CompiledBusRoute {
    const BusNode* bus = nullptr;
    int slotIndex = 1; // 1..16
    double busVolumeLinear = 1.0;
    std::vector<const Node*> insertEffects;
    std::vector<CompiledSend> sends;
    ds::Uuid primaryTargetBusId;
};

struct CompiledModulation {
    ds::Uuid sourceNodeId;
    ds::Uuid targetNodeId;
    ModConnectionParams params;
};

struct CompiledGraph {
    ds::Uuid masterNodeId;
    const MasterOutputNode* masterNode = nullptr;
    bool hasAudioGraphConnections = false;
    std::vector<CompiledGroupRoute> groups;
    std::vector<CompiledBusRoute> buses;
    std::unordered_map<ds::Uuid, int> busSlotById;
    std::vector<const Node*> masterEffects;
    std::vector<CompiledModulation> modulations;
    std::vector<const AuxOutputNode*> auxOutputs;
    std::vector<const LfoNode*> lfoNodes;
    std::vector<const EnvelopeModNode*> envelopeNodes;
    std::vector<const MidiModNode*> midiModNodes;
    std::vector<const MacroNode*> macroNodes;
    std::vector<const TagRuleNode*> tagRules;
    std::vector<const NoteSequenceNode*> sequenceNodes;
    bool usesCompressor = false;
    bool usesWavetableOrAdvancedOsc = false;
    bool usesBuses = false;
    bool dagValid = true;
};

class CORELIB_EXPORT GraphCompiler {
public:
    [[nodiscard]] static CompiledGraph compile(const ProjectManager* pm);
};
