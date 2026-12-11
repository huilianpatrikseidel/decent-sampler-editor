#pragma once

#include <vector>

#include "core/DsDom.h"
#include "core/ProjectManager.h"
#include "../TranspilersLibExport.h"

class TRANSPILERSLIB_EXPORT DsEffectBuilder {
public:
    static void buildEffects(DsNode* rootEffects, const ProjectManager* pm, bool isBundle = false,
                             const std::vector<const Node*>* compiledMasterFx = nullptr);
    static void buildSingleEffect(DsNode* parent, const Node* node, bool isBundle = false);
    [[nodiscard]] static int getEffectPosition(const ProjectManager* pm, const Node* effectNode);
};
