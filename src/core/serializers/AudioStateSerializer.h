#pragma once

#include <nlohmann/json.hpp>

#include "../CoreLibExport.h"

class AudioStateModel;

class CORELIB_EXPORT AudioStateSerializer {
public:
    [[nodiscard]] static nlohmann::json serialize(const AudioStateModel* audioState);
    static void deserialize(AudioStateModel* audioState, const nlohmann::json& json);
};
