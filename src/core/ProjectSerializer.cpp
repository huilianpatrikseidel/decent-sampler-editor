#include "ProjectSerializer.h"

#include "ProjectManager.h"
#include "serializers/AudioStateSerializer.h"
#include "serializers/GraphSerializer.h"
#include "serializers/UiStateSerializer.h"

bool ProjectSerializer::loadProject(ProjectManager* pm, const std::string& projectData) {
    if (!pm) return false;
    PresetManager* presetMgr = pm->getPresetManager();
    if (projectData.empty()) {
        pm->clearProjectNodes();
        presetMgr->clear();
        pm->setDirty(false);
        return true;
    }

    const auto root = nlohmann::json::parse(projectData, nullptr, false);
    if (!root.is_object()) return false;

    pm->clearProjectNodes();
    const std::string version = root.value("version", std::string{});
    pm->setCurrentProjectName(root.value("projectName", std::string("Untitled")));
    pm->setProjectBaseDir(root.value("projectBaseDir", std::string{}));

    presetMgr->getPresets().clear();

    if (version == "2.0.0") {
        presetMgr->setActivePresetIndex(root.value("activePresetIndex", 0));
        if (root.contains("presets") && root["presets"].is_array()) {
            for (const auto& pObj : root["presets"]) {
                if (!pObj.is_object()) continue;
                PresetManager::Preset p;
                p.name = pObj.value("name", std::string("Init"));
                p.state = pObj.contains("state") && pObj["state"].is_object()
                    ? pObj["state"]
                    : nlohmann::json::object();
                presetMgr->getPresets().push_back(std::move(p));
            }
        }
        if (presetMgr->getPresets().empty()) {
            presetMgr->clear();
        }
        const int activeIdx = presetMgr->getActivePresetIndex();
        if (activeIdx >= 0 && activeIdx < presetMgr->getPresetCount()) {
            deserializeState(pm, presetMgr->getPresets()[static_cast<size_t>(activeIdx)].state);
        }
    } else if (root.contains("audio") || root.contains("ui") || root.contains("graph")) {
        // Legacy single-preset format fallback
        presetMgr->clear();
        deserializeState(pm, root);
    } else {
        presetMgr->clear();
    }

    pm->setDirty(false);
    return true;
}

std::string ProjectSerializer::saveProject(ProjectManager* pm) {
    PresetManager* presetMgr = pm->getPresetManager();
    const int activeIdx = presetMgr->getActivePresetIndex();
    if (activeIdx >= 0 && activeIdx < presetMgr->getPresetCount()) {
        presetMgr->getPresets()[static_cast<size_t>(activeIdx)].state = serializeState(pm);
    }

    nlohmann::json presetsArray = nlohmann::json::array();
    for (const auto& p : presetMgr->getPresets()) {
        presetsArray.push_back({
            {"name", p.name},
            {"state", p.state.is_object() ? p.state : nlohmann::json::object()}
        });
    }

    nlohmann::json root = {
        {"version", "2.0.0"},
        {"projectName", pm->getCurrentProjectName()},
        {"projectBaseDir", pm->getProjectBaseDir()},
        {"activePresetIndex", activeIdx},
        {"presets", std::move(presetsArray)}
    };

    return root.dump(2);
}

nlohmann::json ProjectSerializer::serializeState(const ProjectManager* pm) {
    return {
        {"audio", AudioStateSerializer::serialize(pm->getAudioState())},
        {"ui", UiStateSerializer::serialize(pm)},
        {"graph", GraphSerializer::serialize(pm)}
    };
}

void ProjectSerializer::deserializeState(ProjectManager* pm, const nlohmann::json& json) {
    if (!json.is_object()) return;
    if (json.contains("audio") && json["audio"].is_object()) {
        AudioStateSerializer::deserialize(pm->getAudioState(), json["audio"]);
    }
    if (json.contains("ui") && json["ui"].is_object()) {
        UiStateSerializer::deserialize(pm, json["ui"]);
    }
    if (json.contains("graph") && json["graph"].is_object()) {
        GraphSerializer::deserialize(pm, json["graph"]);
    }

    // Legacy v1 -> v2 auto-migration: guarantee MasterOutputNode exists and synthesize edges when absent
    const bool hadMaster = !pm->getMasterNodeId().isNull();
    const ds::Uuid masterId = pm->ensureMasterNode();
    if (!hadMaster && pm->getAllConnections().empty()) {
        const auto masterFx = pm->getAudioState()->getMasterEffects();
        ds::Uuid tailEntry = masterId;
        ds::Uuid prevFx;
        for (const ds::Uuid& fxId : masterFx) {
            if (!pm->getNode(fxId)) continue;
            if (tailEntry == masterId) tailEntry = fxId;
            if (!prevFx.isNull()) {
                pm->addConnection(Connection{prevFx, "audio_out", fxId, "audio_in", {}});
            }
            prevFx = fxId;
        }
        if (!prevFx.isNull()) {
            pm->addConnection(Connection{prevFx, "audio_out", masterId, "audio_in", {}});
        }

        auto chainInsertsAndRoute = [&](const ds::Uuid& startId,
                                        const std::vector<ds::Uuid>& inserts,
                                        const ds::Uuid& targetBusId) {
            ds::Uuid cur = startId;
            for (const ds::Uuid& fxId : inserts) {
                if (!pm->getNode(fxId)) continue;
                pm->addConnection(Connection{cur, "audio_out", fxId, "audio_in", {}});
                cur = fxId;
            }
            const ds::Uuid destId = !targetBusId.isNull() ? targetBusId : tailEntry;
            pm->addConnection(Connection{cur, "audio_out", destId, "audio_in", {}});
        };

        std::vector<ds::Uuid> groupIds, busIds;
        for (const auto& [nid, nptr] : pm->getAllNodes()) {
            if (!nptr) continue;
            if (nptr->type == "SampleGroup") groupIds.push_back(nid);
            else if (nptr->type == "Bus") busIds.push_back(nid);
        }
        for (const ds::Uuid& gid : groupIds) {
            if (auto* sg = static_cast<SampleGroup*>(pm->getNode(gid))) {
                chainInsertsAndRoute(gid, sg->insertEffects, sg->outputBusId);
            }
        }
        for (const ds::Uuid& bid : busIds) {
            if (auto* bus = static_cast<BusNode*>(pm->getNode(bid))) {
                chainInsertsAndRoute(bid, bus->insertEffects, bus->outputBusId);
            }
        }
    }
}
