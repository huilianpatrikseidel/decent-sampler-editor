#pragma once

struct SampleGroup;
struct BusNode;
struct DelayNode;
struct ReverbNode;
struct FilterNode;
struct ChorusNode;
struct CompressorNode;
struct GainNode;
struct PhaserNode;
struct PitchShifterNode;
struct WaveFolderNode;
struct WaveShaperNode;
struct StereoSimulatorNode;
struct BitCrusherNode;
struct EqualizerNode;
struct MasterOutputNode;
struct AuxOutputNode;
struct SubgraphNode;
struct LfoNode;
struct EnvelopeModNode;
struct MidiModNode;
struct MacroNode;
struct TagRuleNode;
struct NoteSequenceNode;

class INodeVisitor {
public:
    virtual ~INodeVisitor() = default;
    virtual void visit(const SampleGroup* sg) = 0;
    virtual void visit(const BusNode* bus) = 0;
    virtual void visit(const DelayNode* delay) = 0;
    virtual void visit(const ReverbNode* reverb) = 0;
    virtual void visit(const FilterNode* filter) = 0;
    virtual void visit(const ChorusNode* chorus) = 0;
    virtual void visit(const CompressorNode* /*comp*/) {}
    virtual void visit(const GainNode* gain) = 0;
    virtual void visit(const PhaserNode* phaser) = 0;
    virtual void visit(const PitchShifterNode* pitch) = 0;
    virtual void visit(const WaveFolderNode* folder) = 0;
    virtual void visit(const WaveShaperNode* shaper) = 0;
    virtual void visit(const StereoSimulatorNode* stereo) = 0;
    virtual void visit(const BitCrusherNode* bit) = 0;
    virtual void visit(const EqualizerNode* eq) = 0;
    virtual void visit(const MasterOutputNode* /*master*/) {}
    virtual void visit(const AuxOutputNode* /*aux*/) {}
    virtual void visit(const SubgraphNode* /*subgraph*/) {}
    virtual void visit(const LfoNode* /*lfo*/) {}
    virtual void visit(const EnvelopeModNode* /*env*/) {}
    virtual void visit(const MidiModNode* /*midi*/) {}
    virtual void visit(const MacroNode* /*macro*/) {}
    virtual void visit(const TagRuleNode* /*tagRule*/) {}
    virtual void visit(const NoteSequenceNode* /*seq*/) {}
};
