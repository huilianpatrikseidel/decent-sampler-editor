#include "AudioGraphBuilder.h"

#include <algorithm>

#include "common/Utf8.h"
#include "DecibelUtils.h"
#include "GraphCompiler.h"
#include "MixerTopology.h"

std::vector<RenderZone> AudioGraphBuilder::buildRenderGraph(ProjectManager* pm, AudioEngine* audioEngine) {
    std::vector<RenderZone> newZones;
    if (!pm || !audioEngine) return newZones;

    const MixerTopology topology = MixerTopology::build(pm, AudioEngine::MAX_CHANNELS);
    const CompiledGraph compiled = GraphCompiler::compile(pm);

    for (const auto& groupRoute : compiled.groups) {
        const SampleGroup* sg = groupRoute.group;
        if (!sg) continue;

        auto populateCommon = [&](RenderZone& rz) {
            rz.attack = sg->ampEnv.attack;
            rz.decay = sg->ampEnv.decay;
            rz.sustain = sg->ampEnv.sustain;
            rz.release = sg->ampEnv.release;
            rz.volume = DecibelUtils::dbToLinear(sg->volume);

            rz.modAttack = static_cast<float>(sg->modEnv.attack);
            rz.modDecay = static_cast<float>(sg->modEnv.decay);
            rz.modSustain = static_cast<float>(sg->modEnv.sustain);
            rz.modRelease = static_cast<float>(sg->modEnv.release);

            rz.legatoEnabled = sg->legatoEnabled;
            rz.groupEnabled = !sg->bypassed;
            rz.glideTime = static_cast<float>(sg->glideTime);
            rz.groupId = sg->id;

            rz.channelIndex = topology.indexFor(sg->id);
            rz.paramBlockIndex = audioEngine->getAudioState()->getOrAllocateBlock(sg->id.fastId());
            if (rz.paramBlockIndex != -1) {
                audioEngine->getAudioState()->nodeParams[rz.paramBlockIndex].volume.store(
                    DecibelUtils::dbToLinear(sg->volume), std::memory_order_relaxed);
            }

            // Pick first active FilterNode on group's compiled insert chain (or legacy cabled filter)
            for (const Node* fxNode : groupRoute.insertEffects) {
                if (fxNode && fxNode->type == "Filter" && !fxNode->bypassed) {
                    const auto* fn = static_cast<const FilterNode*>(fxNode);
                    rz.hasFilter = true;
                    rz.filterCutoff = static_cast<float>(fn->cutoff);
                    rz.filterResonance = static_cast<float>(fn->resonance);

                    if (rz.paramBlockIndex != -1) {
                        audioEngine->getAudioState()->nodeParams[rz.paramBlockIndex].cutoff.store(
                            static_cast<float>(fn->cutoff), std::memory_order_relaxed);
                        audioEngine->getAudioState()->nodeParams[rz.paramBlockIndex].resonance.store(
                            static_cast<float>(fn->resonance), std::memory_order_relaxed);
                    }

                    const std::string ft = ds::toLowerAscii(fn->filterType);
                    if (ft == "lowpass") rz.filterType = 0;
                    else if (ft == "highpass") rz.filterType = 1;
                    else if (ft == "bandpass") rz.filterType = 2;
                    else if (ft == "notch") rz.filterType = 3;
                    break;
                }
            }

            rz.numRoutings = std::min(static_cast<int>(sg->routings.size()), 8);
            for (int i = 0; i < rz.numRoutings; ++i) {
                const auto& r = sg->routings[static_cast<size_t>(i)];
                if (r.source == "LFO1") rz.routings[i].source = ModSource::LFO1;
                else if (r.source == "LFO2") rz.routings[i].source = ModSource::LFO2;
                else if (r.source == "Env1") rz.routings[i].source = ModSource::Env1;
                else if (r.source == "Env2") rz.routings[i].source = ModSource::Env2;
                else if (r.source == "Velocity") rz.routings[i].source = ModSource::Velocity;
                else if (r.source == "ModWheel") rz.routings[i].source = ModSource::ModWheel;
                else if (r.source == "PitchBend") rz.routings[i].source = ModSource::PitchBend;
                else if (r.source == "Aftertouch") rz.routings[i].source = ModSource::Aftertouch;

                if (r.destination == "Pitch") rz.routings[i].dest = ModDest::Pitch;
                else if (r.destination == "Volume") rz.routings[i].dest = ModDest::Volume;
                else if (r.destination == "Pan") rz.routings[i].dest = ModDest::Pan;
                else if (r.destination == "Cutoff") rz.routings[i].dest = ModDest::Cutoff;
                else if (r.destination == "Resonance") rz.routings[i].dest = ModDest::Resonance;

                rz.routings[i].amount = static_cast<float>(r.amount);
            }
        };

        if (sg->isOscillator) {
            RenderZone rz;
            rz.loNote = 0;
            rz.hiNote = 127;
            rz.loVel = 1;
            rz.hiVel = 127;
            rz.isOscillator = true;

            const std::string wf = ds::toLowerAscii(sg->oscParams.waveform);
            if (wf == "sine") rz.oscWaveform = 0;
            else if (wf == "saw" || wf == "sawtooth") rz.oscWaveform = 1;
            else if (wf == "square") rz.oscWaveform = 2;
            else if (wf == "triangle") rz.oscWaveform = 3;
            else if (wf == "noise") rz.oscWaveform = 4;
            else if (wf == "pluck" || wf == "pluck1") rz.oscWaveform = 5;
            else rz.oscWaveform = 1;

            rz.oscDamping = static_cast<float>(sg->oscParams.damping);
            populateCommon(rz);
            newZones.push_back(std::move(rz));
        } else {
            for (const Zone& z : sg->zones) {
                RenderZone rz;
                rz.loNote = z.loNote;
                rz.hiNote = z.hiNote;
                rz.loVel = z.loVel;
                rz.hiVel = z.hiVel;
                rz.sampleId = pm->resolveAssetPath(z.samplePath);
                populateCommon(rz);
                newZones.push_back(std::move(rz));
            }
        }
    }

    return newZones;
}
