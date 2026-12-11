#pragma once

#include <memory>
#include <nlohmann/json.hpp>

#include "../CoreLibExport.h"
#include "../models/UiComponents.h"

class CORELIB_EXPORT UiComponentFactory {
public:
    [[nodiscard]] static std::unique_ptr<UiComponent> fromJson(const nlohmann::json& uiObj);
};
