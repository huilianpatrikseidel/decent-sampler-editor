#pragma once

#include <nlohmann/json.hpp>
#include <string>
#include <vector>

#include "common/Uuid.h"
#include "../../CoreLibExport.h"
#include "../../INodeVisitor.h"
#include "../GraphStructures.h"

struct CORELIB_EXPORT Node {
    ds::Uuid id;
    std::string name;
    std::string type;
    bool bypassed = false;
    bool muted = false;
    bool soloed = false;
    std::string tags;
    ds::Uuid parentGroupId;
    bool deletable = true;
    int64_t orderIndex = 0;

    Node() : id(ds::Uuid::createUuid()) {}
    virtual ~Node() = default;

    [[nodiscard]] virtual std::vector<PortDefinition> getPorts() const { return {}; }
    virtual void accept(INodeVisitor* /*v*/) const {}

    [[nodiscard]] virtual nlohmann::json toJson() const {
        return {
            {"id", id.toString()},
            {"name", name},
            {"type", type},
            {"bypassed", bypassed},
            {"muted", muted},
            {"soloed", soloed},
            {"tags", tags},
            {"parentGroupId", parentGroupId.toString(false)},
            {"deletable", deletable},
            {"orderIndex", orderIndex}
        };
    }

    virtual void loadFromJson(const nlohmann::json& obj) {
        if (!obj.is_object()) return;
        if (obj.contains("id") && obj["id"].is_string()) {
            const auto parsed = ds::Uuid::fromString(obj["id"].get<std::string>());
            if (!parsed.isNull()) id = parsed;
        }
        name = obj.value("name", std::string{});
        bypassed = obj.value("bypassed", false);
        muted = obj.value("muted", false);
        soloed = obj.value("soloed", false);
        tags = obj.value("tags", std::string{});
        if (obj.contains("parentGroupId") && obj["parentGroupId"].is_string()) {
            parentGroupId = ds::Uuid::fromString(obj["parentGroupId"].get<std::string>());
        } else {
            parentGroupId = {};
        }
        deletable = obj.value("deletable", true);
        orderIndex = obj.value("orderIndex", static_cast<int64_t>(0));
    }
};
