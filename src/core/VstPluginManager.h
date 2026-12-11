#pragma once

#include <memory>
#include <unordered_map>

#include "audio/Vst3Host.h"
#include "common/Uuid.h"
#include "core/CoreLibExport.h"
#include "core/ProjectManager.h"

class AudioEngine;

class CORELIB_EXPORT VstPluginManager {
public:
    VstPluginManager(ProjectManager* pm, AudioEngine* audioEngine);

    [[nodiscard]] std::shared_ptr<Vst3Host> getVstHost(const ds::Uuid& fxId) const;
    void updateMasterEffects();

private:
    ProjectManager* m_pm;
    AudioEngine* m_audioEngine;
    std::unordered_map<ds::Uuid, std::shared_ptr<Vst3Host>> m_vstHosts;
};
