#pragma once

#include <nlohmann/json.hpp>
#include <string>

#include "common/UndoStack.h"
#include "common/Uuid.h"
#include "core/ProjectManager.h"

class ModifyZonePropertyCommand : public ds::UndoCommand {
public:
    ModifyZonePropertyCommand(ProjectManager* pm, const ds::Uuid& sgId, int zoneIndex,
                              std::string propertyName, nlohmann::json oldValue, nlohmann::json newValue)
        : ds::UndoCommand("Modify Zone " + std::to_string(zoneIndex) + " " + propertyName),
          m_pm(pm),
          m_sgId(sgId),
          m_zoneIndex(zoneIndex),
          m_propertyName(std::move(propertyName)),
          m_oldValue(std::move(oldValue)),
          m_newValue(std::move(newValue)) {}

    void undo() override { applyValue(m_oldValue); }
    void redo() override { applyValue(m_newValue); }

private:
    void applyValue(const nlohmann::json& value) {
        Node* node = m_pm->getNode(m_sgId);
        if (!node || node->type != "SampleGroup") return;
        auto* sg = static_cast<SampleGroup*>(node);
        if (m_zoneIndex < 0 || m_zoneIndex >= static_cast<int>(sg->zones.size())) return;

        Zone& z = sg->zones[static_cast<size_t>(m_zoneIndex)];
        if (m_propertyName == "loNote") z.loNote = value.get<int>();
        else if (m_propertyName == "hiNote") z.hiNote = value.get<int>();
        else if (m_propertyName == "rootNote") z.rootNote = value.get<int>();
        else if (m_propertyName == "loVel") z.loVel = value.get<int>();
        else if (m_propertyName == "hiVel") z.hiVel = value.get<int>();
        else if (m_propertyName == "seqPosition") z.seqPosition = value.get<int>();
        else if (m_propertyName == "keySwitchNote") z.keySwitchNote = value.get<int>();
        else if (m_propertyName == "samplePath") z.samplePath = value.get<std::string>();
        else if (m_propertyName == "micLayer") z.micLayer = value.get<std::string>();
        else if (m_propertyName == "tuning") z.tuning = value.get<double>();
        else if (m_propertyName == "volume") z.volume = value.get<double>();
        else if (m_propertyName == "pan") z.pan = value.get<double>();
        else if (m_propertyName == "sampleStart") z.sampleStart = value.get<long long>();
        else if (m_propertyName == "sampleEnd") z.sampleEnd = value.get<long long>();
        else if (m_propertyName == "loopEnabled") z.loopEnabled = value.get<bool>();
        else if (m_propertyName == "loopStart") z.loopStart = value.get<long long>();
        else if (m_propertyName == "loopEnd") z.loopEnd = value.get<long long>();
        else if (m_propertyName == "loopCrossfade") z.loopCrossfade = value.get<long long>();
        else if (m_propertyName == "useLocalAmpEnv") z.useLocalAmpEnv = value.get<bool>();
        else if (m_propertyName == "ampEnv") z.ampEnv = ADSR::fromJson(value);

        m_pm->setNodeModified(m_sgId, "zones");
    }

    ProjectManager* m_pm;
    ds::Uuid m_sgId;
    int m_zoneIndex;
    std::string m_propertyName;
    nlohmann::json m_oldValue;
    nlohmann::json m_newValue;
};
