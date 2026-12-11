#pragma once

#include <memory>
#include <nlohmann/json.hpp>
#include <string>

#include "../CoreLibExport.h"
#include "../models/AudioNodes.h"

class CORELIB_EXPORT NodeFactory {
public:
    [[nodiscard]] static std::unique_ptr<Node> createByType(const std::string& type);
    [[nodiscard]] static std::unique_ptr<Node> fromJson(const nlohmann::json& nodeObj);
};
