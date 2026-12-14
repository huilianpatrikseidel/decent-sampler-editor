#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "audio/AudioEngine.h"
#include "common/Uuid.h"
#include "core/CoreLibExport.h"
#include "core/ProjectManager.h"

struct RenderZone {
    int loNote = 0;
    int hiNote = 127;
    int loVel = 1;
    int hiVel = 127;
    std::string sampleId;
    double attack = 0.0;
    double decay = 0.0;
    double sustain = 1.0;
    double release = 0.1;
    double volume = 1.0;

    bool hasFilter = false;
    float filterCutoff = 20000.0f;
    float filterResonance = 0.0f;
    int filterType = 0;

    bool legatoEnabled = false;
    bool groupEnabled = true;
    float glideTime = 0.0f;
    ds::Uuid groupId;
    int paramBlockIndex = -1;
    int channelIndex = -1;

    float modAttack = 0.0f;
    float modDecay = 0.0f;
    float modSustain = 1.0f;
    float modRelease = 0.0f;

    bool isOscillator = false;
    int oscWaveform = 1;
    float oscDamping = 0.5f;

    RenderRouting routings[8];
    int numRoutings = 0;
};

class CORELIB_EXPORT AudioGraphBuilder {
public:
    [[nodiscard]] static std::vector<RenderZone> buildRenderGraph(ProjectManager* pm, AudioEngine* audioEngine);
};
