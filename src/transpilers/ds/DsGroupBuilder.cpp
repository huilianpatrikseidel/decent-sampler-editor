#include "DsGroupBuilder.h"

#include <algorithm>
#include <unordered_set>

#include "common/Utf8.h"
#include "../../core/INodeVisitor.h"
#include "../../export/BundleExporter.h"
#include "DsEffectBuilder.h"

namespace {

void setVolumeDb(DsNode* node, double db) {
    if (db == 0.0) return;
    node->setAttribute("volume", ds::formatNumberCompact(db, 4) + "dB");
}

void populateOscillatorNode(DsNode* node, const SampleGroup* sg, bool isBundle) {
    node->setAttribute("waveform", sg->oscParams.waveform);
    const std::string& wf = sg->oscParams.waveform;
    if (wf == "wavetable") {
        std::string exportPath = sg->oscParams.wavetableFile;
        if (isBundle && !exportPath.empty()) {
            exportPath = BundleExporter::getSafeExportName(exportPath, false);
        }
        node->setAttribute("wavetableFile", exportPath);
        node->setAttribute("wavetablePosition", sg->oscParams.wavetablePosition);
        node->setAttribute("wavetableFrameInterpolation",
                           sg->oscParams.wavetableFrameInterpolation ? "true" : "false");
    } else if (wf == "pluck" || wf == "pluck1") {
        node->setAttribute("pluckType", sg->oscParams.pluckType);
        node->setAttribute("damping", sg->oscParams.damping);
    } else if (wf == "square") {
        if (sg->oscParams.pulseWidth != 0.5) {
            node->setAttribute("pulseWidth", sg->oscParams.pulseWidth);
        }
    } else if (wf == "harmonic" && !sg->oscParams.harmonicPartials.empty()) {
        std::string harmonics;
        for (size_t i = 0; i < sg->oscParams.harmonicPartials.size(); ++i) {
            if (i > 0) harmonics += ",";
            harmonics += ds::formatNumberCompact(sg->oscParams.harmonicPartials[i], 4);
        }
        node->setAttribute("harmonicLevels", harmonics);
    } else if (wf == "fm6op") {
        node->setAttribute("algorithm", sg->oscParams.fmAlgorithm);
    }
    if (sg->oscParams.unisonVoices > 1) {
        node->setAttribute("unisonVoices", sg->oscParams.unisonVoices);
        node->setAttribute("detuneCents", sg->oscParams.detuneCents);
    }
}

std::vector<const BusNode*> busChain(const ProjectManager* pm, const ds::Uuid& start) {
    std::vector<const BusNode*> chain;
    std::unordered_set<ds::Uuid> seen;
    ds::Uuid cursor = start;
    while (!cursor.isNull() && !seen.contains(cursor)) {
        seen.insert(cursor);
        Node* n = pm->getNode(cursor);
        if (!n || n->type != "Bus") break;
        chain.push_back(static_cast<const BusNode*>(n));
        cursor = pm->getOutputBus(cursor);
    }
    return chain;
}

} // namespace

void DsGroupBuilder::buildGroups(DsNode* rootGroups, const ProjectManager* pm, bool isBundle,
                                 const std::unordered_map<ds::Uuid, int>& busSlotById,
                                 const CompiledGraph* compiledPtr) {
    const CompiledGraph localCompiled = compiledPtr ? CompiledGraph{} : GraphCompiler::compile(pm);
    const CompiledGraph& compiled = compiledPtr ? *compiledPtr : localCompiled;
    const auto& effectiveBusSlots = busSlotById.empty() ? compiled.busSlotById : busSlotById;

    for (const CompiledGroupRoute& route : compiled.groups) {
        const SampleGroup* sg = route.group;
        if (!sg || sg->isSynthContainer) continue;

        std::vector<std::string> micLayers;
        for (const Zone& z : sg->zones) {
            if (std::find(micLayers.begin(), micLayers.end(), z.micLayer) == micLayers.end()) {
                micLayers.push_back(z.micLayer);
            }
        }
        if (micLayers.empty()) micLayers.emplace_back();

        double effVolume = sg->volume;
        double effPan = sg->pan;
        double effTuning = sg->tuning;
        std::string effTrigger = sg->trigger;
        std::string effSeqMode = sg->seqMode;
        std::string effSilencedByTags = sg->silencedByTags;
        std::string effSilencingMode = sg->silencingMode;
        int effLoCC64 = sg->loCC64;
        int effHiCC64 = sg->hiCC64;
        bool effLegatoEnabled = sg->legatoEnabled;
        double effGlideTime = sg->glideTime;
        std::string effGlideMode = sg->glideMode;
        std::vector<ModRouting> effRoutings = sg->routings;

        if (!sg->synthParentId.isNull()) {
            Node* pNode = pm->getNode(sg->synthParentId);
            if (pNode && pNode->type == "SampleGroup") {
                const auto* parentSg = static_cast<const SampleGroup*>(pNode);
                effVolume += parentSg->volume;
                effPan += parentSg->pan;
                effTuning += parentSg->tuning;
                effTrigger = parentSg->trigger;
                effSeqMode = parentSg->seqMode;
                effSilencedByTags = parentSg->silencedByTags;
                effSilencingMode = parentSg->silencingMode;
                effLoCC64 = parentSg->loCC64;
                effHiCC64 = parentSg->hiCC64;
                effLegatoEnabled = parentSg->legatoEnabled;
                effGlideTime = parentSg->glideTime;
                effGlideMode = parentSg->glideMode;
                effRoutings.insert(effRoutings.end(), parentSg->routings.begin(), parentSg->routings.end());
            }
        }

        for (const std::string& mic : micLayers) {
            DsNode* groupNode = rootGroups->addChild("group");
            std::string groupName = sg->name.empty() ? sg->id.toString() : sg->name;
            if (!mic.empty()) groupName += "_" + mic;

            std::vector<std::string> combinedTags;
            if (!mic.empty()) combinedTags.push_back(mic);
            const std::string tagStr = !sg->tags.empty() ? sg->tags : sg->customTags;
            if (!tagStr.empty()) {
                for (const std::string& t : ds::split(tagStr, ',', true)) {
                    const std::string trimmed = ds::trim(t);
                    if (!trimmed.empty() &&
                        std::find(combinedTags.begin(), combinedTags.end(), trimmed) == combinedTags.end()) {
                        combinedTags.push_back(trimmed);
                    }
                }
            }
            if (!combinedTags.empty()) groupNode->setAttribute("tags", ds::join(combinedTags, ","));

            groupNode->setAttribute("name", groupName);
            if (sg->bypassed) groupNode->setAttribute("enabled", "false");
            setVolumeDb(groupNode, effVolume);
            groupNode->setAttribute("pan", effPan);
            groupNode->setAttribute("tuning", effTuning);
            groupNode->setAttribute("attack", sg->ampEnv.attack);
            groupNode->setAttribute("decay", sg->ampEnv.decay);
            groupNode->setAttribute("sustain", sg->ampEnv.sustain);
            groupNode->setAttribute("release", sg->ampEnv.release);
            if (sg->ampEnv.attackCurve != 0.0) groupNode->setAttribute("attackCurve", sg->ampEnv.attackCurve);
            if (sg->ampEnv.decayCurve != 0.0) groupNode->setAttribute("decayCurve", sg->ampEnv.decayCurve);
            if (sg->ampEnv.releaseCurve != 0.0) groupNode->setAttribute("releaseCurve", sg->ampEnv.releaseCurve);
            if (sg->ampVelTrack != 1.0) groupNode->setAttribute("ampVelTrack", sg->ampVelTrack);
            if (sg->pitchKeyTrack != 1.0) groupNode->setAttribute("pitchKeyTrack", sg->pitchKeyTrack);
            if (sg->seqLength > 0) groupNode->setAttribute("seqLength", sg->seqLength);

            // Emit multi-output routing targets (up to 8 DS outputs: output1Target..output8Target)
            const int numSends = std::min(static_cast<int>(route.sends.size()), 8);
            for (int si = 0; si < numSends; ++si) {
                const auto& send = route.sends[static_cast<size_t>(si)];
                const std::string idx = std::to_string(si + 1);
                groupNode->setAttribute("output" + idx + "Target", send.targetName);
                groupNode->setAttribute("output" + idx + "Volume", send.gainLinear);
            }

            if (effTrigger != "attack") groupNode->setAttribute("trigger", effTrigger);
            if (effSeqMode != "normal") {
                if (effSeqMode == "random" || effSeqMode == "true_random") {
                    groupNode->setAttribute("seqMode", "round_robin");
                } else {
                    groupNode->setAttribute("seqMode", effSeqMode);
                }
            }
            if (!effSilencedByTags.empty()) {
                groupNode->setAttribute("silencedByTags", effSilencedByTags);
                if (effSilencingMode != "fast") groupNode->setAttribute("silencingMode", effSilencingMode);
            }
            if (effLoCC64 > 0) groupNode->setAttribute("loCC64", effLoCC64);
            if (effHiCC64 < 127) groupNode->setAttribute("hiCC64", effHiCC64);

            if (effLegatoEnabled || effGlideMode != "off") {
                groupNode->setAttribute("silencingMode", "fast");
                groupNode->setAttribute("legato", "true");
                groupNode->setAttribute("glideTime", effGlideTime);
                if (effGlideMode != "off") groupNode->setAttribute("glideMode", effGlideMode);
            }

            bool hasRoundRobin = false;
            for (const Zone& z : sg->zones) {
                if (z.micLayer == mic && z.seqPosition > 1) {
                    hasRoundRobin = true;
                    break;
                }
            }
            if (hasRoundRobin && sg->seqMode == "normal") {
                groupNode->setAttribute("seqMode", "round_robin");
            }

            if (sg->isOscillator && sg->zones.empty()) {
                DsNode* node = groupNode->addChild("oscillator");
                populateOscillatorNode(node, sg, isBundle);
                node->setAttribute("loNote", 0);
                node->setAttribute("hiNote", 127);
            }

            for (const Zone& z : sg->zones) {
                if (z.micLayer != mic) continue;

                DsNode* node = nullptr;
                if (sg->isOscillator) {
                    node = groupNode->addChild("oscillator");
                    populateOscillatorNode(node, sg, isBundle);
                } else {
                    node = groupNode->addChild("sample");
                    std::string exportPath = z.samplePath;
                    if (isBundle) exportPath = BundleExporter::getBundleSampleName(z.samplePath);
                    node->setAttribute("path", exportPath);
                    if (z.sampleStart > 0) node->setAttribute("start", z.sampleStart);
                    if (z.sampleEnd > 0) node->setAttribute("end", z.sampleEnd);
                    if (z.loopEnabled) {
                        node->setAttribute("loopEnabled", "true");
                        node->setAttribute("loopStart", z.loopStart);
                        node->setAttribute("loopEnd", z.loopEnd);
                        if (z.loopCrossfade > 0) node->setAttribute("loopCrossfade", z.loopCrossfade);
                    }
                }

                node->setAttribute("loNote", z.loNote);
                node->setAttribute("hiNote", z.hiNote);
                node->setAttribute("rootNote", z.rootNote);
                node->setAttribute("loVel", z.loVel);
                node->setAttribute("hiVel", z.hiVel);
                node->setAttribute("seqPosition", z.seqPosition);
                node->setAttribute("tuning", z.tuning);
                setVolumeDb(node, z.volume);
                node->setAttribute("pan", z.pan);
                if (z.keySwitchNote != -1) node->setAttribute("keySwitch", z.keySwitchNote);

                if (z.useLocalAmpEnv) {
                    node->setAttribute("attack", z.ampEnv.attack);
                    node->setAttribute("decay", z.ampEnv.decay);
                    node->setAttribute("sustain", z.ampEnv.sustain);
                    node->setAttribute("release", z.ampEnv.release);
                }
            }

            if (sg->filterEnabled) {
                DsNode* filterNode = groupNode->addChild("filter");
                filterNode->setAttribute("type", ds::toLowerAscii(sg->filterType));
                filterNode->setAttribute("frequency", sg->filterCutoff);
                filterNode->setAttribute("resonance", sg->filterResonance);

                if (sg->filterKeyTrack > 0.0) {
                    DsNode* ktNode = filterNode->addChild("binding");
                    ktNode->setAttribute("type", "amp");
                    ktNode->setAttribute("level", "group");
                    ktNode->setAttribute("source", "PITCH");
                    ktNode->setAttribute("parameter", "FREQUENCY");
                    ktNode->setAttribute("translation", "linear");
                    ktNode->setAttribute("translationOutputMin", 0.0);
                    ktNode->setAttribute("translationOutputMax", sg->filterKeyTrack * 4800.0);
                }

                if (sg->filterEnvDepth != 0.0) {
                    DsNode* modNode = filterNode->addChild("binding");
                    modNode->setAttribute("type", "amp");
                    modNode->setAttribute("level", "group");
                    modNode->setAttribute("source", "ENV2");
                    modNode->setAttribute("parameter", "FREQUENCY");
                    modNode->setAttribute("translation", "linear");
                    modNode->setAttribute("translationOutputMin", 0.0);
                    modNode->setAttribute("translationOutputMax", sg->filterEnvDepth * 4800.0);
                }
            }

            std::vector<const Node*> localEffects = route.insertEffects;
            if (!route.primaryBusId.isNull() && !effectiveBusSlots.contains(route.primaryBusId)) {
                for (const BusNode* bus : busChain(pm, route.primaryBusId)) {
                    for (const ds::Uuid& fxId : bus->insertEffects) {
                        if (Node* fx = pm->getNode(fxId)) localEffects.push_back(fx);
                    }
                }
            }
            if (!localEffects.empty()) {
                DsNode* effectsNode = groupNode->addChild("effects");
                for (const Node* fx : localEffects) {
                    DsEffectBuilder::buildSingleEffect(effectsNode, fx, isBundle);
                }
            }

            for (const ModRouting& r : effRoutings) {
                if (r.source == "LFO1" || r.source == "LFO2" ||
                    r.source == "Env1" || r.source == "Env2" ||
                    r.source == "ModWheel" ||
                    r.source.starts_with("MACRO") ||
                    r.source.starts_with("LFO") ||
                    r.source.starts_with("ENV")) {
                    continue;
                }

                DsNode* bindingNode = groupNode->addChild("binding");
                bindingNode->setAttribute("type", "amp");
                const std::string sourceAttr = (r.source == "Velocity") ? "VELOCITY"
                    : (r.source == "Aftertouch") ? "AFTERTOUCH"
                    : (r.source == "PitchBend") ? "PITCHBEND"
                    : ds::toUpperAscii(r.source);
                const std::string destAttr = (r.destination == "Pitch") ? "PITCH"
                    : (r.destination == "Volume") ? "VOLUME"
                    : (r.destination == "Pan") ? "PAN"
                    : ds::toUpperAscii(r.destination);

                bindingNode->setAttribute("level", "group");
                bindingNode->setAttribute("source", sourceAttr);
                bindingNode->setAttribute("parameter", destAttr);
                bindingNode->setAttribute("translation", r.translation);
                if (r.translation == "linear") {
                    bindingNode->setAttribute("translationOutputMin", 0.0);
                    bindingNode->setAttribute("translationOutputMax", r.amount);
                } else if (r.translation == "table") {
                    bindingNode->setAttribute("translationTable", r.translationTable);
                } else if (r.translation == "fixed_value") {
                    bindingNode->setAttribute("translationValue", r.translationValue);
                }
                if (r.modBehavior != "add") {
                    bindingNode->setAttribute("modBehavior", r.modBehavior);
                }
            }
        }
    }
}
