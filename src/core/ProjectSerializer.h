#pragma once

#include <nlohmann/json.hpp>
#include <string>

#include "CoreLibExport.h"

class ProjectManager;

class CORELIB_EXPORT ProjectSerializer {
public:
    static bool loadProject(ProjectManager* pm, const std::string& projectData);
    [[nodiscard]] static std::string saveProject(ProjectManager* pm);

    [[nodiscard]] static nlohmann::json serializeState(const ProjectManager* pm);
    static void deserializeState(ProjectManager* pm, const nlohmann::json& json);
};
