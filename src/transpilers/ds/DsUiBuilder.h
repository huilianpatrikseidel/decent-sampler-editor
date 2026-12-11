#pragma once

#include <string>

#include "core/DsDom.h"
#include "core/ProjectManager.h"
#include "../TranspilersLibExport.h"

class TRANSPILERSLIB_EXPORT DsUiBuilder {
public:
    static void buildUi(DsNode* rootUi, const ProjectManager* pm,
                        const std::string& bgImageName = {}, bool isBundle = false);
};
