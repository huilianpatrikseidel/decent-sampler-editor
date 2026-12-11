#pragma once

#include <string>

#include "ITranspiler.h"

class TRANSPILERSLIB_EXPORT DecentSamplerTranspiler : public ITranspiler {
public:
    [[nodiscard]] std::string generate(const ProjectManager* pm,
                                       bool isBundle = false,
                                       const std::string& sampleDirPrefix = {},
                                       const std::string& bgImageName = {}) override;
};
