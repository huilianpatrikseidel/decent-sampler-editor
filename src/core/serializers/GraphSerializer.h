#pragma once

#include <nlohmann/json.hpp>

#include "../CoreLibExport.h"

class ProjectManager;

class CORELIB_EXPORT GraphSerializer {
public:
    [[nodiscard]] static nlohmann::json serialize(const ProjectManager* pm);
    static void deserialize(ProjectManager* pm, const nlohmann::json& json);
};
