#include "MixerTopology.h"

#include <algorithm>
#include <unordered_set>

#include "DecibelUtils.h"
#include "GraphCompiler.h"
#include "ProjectManager.h"

MixerTopology MixerTopology::build(const ProjectManager* pm, int maxChannels) {
    MixerTopology topology;
    if (!pm || maxChannels <= 0) return topology;

    const CompiledGraph compiled = GraphCompiler::compile(pm);

    std::unordered_map<ds::Uuid, ds::Uuid> primaryDestById;
    std::unordered_map<ds::Uuid, float> gainById;
    std::vector<ds::Uuid> channelIds;

    for (const auto& gr : compiled.groups) {
        if (!gr.group) continue;
        channelIds.push_back(gr.group->id);
        gainById[gr.group->id] = 1.0f;
        primaryDestById[gr.group->id] = gr.primaryBusId;
    }
    for (const auto& br : compiled.buses) {
        if (!br.bus) continue;
        channelIds.push_back(br.bus->id);
        gainById[br.bus->id] = DecibelUtils::dbToLinear(br.bus->volume);
        primaryDestById[br.bus->id] = br.primaryTargetBusId;
    }

    auto depthToMaster = [&](const ds::Uuid& start) {
        int depth = 0;
        std::unordered_set<ds::Uuid> seen;
        ds::Uuid cur = primaryDestById[start];
        while (!cur.isNull() && seen.insert(cur).second && depth <= static_cast<int>(channelIds.size())) {
            ++depth;
            cur = primaryDestById[cur];
        }
        return depth;
    };

    struct Entry {
        ds::Uuid id;
        int depth;
        float gain;
        bool isBus;
        int64_t orderIndex;
        std::string name;
    };
    std::vector<Entry> entries;
    entries.reserve(channelIds.size());
    for (const ds::Uuid& id : channelIds) {
        const Node* n = pm->getNode(id);
        entries.push_back({
            id,
            depthToMaster(id),
            gainById[id],
            n && n->type == "Bus",
            n ? n->orderIndex : 0,
            n ? n->name : std::string{}
        });
    }

    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
        if (a.depth != b.depth) return a.depth > b.depth;
        if (a.isBus != b.isBus) return !a.isBus; // Groups before Buses when at same depth
        if (a.orderIndex != b.orderIndex) return a.orderIndex < b.orderIndex;
        if (a.name != b.name) return a.name < b.name;
        return a.id.toString() < b.id.toString();
    });

    if (static_cast<int>(entries.size()) > maxChannels) {
        entries.resize(static_cast<size_t>(maxChannels));
    }

    topology.order.reserve(entries.size());
    topology.gain.reserve(entries.size());
    for (const Entry& e : entries) {
        topology.indexOf.emplace(e.id, static_cast<int>(topology.order.size()));
        topology.order.push_back(e.id);
        topology.gain.push_back(e.gain);
    }

    topology.destination.reserve(topology.order.size());
    for (const ds::Uuid& id : topology.order) {
        topology.destination.push_back(topology.indexFor(primaryDestById[id]));
    }

    return topology;
}
