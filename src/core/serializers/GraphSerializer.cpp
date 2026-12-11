#include "GraphSerializer.h"

#include "../ProjectManager.h"
#include "../factories/NodeFactory.h"

nlohmann::json GraphSerializer::serialize(const ProjectManager* pm) {
    nlohmann::json state = nlohmann::json::object();

    nlohmann::json nodesArray = nlohmann::json::array();
    for (const auto& [id, node] : pm->getAllNodes()) {
        nlohmann::json nodeObj = node->toJson();
        const Point2D pos = pm->getNodePosition(id);
        nodeObj["ui_x"] = pos.x;
        nodeObj["ui_y"] = pos.y;
        nodesArray.push_back(std::move(nodeObj));
    }
    state["nodes"] = std::move(nodesArray);

    nlohmann::json connectionsArray = nlohmann::json::array();
    for (const auto& conn : pm->getAllConnections()) {
        connectionsArray.push_back(conn.toJson());
    }
    state["connections"] = std::move(connectionsArray);

    return state;
}

void GraphSerializer::deserialize(ProjectManager* pm, const nlohmann::json& json) {
    if (!json.is_object()) return;

    if (json.contains("nodes") && json["nodes"].is_array()) {
        for (const auto& nodeObj : json["nodes"]) {
            if (auto node = NodeFactory::fromJson(nodeObj)) {
                const ds::Uuid id = node->id;
                pm->addNode(std::move(node));
                if (nodeObj.is_object() && nodeObj.contains("ui_x") && nodeObj.contains("ui_y")) {
                    pm->setNodePosition(id, nodeObj.value("ui_x", 0.0), nodeObj.value("ui_y", 0.0));
                }
            }
        }
    }

    if (json.contains("connections") && json["connections"].is_array()) {
        for (const auto& connObj : json["connections"]) {
            if (!connObj.is_object()) continue;
            pm->addConnection(Connection::fromJson(connObj));
        }
    }
}
