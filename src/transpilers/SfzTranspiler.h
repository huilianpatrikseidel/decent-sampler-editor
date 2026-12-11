#pragma once

#include <string>

#include "ITranspiler.h"

class TRANSPILERSLIB_EXPORT SfzTranspiler : public ITranspiler {
public:
    [[nodiscard]] std::string generate(const ProjectManager* pm,
                                       bool isBundle = false,
                                       const std::string& sampleDirPrefix = {},
                                       const std::string& bgName = {}) override;
};
