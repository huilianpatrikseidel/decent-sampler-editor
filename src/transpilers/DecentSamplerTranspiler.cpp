#include "DecentSamplerTranspiler.h"

#include <algorithm>
#include <unordered_map>

#include "common/Utf8.h"
#include "core/GraphCompiler.h"
#include "ds/DsEffectBuilder.h"
#include "ds/DsGroupBuilder.h"
#include "ds/DsUiBuilder.h"

namespace {

int findCompiledMasterFxPos(const CompiledGraph& compiled, const ds::Uuid& fxId) {
    int pos = 0;
    for (const Node* n : compiled.masterEffects) {
        if (!n || n->bypassed) continue;
        if (n->id == fxId) return pos;
        if (n->type == "Equalizer") {
            pos += static_cast<int>(static_cast<const EqualizerNode*>(n)->bands.size());
        } else {
            ++pos;
        }
    }
    return -1;
}

void emitEdgeBinding(DsNode* modParent, const CompiledGraph& compiled,
                     const ProjectManager* pm, const CompiledModulation& mod) {
    const Node* tgt = pm ? pm->getNode(mod.targetNodeId) : nullptr;
    if (!tgt) return;
    DsNode* bind = modParent->addChild("binding");
    bind->setAttribute("type", "amp");
    if (tgt->type == "SampleGroup") {
        bind->setAttribute("level", "group");
        int gIdx = 0;
        for (size_t gi = 0; gi < compiled.groups.size(); ++gi) {
            if (compiled.groups[gi].group && compiled.groups[gi].group->id == tgt->id) {
                gIdx = static_cast<int>(gi);
                break;
            }
        }
        bind->setAttribute("groupIndex", gIdx);
    } else if (const int fxPos = findCompiledMasterFxPos(compiled, tgt->id); fxPos >= 0) {
        bind->setAttribute("type", "effect");
        bind->setAttribute("level", "instrument");
        bind->setAttribute("position", fxPos);
    } else {
        bind->setAttribute("level", "instrument");
    }
    bind->setAttribute("parameter", ds::toUpperAscii(mod.params.targetParam));
    bind->setAttribute("translation", mod.params.translation);
    if (mod.params.translation == "linear") {
        bind->setAttribute("translationOutputMin", mod.params.bipolar ? -mod.params.modAmount : 0.0);
        bind->setAttribute("translationOutputMax", mod.params.modAmount);
    } else if (mod.params.translation == "table") {
        bind->setAttribute("translationTable", mod.params.translationTable);
    } else if (mod.params.translation == "fixed_value") {
        bind->setAttribute("translationValue", mod.params.translationValue);
    }
    if (mod.params.modBehavior != "add") {
        bind->setAttribute("modBehavior", mod.params.modBehavior);
    }
}

} // namespace

std::string DecentSamplerTranspiler::generate(const ProjectManager* pm,
                                              bool isBundle,
                                              const std::string& /*sampleDirPrefix*/,
                                              const std::string& bgImageName) {
    auto* audio = pm->getAudioState();
    const CompiledGraph compiled = GraphCompiler::compile(pm);

    DsDocument doc;
    if (compiled.usesCompressor) {
        doc.setAttribute("minVersion", "1.43.3");
    } else if (compiled.usesWavetableOrAdvancedOsc) {
        doc.setAttribute("minVersion", "1.15.0");
    } else if (compiled.usesBuses) {
        doc.setAttribute("minVersion", "1.12.0");
    } else {
        doc.setAttribute("minVersion", "1.10.0");
    }

    DsNode* uiNode = doc.addChild("ui");
    DsUiBuilder::buildUi(uiNode, pm, bgImageName, isBundle);

    // Official Decent Sampler Spec Section 1.8: <tags> lives directly under <DecentSampler>
    if (!audio->getTagPolyphony().empty() || !compiled.tagRules.empty()) {
        DsNode* tagsNode = doc.addChild("tags");
        for (const auto& [tagName, poly] : audio->getTagPolyphony()) {
            DsNode* t = tagsNode->addChild("tag");
            t->setAttribute("name", tagName);
            t->setAttribute("polyphony", poly);
        }
        for (const TagRuleNode* rule : compiled.tagRules) {
            if (!rule || rule->bypassed) continue;
            DsNode* t = tagsNode->addChild("tag");
            t->setAttribute("name", rule->tagName);
            if (rule->polyphony > 0) t->setAttribute("polyphony", rule->polyphony);
            if (!rule->silencedByTags.empty()) {
                t->setAttribute("silencedByTags", rule->silencedByTags);
                t->setAttribute("silencingMode", rule->silencingMode);
            }
        }
    }

    DsNode* groupsNode = doc.addChild("groups");
    if (audio->getGlobalVolume() != 0.0) {
        groupsNode->setAttribute("volume", ds::formatNumberCompact(audio->getGlobalVolume(), 4) + "dB");
    }
    if (audio->getGlobalPan() != 0.0) groupsNode->setAttribute("pan", audio->getGlobalPan());
    if (audio->getGlobalTuning() != 0.0) groupsNode->setAttribute("tuning", audio->getGlobalTuning());

    DsGroupBuilder::buildGroups(groupsNode, pm, isBundle, compiled.busSlotById, &compiled);

    // Native <buses> (Decent Sampler 1.12.0+, up to 16 independent buses, linear busVolume 0.0..1.0+)
    if (!compiled.buses.empty()) {
        DsNode* busesNode = doc.addChild("buses");
        for (const CompiledBusRoute& br : compiled.buses) {
            const BusNode* bus = br.bus;
            if (!bus) continue;
            DsNode* busEl = busesNode->addChild("bus");
            busEl->setAttribute("busVolume", ds::formatNumberCompact(br.busVolumeLinear, 4));
            if (!bus->name.empty()) busEl->setAttribute("name", bus->name);

            const int numSends = std::min(static_cast<int>(br.sends.size()), 8);
            for (int si = 0; si < numSends; ++si) {
                const auto& send = br.sends[static_cast<size_t>(si)];
                const std::string idx = std::to_string(si + 1);
                busEl->setAttribute("output" + idx + "Target", send.targetName);
                busEl->setAttribute("output" + idx + "Volume", send.gainLinear);
            }

            if (!br.insertEffects.empty()) {
                DsNode* busFx = busEl->addChild("effects");
                for (const Node* fx : br.insertEffects) {
                    DsEffectBuilder::buildSingleEffect(busFx, fx, isBundle);
                }
            }
        }
    }

    if (!audio->getMidiBindings().empty()) {
        DsNode* midiNode = doc.addChild("midi");
        for (const auto& mb : audio->getMidiBindings()) {
            DsNode* ccNode = midiNode->addChild("cc");
            ccNode->setAttribute("number", mb.ccNumber);
            DsNode* bindingNode = ccNode->addChild("binding");
            bindingNode->setAttribute("type", mb.type);
            if (mb.type == "effect") bindingNode->setAttribute("position", mb.position);
            bindingNode->setAttribute("parameter", mb.parameter);
            bindingNode->setAttribute("translation", mb.translation);
            if (mb.translation == "linear") {
                bindingNode->setAttribute("translationOutputMin", mb.outputMin);
                bindingNode->setAttribute("translationOutputMax", mb.outputMax);
            }
        }
    }

    if (!audio->getNoteSequences().empty() || !compiled.sequenceNodes.empty()) {
        DsNode* nsNode = doc.addChild("noteSequences");
        for (const auto& seq : audio->getNoteSequences()) {
            DsNode* seqNode = nsNode->addChild("sequence");
            seqNode->setAttribute("name", seq.name);
            seqNode->setAttribute("length", seq.length);
            seqNode->setAttribute("rate", seq.rate);

            for (const auto& step : seq.steps) {
                DsNode* stepNode = seqNode->addChild("note");
                stepNode->setAttribute("position", step.position);
                stepNode->setAttribute("velocity", step.velocity);
                stepNode->setAttribute("note", step.note);
                stepNode->setAttribute("length", step.length);
            }
        }
        for (const NoteSequenceNode* seq : compiled.sequenceNodes) {
            if (!seq || seq->bypassed) continue;
            DsNode* seqNode = nsNode->addChild("sequence");
            seqNode->setAttribute("name", seq->name);
            seqNode->setAttribute("length", static_cast<double>(seq->numSteps) * seq->stepLength);
            seqNode->setAttribute("rate", seq->stepLength);
            for (int si = 0; si < static_cast<int>(seq->notes.size()) && si < seq->numSteps; ++si) {
                DsNode* stepNode = seqNode->addChild("note");
                stepNode->setAttribute("position", static_cast<double>(si) * seq->stepLength);
                stepNode->setAttribute("velocity", 100);
                stepNode->setAttribute("note", seq->notes[static_cast<size_t>(si)]);
                stepNode->setAttribute("length", seq->stepLength);
            }
        }
    }

    DsNode* effectsNode = doc.addChild("effects");
    DsEffectBuilder::buildEffects(effectsNode, pm, isBundle, &compiled.masterEffects);

    DsNode* modulatorsNode = doc.addChild("modulators");

    auto emitModBinding = [&compiled](DsNode* modParent, const ds::Uuid& groupId, const ModRouting& r) {
        DsNode* bind = modParent->addChild("binding");
        bind->setAttribute("type", "amp");
        bind->setAttribute("level", "group");
        int gIdx = 0;
        for (size_t gi = 0; gi < compiled.groups.size(); ++gi) {
            if (compiled.groups[gi].group && compiled.groups[gi].group->id == groupId) {
                gIdx = static_cast<int>(gi);
                break;
            }
        }
        bind->setAttribute("groupIndex", gIdx);
        const std::string dest = (r.destination == "Pitch") ? "PITCH"
            : (r.destination == "Volume") ? "VOLUME"
            : (r.destination == "Pan") ? "PAN"
            : ds::toUpperAscii(r.destination);
        bind->setAttribute("parameter", dest);
        bind->setAttribute("translation", r.translation);
        if (r.translation == "linear") {
            bind->setAttribute("translationOutputMin", 0.0);
            bind->setAttribute("translationOutputMax", r.amount);
        } else if (r.translation == "table") {
            bind->setAttribute("translationTable", r.translationTable);
        } else if (r.translation == "fixed_value") {
            bind->setAttribute("translationValue", r.translationValue);
        }
        if (r.modBehavior != "add") bind->setAttribute("modBehavior", r.modBehavior);
    };

    for (const auto& lfo : audio->getGlobalLfos()) {
        DsNode* lfoNode = modulatorsNode->addChild("lfo");
        lfoNode->setAttribute("name", lfo.name);
        std::string shape = ds::toLowerAscii(lfo.shape);
        if (shape == "triangle") shape = "saw";
        lfoNode->setAttribute("shape", shape);
        lfoNode->setAttribute("frequency", lfo.frequency);
        lfoNode->setAttribute("modAmount", lfo.amount);
        lfoNode->setAttribute("scope", lfo.scope);
        lfoNode->setAttribute("delayTime", lfo.delayTime);

        for (const auto& [nid, nptr] : pm->getAllNodes()) {
            (void)nid;
            if (nptr->type != "SampleGroup") continue;
            const auto* sg = static_cast<const SampleGroup*>(nptr.get());
            for (const ModRouting& r : sg->routings) {
                if (r.source == lfo.name) {
                    emitModBinding(lfoNode, sg->id, r);
                }
            }
        }
    }

    for (const auto& [nid, nptr] : pm->getAllNodes()) {
        (void)nid;
        if (nptr->type != "SampleGroup") continue;
        const auto* sg = static_cast<const SampleGroup*>(nptr.get());

        bool hasEnvMod = false;
        for (const auto& r : sg->routings) {
            if (r.source == "Env1" || r.source == "Env2") {
                hasEnvMod = true;
                break;
            }
        }
        if (hasEnvMod) {
            DsNode* envNode = modulatorsNode->addChild("envelope");
            envNode->setAttribute("attack", sg->modEnv.attack);
            envNode->setAttribute("decay", sg->modEnv.decay);
            envNode->setAttribute("sustain", sg->modEnv.sustain);
            envNode->setAttribute("release", sg->modEnv.release);

            for (const auto& r : sg->routings) {
                if (r.source == "Env1" || r.source == "Env2") {
                    emitModBinding(envNode, sg->id, r);
                }
            }
        }

        for (const auto& r : sg->routings) {
            if (r.source == "ModWheel") {
                DsNode* ccNode = modulatorsNode->addChild("midiCC");
                ccNode->setAttribute("scope", "voice");
                ccNode->setAttribute("number", 1);
                ccNode->setAttribute("modAmount", 1.0);
                emitModBinding(ccNode, sg->id, r);
            }
        }
    }

    // Graph-based modulator nodes (LfoNode, EnvelopeModNode, MidiModNode) wired to targets via compiled.modulations
    for (const LfoNode* lfo : compiled.lfoNodes) {
        if (!lfo || lfo->bypassed) continue;
        DsNode* lfoEl = modulatorsNode->addChild("lfo");
        lfoEl->setAttribute("name", lfo->name);
        std::string shape = ds::toLowerAscii(lfo->shape);
        if (shape == "triangle") shape = "saw";
        lfoEl->setAttribute("shape", shape);
        lfoEl->setAttribute("frequency", lfo->frequency);
        lfoEl->setAttribute("modAmount", lfo->modAmount);
        lfoEl->setAttribute("scope", lfo->scope);
        lfoEl->setAttribute("delayTime", lfo->delayTime);
        for (const auto& m : compiled.modulations) {
            if (m.sourceNodeId == lfo->id) emitEdgeBinding(lfoEl, compiled, pm, m);
        }
    }
    for (const EnvelopeModNode* env : compiled.envelopeNodes) {
        if (!env || env->bypassed) continue;
        DsNode* envEl = modulatorsNode->addChild("envelope");
        envEl->setAttribute("attack", env->attack);
        envEl->setAttribute("decay", env->decay);
        envEl->setAttribute("sustain", env->sustain);
        envEl->setAttribute("release", env->release);
        envEl->setAttribute("scope", env->scope);
        for (const auto& m : compiled.modulations) {
            if (m.sourceNodeId == env->id) emitEdgeBinding(envEl, compiled, pm, m);
        }
    }
    for (const MidiModNode* midi : compiled.midiModNodes) {
        if (!midi || midi->bypassed) continue;
        DsNode* midiEl = modulatorsNode->addChild("midiCC");
        midiEl->setAttribute("scope", "voice");
        midiEl->setAttribute("number", midi->ccNumber);
        midiEl->setAttribute("modAmount", 1.0);
        for (const auto& m : compiled.modulations) {
            if (m.sourceNodeId == midi->id) emitEdgeBinding(midiEl, compiled, pm, m);
        }
    }

    return doc.toXmlString();
}
