#pragma once

#include <unordered_map>
#include <vector>

#include "common/Uuid.h"
#include "CoreLibExport.h"

class ProjectManager;

struct CORELIB_EXPORT MixerTopology {
    std::vector<ds::Uuid> order;
    std::unordered_map<ds::Uuid, int> indexOf;
    std::vector<int> destination;
    std::vector<float> gain;

    [[nodiscard]] int channelCount() const noexcept { return static_cast<int>(order.size()); }

    [[nodiscard]] int indexFor(const ds::Uuid& channelId) const {
        const auto it = indexOf.find(channelId);
        return (it == indexOf.end()) ? -1 : it->second;
    }

    [[nodiscard]] static MixerTopology build(const ProjectManager* pm, int maxChannels);
};
