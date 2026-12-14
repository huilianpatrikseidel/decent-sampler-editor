#pragma once

#include <memory>
#include <unordered_map>

#include "audio/Vst3Host.h"
#include "common/Uuid.h"
#include "core/CoreLibExport.h"
#include "core/ProjectManager.h"

class AudioEngine;

struct Node;

class CORELIB_EXPORT VstPluginManager {
public:
    VstPluginManager(ProjectManager* pm, AudioEngine* audioEngine);

    [[nodiscard]] std::shared_ptr<Vst3Host> getVstHost(const ds::Uuid& fxId) const;
    void updateMasterEffects();

    /// Updates a single live effect parameter (VST3 host + group filter NodeParamBlock) from a DS XML parameter token.
    bool applyLiveEffectParameter(const Node* fxNode, const std::string& dsParamName, double value);

    /// Maps a node type and internal parameter key to a normalized 0..1 VST3 host value.
    [[nodiscard]] static double normalizeFxParameterValue(const std::string& nodeType,
                                                          const std::string& paramKey,
                                                          double rawValue);

private:
    ProjectManager* m_pm;
    AudioEngine* m_audioEngine;
    std::unordered_map<ds::Uuid, std::shared_ptr<Vst3Host>> m_vstHosts;
};
