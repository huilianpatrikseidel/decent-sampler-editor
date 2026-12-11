#include "DsEffectBuilder.h"

#include "common/Utf8.h"
#include "../../core/GraphCompiler.h"
#include "../../core/INodeVisitor.h"
#include "../../export/BundleExporter.h"

namespace {

int emittedEffectCount(const Node* n) {
    if (!n || n->bypassed) return 0;
    if (n->type == "Equalizer") {
        return static_cast<int>(static_cast<const EqualizerNode*>(n)->bands.size());
    }
    return 1;
}

} // namespace

int DsEffectBuilder::getEffectPosition(const ProjectManager* pm, const Node* effectNode) {
    if (!pm || !effectNode) return -1;
    const CompiledGraph compiled = GraphCompiler::compile(pm);
    int pos = 0;
    for (const Node* n : compiled.masterEffects) {
        if (!n) continue;
        if (n->id == effectNode->id) {
            return n->bypassed ? -1 : pos;
        }
        pos += emittedEffectCount(n);
    }
    return -1;
}

void DsEffectBuilder::buildSingleEffect(DsNode* parent, const Node* node, bool isBundle) {
    if (!parent || !node) return;

    class SingleEffectVisitor : public INodeVisitor {
        DsNode* parent;
        bool isBundle;
    public:
        SingleEffectVisitor(DsNode* p, bool b) : parent(p), isBundle(b) {}

        void visit(const SampleGroup*) override {}
        void visit(const BusNode*) override {}

        void visit(const DelayNode* d) override {
            if (d->bypassed) return;
            DsNode* effectNode = parent->addChild("effect");
            if (!d->tags.empty()) effectNode->setAttribute("tags", d->tags);
            effectNode->setAttribute("type", "delay");
            effectNode->setAttribute("delayTime", d->time);
            effectNode->setAttribute("feedback", d->feedback);
            effectNode->setAttribute("wetLevel", d->wetLevel);
            effectNode->setAttribute("stereoOffset", d->stereoOffset);
        }

        void visit(const ReverbNode* r) override {
            if (r->bypassed) return;
            DsNode* effectNode = parent->addChild("effect");
            if (!r->tags.empty()) effectNode->setAttribute("tags", r->tags);
            if (!r->irPath.empty()) {
                effectNode->setAttribute("type", "convolution");
                const std::string irExport = isBundle
                    ? BundleExporter::getSafeExportName(r->irPath, false)
                    : r->irPath;
                effectNode->setAttribute("irFile", irExport);
                effectNode->setAttribute("mix", r->wetLevel);
            } else {
                effectNode->setAttribute("type", "reverb");
                effectNode->setAttribute("roomSize", r->size);
                effectNode->setAttribute("damping", r->damp);
                effectNode->setAttribute("wetLevel", r->wetLevel);
            }
        }

        void visit(const FilterNode* filter) override {
            if (filter->bypassed) return;
            DsNode* fx = parent->addChild("effect");
            if (!filter->tags.empty()) fx->setAttribute("tags", filter->tags);
            fx->setAttribute("type", ds::toLowerAscii(filter->filterType));
            fx->setAttribute("frequency", filter->cutoff);
            fx->setAttribute("resonance", filter->resonance);
        }

        void visit(const ChorusNode* chorus) override {
            if (chorus->bypassed) return;
            DsNode* fx = parent->addChild("effect");
            if (!chorus->tags.empty()) fx->setAttribute("tags", chorus->tags);
            fx->setAttribute("type", "chorus");
            fx->setAttribute("modRate", chorus->rate);
            fx->setAttribute("modDepth", chorus->depth);
            fx->setAttribute("mix", chorus->mix);
        }

        void visit(const CompressorNode* comp) override {
            if (comp->bypassed) return;
            DsNode* fx = parent->addChild("effect");
            if (!comp->tags.empty()) fx->setAttribute("tags", comp->tags);
            fx->setAttribute("type", "compressor");
            fx->setAttribute("threshold", comp->threshold);
            fx->setAttribute("ratio", comp->ratio);
            fx->setAttribute("attack", comp->attack);
            fx->setAttribute("release", comp->release);
            fx->setAttribute("inputGain", comp->inputGain);
            fx->setAttribute("outputGain", comp->outputGain);
            fx->setAttribute("autoBypass", comp->autoBypass ? "true" : "false");
        }

        void visit(const GainNode* g) override {
            if (g->bypassed) return;
            DsNode* fx = parent->addChild("effect");
            if (!g->tags.empty()) fx->setAttribute("tags", g->tags);
            fx->setAttribute("type", "gain");
            fx->setAttribute("levelUnit", g->levelUnit);
            fx->setAttribute("level", g->level);
        }

        void visit(const PhaserNode* p) override {
            if (p->bypassed) return;
            DsNode* fx = parent->addChild("effect");
            if (!p->tags.empty()) fx->setAttribute("tags", p->tags);
            fx->setAttribute("type", "phaser");
            fx->setAttribute("mix", p->mix);
            fx->setAttribute("modDepth", p->modDepth);
            fx->setAttribute("modRate", p->modRate);
            fx->setAttribute("centerFrequency", p->centerFrequency);
            fx->setAttribute("feedback", p->feedback);
        }

        void visit(const PitchShifterNode* p) override {
            if (p->bypassed) return;
            DsNode* fx = parent->addChild("effect");
            if (!p->tags.empty()) fx->setAttribute("tags", p->tags);
            fx->setAttribute("type", "pitch_shift");
            fx->setAttribute("pitchShift", p->pitchShift);
            fx->setAttribute("mix", p->mix);
        }

        void visit(const WaveFolderNode* w) override {
            if (w->bypassed) return;
            DsNode* fx = parent->addChild("effect");
            if (!w->tags.empty()) fx->setAttribute("tags", w->tags);
            fx->setAttribute("type", "wave_folder");
            fx->setAttribute("drive", w->drive);
            fx->setAttribute("threshold", w->threshold);
        }

        void visit(const WaveShaperNode* w) override {
            if (w->bypassed) return;
            DsNode* fx = parent->addChild("effect");
            if (!w->tags.empty()) fx->setAttribute("tags", w->tags);
            fx->setAttribute("type", "wave_shaper");
            fx->setAttribute("drive", w->drive);
            fx->setAttribute("driveBoost", w->driveBoost);
            fx->setAttribute("outputLevel", w->outputLevel);
            fx->setAttribute("highQuality", w->highQuality ? "true" : "false");
        }

        void visit(const StereoSimulatorNode* s) override {
            if (s->bypassed) return;
            DsNode* fx = parent->addChild("effect");
            if (!s->tags.empty()) fx->setAttribute("tags", s->tags);
            fx->setAttribute("type", "stereo_simulator");
            fx->setAttribute("algorithm", s->algorithm);
            fx->setAttribute("width", s->width);
            fx->setAttribute("delayTime", s->delayTime);
            fx->setAttribute("modRate", s->modRate);
            fx->setAttribute("modDepth", s->modDepth);
        }

        void visit(const BitCrusherNode* b) override {
            if (b->bypassed) return;
            DsNode* fx = parent->addChild("effect");
            if (!b->tags.empty()) fx->setAttribute("tags", b->tags);
            fx->setAttribute("type", "bit_crusher");
            fx->setAttribute("bitDepth", b->bitDepth);
            fx->setAttribute("sampleRateReduction", b->sampleRateReduction);
            fx->setAttribute("mix", b->mix);
        }

        void visit(const EqualizerNode* eq) override {
            if (eq->bypassed) return;
            for (const auto& band : eq->bands) {
                DsNode* fx = parent->addChild("effect");
                if (!eq->tags.empty()) fx->setAttribute("tags", eq->tags);
                fx->setAttribute("type", ds::toLowerAscii(band.type));
                fx->setAttribute("frequency", band.freq);
                if (band.type == "Peak" || band.type == "LowShelf" || band.type == "HighShelf") {
                    fx->setAttribute("gain", band.gain);
                }
                fx->setAttribute("resonance", band.q);
            }
        }
    };

    SingleEffectVisitor visitor(parent, isBundle);
    node->accept(&visitor);
}

void DsEffectBuilder::buildEffects(DsNode* rootEffects, const ProjectManager* pm, bool isBundle,
                                   const std::vector<const Node*>* compiledMasterFx) {
    if (compiledMasterFx) {
        for (const Node* n : *compiledMasterFx) {
            buildSingleEffect(rootEffects, n, isBundle);
        }
        return;
    }
    const CompiledGraph compiled = GraphCompiler::compile(pm);
    for (const Node* n : compiled.masterEffects) {
        buildSingleEffect(rootEffects, n, isBundle);
    }
}
