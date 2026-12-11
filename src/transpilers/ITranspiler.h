#pragma once

#include <string>

#include "core/ProjectManager.h"
#include "TranspilersLibExport.h"

class TRANSPILERSLIB_EXPORT ITranspiler {
public:
    virtual ~ITranspiler() = default;
    [[nodiscard]] virtual std::string generate(const ProjectManager* pm,
                                               bool isBundle = false,
                                               const std::string& sampleDirPrefix = {},
                                               const std::string& bgName = {}) = 0;
};
