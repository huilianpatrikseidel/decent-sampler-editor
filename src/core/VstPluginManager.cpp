#include "VstPluginManager.h"

#include <algorithm>
#include <cstdio>
#include <vector>

#include "audio/AudioEngine.h"
#include "common/PlatformPaths.h"
#include "common/Utf8.h"
#include "GraphCompiler.h"
#include "MixerTopology.h"

VstPluginManager::VstPluginManager(ProjectManager* pm, AudioEngine* audioEngine)
    : m_pm(pm), m_audioEngine(audioEngine) {}

std::shared_ptr<Vst3Host> VstPluginManager::getVstHost(const ds::Uuid& fxId) const {
    const auto it = m_vstHosts.find(fxId);
    return (it != m_vstHosts.end()) ? it->second : nullptr;
}

void VstPluginManager::updateMasterEffects() {
    if (!m_pm || !m_audioEngine) return;

    auto* newFx = new std::vector<Vst3Host*>();
    std::unordered_map<ds::Uuid, std::shared_ptr<Vst3Host>> newHosts;
    const std::string vstDir = ds::joinPath(ds::executableDir(), "VST3");

    for (const auto& [fxId, nodePtr] : m_pm->getAllNodes()) {
        Node* n = nodePtr.get();
        const std::string& t = n->type;

        if (t == "Delay" || t == "Reverb" || t == "Filter" || t == "Chorus" ||
            t == "Gain" || t == "Phaser" || t == "PitchShifter" || t == "WaveFolder" ||
            t == "WaveShaper" || t == "StereoSimulator" || t == "BitCrusher" ||
            t == "Equalizer" || t == "Compressor") {
            const nlohmann::json obj = n->toJson();

            std::shared_ptr<Vst3Host> host;
            if (const auto prev = m_vstHosts.find(fxId); prev != m_vstHosts.end()) {
                host = prev->second;
            } else {
                const std::string pluginPath = ds::joinPath(vstDir, t + ".vst3");
                auto candidate = std::make_shared<Vst3Host>();
                if (candidate->loadPlugin(pluginPath)) {
                    host = std::move(candidate);
                }
            }

            if (host) {
                if (t == "Delay") {
                    host->setParameter(0, static_cast<float>(obj.value("time", 0.5)));
                    host->setParameter(1, static_cast<float>(obj.value("feedback", 0.3)));
                } else if (t == "Reverb") {
                    host->setParameter(0, static_cast<float>(obj.value("size", 0.5)));
                    host->setParameter(1, static_cast<float>(obj.value("damp", 0.5)));
                } else if (t == "Filter") {
                    host->setParameter(1, static_cast<float>(obj.value("cutoff", 1000.0)));
                    host->setParameter(2, static_cast<float>(obj.value("resonance", 1.0)));
                } else if (t == "Chorus") {
                    host->setParameter(0, static_cast<float>(obj.value("rate", 1.0)));
                    host->setParameter(1, static_cast<float>(obj.value("depth", 0.5)));
                    host->setParameter(2, static_cast<float>(obj.value("mix", 0.5)));
                } else if (t == "Gain") {
                    host->setParameter(0, static_cast<float>(obj.value("level", 0.0)));
                } else if (t == "Phaser") {
                    host->setParameter(0, static_cast<float>(obj.value("mix", 0.5)));
                    host->setParameter(1, static_cast<float>(obj.value("modDepth", 0.2)));
                    host->setParameter(2, static_cast<float>(obj.value("modRate", 0.2)));
                    host->setParameter(3, static_cast<float>(obj.value("centerFrequency", 400.0)));
                    host->setParameter(4, static_cast<float>(obj.value("feedback", 0.7)));
                } else if (t == "PitchShifter") {
                    host->setParameter(0, static_cast<float>(obj.value("pitchShift", 0.0)));
                    host->setParameter(1, static_cast<float>(obj.value("mix", 0.5)));
                } else if (t == "WaveFolder") {
                    host->setParameter(0, static_cast<float>(obj.value("drive", 1.0)));
                    host->setParameter(1, static_cast<float>(obj.value("threshold", 0.25)));
                } else if (t == "WaveShaper") {
                    host->setParameter(0, static_cast<float>(obj.value("drive", 1.0)));
                    host->setParameter(1, static_cast<float>(obj.value("driveBoost", 1.0)));
                    host->setParameter(2, static_cast<float>(obj.value("outputLevel", 0.1)));
                } else if (t == "StereoSimulator") {
                    host->setParameter(1, static_cast<float>(obj.value("width", 0.5)));
                    host->setParameter(2, static_cast<float>(obj.value("delayTime", 0.005)));
                    host->setParameter(3, static_cast<float>(obj.value("modRate", 0.5)));
                    host->setParameter(4, static_cast<float>(obj.value("modDepth", 0.3)));
                } else if (t == "BitCrusher") {
                    host->setParameter(0, static_cast<float>(obj.value("bitDepth", 24)));
                    host->setParameter(1, static_cast<float>(obj.value("sampleRateReduction", 1)));
                    host->setParameter(2, static_cast<float>(obj.value("mix", 1.0)));
                } else if (t == "Compressor") {
                    auto norm = [](double v, double lo, double hi) {
                        return static_cast<float>(std::clamp((v - lo) / (hi - lo), 0.0, 1.0));
                    };
                    host->setParameter(0, norm(obj.value("threshold", -12.0), -60.0, 0.0));
                    host->setParameter(1, norm(obj.value("ratio", 4.0), 1.0, 20.0));
                    host->setParameter(2, norm(obj.value("attack", 5.0), 0.1, 200.0));
                    host->setParameter(3, norm(obj.value("release", 100.0), 5.0, 1000.0));
                }
                newHosts.emplace(fxId, std::move(host));
            }
        }
    }

    const CompiledGraph compiled = GraphCompiler::compile(m_pm);
    for (const Node* fxNode : compiled.masterEffects) {
        if (!fxNode || fxNode->bypassed) continue;
        if (const auto it = newHosts.find(fxNode->id); it != newHosts.end()) {
            newFx->push_back(it->second.get());
        }
    }

    const MixerTopology topology = MixerTopology::build(m_pm, AudioEngine::MAX_CHANNELS);
    auto* newGraph = new MixGraph();
    newGraph->channels.resize(static_cast<size_t>(topology.channelCount()));
    newGraph->masterEffects = *newFx;

    std::unordered_map<ds::Uuid, std::vector<const Node*>> compiledInserts;
    for (const auto& gr : compiled.groups) {
        if (gr.group) compiledInserts[gr.group->id] = gr.insertEffects;
    }
    for (const auto& br : compiled.buses) {
        if (br.bus) compiledInserts[br.bus->id] = br.insertEffects;
    }

    for (int i = 0; i < topology.channelCount(); ++i) {
        const ds::Uuid& channelId = topology.order[static_cast<size_t>(i)];
        MixChannel& channel = newGraph->channels[static_cast<size_t>(i)];
        channel.gain = topology.gain[static_cast<size_t>(i)];
        channel.destination = topology.destination[static_cast<size_t>(i)];

        if (const auto insIt = compiledInserts.find(channelId); insIt != compiledInserts.end()) {
            for (const Node* fxNode : insIt->second) {
                if (!fxNode || fxNode->bypassed) continue;
                if (const auto it = newHosts.find(fxNode->id); it != newHosts.end()) {
                    channel.effects.push_back(it->second.get());
                }
            }
        }
    }

    // Retire ONLY VST3 hosts that were removed so active hosts & open native editor windows stay alive!
    auto removedHostsHolder = std::make_shared<std::vector<std::shared_ptr<Vst3Host>>>();
    for (auto& [oldId, oldHost] : m_vstHosts) {
        if (!newHosts.contains(oldId) && oldHost) {
            removedHostsHolder->push_back(std::move(oldHost));
        }
    }
    m_vstHosts = std::move(newHosts);

    m_audioEngine->setMasterEffectsAsync(newFx);
    m_audioEngine->setMixGraphAsync(newGraph);
    if (!removedHostsHolder->empty()) {
        m_audioEngine->retireSharedAfterAudioPass(std::move(removedHostsHolder));
    }
}
