#include "VstPluginManager.h"

#include <algorithm>
#include <cstdio>
#include <vector>

#include "DecibelUtils.h"
#include "audio/AudioEngine.h"
#include "common/PlatformPaths.h"
#include "common/Utf8.h"
#include "models/AudioNodes.h"
#include "GraphCompiler.h"
#include "MixerTopology.h"

namespace {

struct FxParamSpec {
    const char* nodeType;
    const char* paramKey;
    const char* dsToken;
    const char* dsAliasToken;
    int vstParamId;
    double rawDefault;
    bool normalizeRange;
    double rangeMin;
    double rangeMax;
};

constexpr FxParamSpec kFxParamTable[] = {
    {"Delay", "time", "FX_DELAY_TIME", "DELAY_TIME", 0, 0.5, false, 0.0, 1.0},
    {"Delay", "feedback", "FX_DELAY_FEEDBACK", "FEEDBACK", 1, 0.3, false, 0.0, 1.0},
    {"Reverb", "size", "FX_REVERB_ROOM_SIZE", "ROOM_SIZE", 0, 0.5, false, 0.0, 1.0},
    {"Reverb", "damp", "FX_REVERB_DAMPING", "DAMPING", 1, 0.5, false, 0.0, 1.0},
    {"Filter", "cutoff", "FX_FILTER_FREQUENCY", "FREQUENCY", 1, 1000.0, false, 20.0, 20000.0},
    {"Filter", "resonance", "FX_FILTER_RESONANCE", "RESONANCE", 2, 1.0, false, 0.0, 10.0},
    {"Chorus", "rate", "FX_MOD_RATE", "MOD_RATE", 0, 1.0, false, 0.0, 10.0},
    {"Chorus", "depth", "FX_MOD_DEPTH", "MOD_DEPTH", 1, 0.5, false, 0.0, 1.0},
    {"Chorus", "mix", "FX_MIX", "MIX", 2, 0.5, false, 0.0, 1.0},
    {"Gain", "level", "LEVEL", "FX_LEVEL", 0, 0.0, false, 0.0, 1.0},
    {"Phaser", "mix", "FX_MIX", "MIX", 0, 0.5, false, 0.0, 1.0},
    {"Phaser", "modDepth", "FX_MOD_DEPTH", "MOD_DEPTH", 1, 0.2, false, 0.0, 1.0},
    {"Phaser", "modRate", "FX_MOD_RATE", "MOD_RATE", 2, 0.2, false, 0.0, 10.0},
    {"Phaser", "centerFrequency", "FX_CENTER_FREQUENCY", "CENTER_FREQUENCY", 3, 400.0, false, 20.0, 20000.0},
    {"Phaser", "feedback", "FX_FEEDBACK", "FEEDBACK", 4, 0.7, false, 0.0, 1.0},
    {"PitchShifter", "pitchShift", "FX_PITCH_SHIFT", "PITCH_SHIFT", 0, 0.0, false, -24.0, 24.0},
    {"PitchShifter", "mix", "FX_MIX", "MIX", 1, 0.5, false, 0.0, 1.0},
    {"WaveFolder", "drive", "FX_DRIVE", "DRIVE", 0, 1.0, false, 0.0, 10.0},
    {"WaveFolder", "threshold", "FX_THRESHOLD", "THRESHOLD", 1, 0.25, false, 0.0, 1.0},
    {"WaveShaper", "drive", "FX_DRIVE", "DRIVE", 0, 1.0, false, 0.0, 10.0},
    {"WaveShaper", "driveBoost", "FX_DRIVE_BOOST", "DRIVE_BOOST", 1, 1.0, false, 0.0, 10.0},
    {"WaveShaper", "outputLevel", "FX_OUTPUT_LEVEL", "OUTPUT_LEVEL", 2, 0.1, false, 0.0, 1.0},
    {"StereoSimulator", "width", "FX_WIDTH", "WIDTH", 1, 0.5, false, 0.0, 1.0},
    {"StereoSimulator", "delayTime", "FX_DELAY_TIME", "DELAY_TIME", 2, 0.005, false, 0.0, 0.1},
    {"StereoSimulator", "modRate", "FX_MOD_RATE", "MOD_RATE", 3, 0.5, false, 0.0, 10.0},
    {"StereoSimulator", "modDepth", "FX_MOD_DEPTH", "MOD_DEPTH", 4, 0.3, false, 0.0, 1.0},
    {"BitCrusher", "bitDepth", "FX_BIT_DEPTH", "BIT_DEPTH", 0, 24.0, false, 1.0, 24.0},
    {"BitCrusher", "sampleRateReduction", "FX_SAMPLE_RATE_REDUCTION", "SAMPLE_RATE_REDUCTION", 1, 1.0, false, 1.0, 64.0},
    {"BitCrusher", "mix", "FX_MIX", "MIX", 2, 1.0, false, 0.0, 1.0},
    {"Compressor", "threshold", "FX_THRESHOLD", "THRESHOLD", 0, -12.0, true, -60.0, 0.0},
    {"Compressor", "ratio", "FX_RATIO", "RATIO", 1, 4.0, true, 1.0, 20.0},
    {"Compressor", "attack", "FX_ATTACK", "ATTACK", 2, 5.0, true, 0.1, 200.0},
    {"Compressor", "release", "FX_RELEASE", "RELEASE", 3, 100.0, true, 5.0, 1000.0},
};

const FxParamSpec* findSpecByKey(const std::string& nodeType, const std::string& paramKey) {
    for (const auto& spec : kFxParamTable) {
        if (nodeType == spec.nodeType && paramKey == spec.paramKey) return &spec;
    }
    return nullptr;
}

const FxParamSpec* findSpecByDsToken(const std::string& nodeType, const std::string& dsToken) {
    const std::string upper = ds::toUpperAscii(ds::trim(dsToken));
    for (const auto& spec : kFxParamTable) {
        if (nodeType == spec.nodeType && (upper == spec.dsToken || upper == spec.dsAliasToken)) {
            return &spec;
        }
    }
    return nullptr;
}

double normalizeSpecValue(const FxParamSpec& spec, double rawValue) noexcept {
    if (!spec.normalizeRange) return rawValue;
    return std::clamp((rawValue - spec.rangeMin) / (spec.rangeMax - spec.rangeMin), 0.0, 1.0);
}

void syncFxNodeInitialParams(const std::string& nodeType, const nlohmann::json& obj, Vst3Host* host) {
    if (!host) return;
    for (const auto& spec : kFxParamTable) {
        if (nodeType == spec.nodeType) {
            const double raw = obj.value(spec.paramKey, spec.rawDefault);
            host->setParameter(spec.vstParamId, static_cast<float>(normalizeSpecValue(spec, raw)));
        }
    }
}

void syncGroupFilterBlock(ProjectManager* pm, AudioEngine* audioEngine, const Node* fxNode,
                          const std::string& paramKey, float val) {
    if (!pm || !audioEngine || !audioEngine->getAudioState() || !fxNode) return;
    auto syncGroup = [&](const ds::Uuid& groupId) {
        const int blockIdx = audioEngine->getAudioState()->getOrAllocateBlock(groupId.fastId());
        if (blockIdx < 0) return;
        if (paramKey == "cutoff") {
            audioEngine->getAudioState()->nodeParams[blockIdx].cutoff.store(val, std::memory_order_relaxed);
        } else if (paramKey == "resonance") {
            audioEngine->getAudioState()->nodeParams[blockIdx].resonance.store(val, std::memory_order_relaxed);
        }
    };
    if (!fxNode->parentGroupId.isNull()) {
        syncGroup(fxNode->parentGroupId);
        return;
    }
    for (const auto& [nid, nptr] : pm->getAllNodes()) {
        (void)nid;
        if (!nptr || nptr->type != "SampleGroup") continue;
        const auto* sg = static_cast<const SampleGroup*>(nptr.get());
        for (const auto& insId : sg->insertEffects) {
            if (insId == fxNode->id) {
                syncGroup(sg->id);
                break;
            }
        }
    }
}

} // namespace

VstPluginManager::VstPluginManager(ProjectManager* pm, AudioEngine* audioEngine)
    : m_pm(pm), m_audioEngine(audioEngine) {}

double VstPluginManager::normalizeFxParameterValue(const std::string& nodeType,
                                                   const std::string& paramKey,
                                                   double rawValue) {
    if (const FxParamSpec* spec = findSpecByKey(nodeType, paramKey)) {
        return normalizeSpecValue(*spec, rawValue);
    }
    return rawValue;
}

bool VstPluginManager::applyLiveEffectParameter(const Node* fxNode, const std::string& dsParamName, double value) {
    if (!fxNode) return false;
    const FxParamSpec* spec = findSpecByDsToken(fxNode->type, dsParamName);
    if (!spec) {
        spec = findSpecByKey(fxNode->type, dsParamName);
    }
    if (!spec) return false;

    if (fxNode->type == "Filter") {
        syncGroupFilterBlock(m_pm, m_audioEngine, fxNode, spec->paramKey, static_cast<float>(value));
    }

    if (const auto host = getVstHost(fxNode->id)) {
        const float normalized = static_cast<float>(normalizeSpecValue(*spec, value));
        host->setParameter(spec->vstParamId, normalized);
        return true;
    }
    return (fxNode->type == "Filter");
}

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
                syncFxNodeInitialParams(t, obj, host.get());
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
