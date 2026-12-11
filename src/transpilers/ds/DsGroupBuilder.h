#pragma once

#include <unordered_map>

#include "common/Uuid.h"
#include "core/DsDom.h"
#include "core/GraphCompiler.h"
#include "core/ProjectManager.h"
#include "../TranspilersLibExport.h"

class TRANSPILERSLIB_EXPORT DsGroupBuilder {
public:
    /// busSlotById maps BusNode UUID -> 1-based Decent Sampler BUS index (1..16).
    /// When compiled != nullptr, compiled group inserts & multi-sends are used directly.
    static void buildGroups(DsNode* rootGroups, const ProjectManager* pm, bool isBundle,
                            const std::unordered_map<ds::Uuid, int>& busSlotById = {},
                            const CompiledGraph* compiled = nullptr);
};
