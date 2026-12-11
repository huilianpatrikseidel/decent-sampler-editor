#include "ZoneCommands.h"

#include <algorithm>
#include <functional>

AddZoneCommand::AddZoneCommand(ProjectManager* pm, const ds::Uuid& sgId, const Zone& zone)
    : ds::UndoCommand("Add Zone"), m_pm(pm), m_sgId(sgId), m_zone(zone) {}
void AddZoneCommand::undo() {
    Node* n = m_pm->getNode(m_sgId);
    if (n && n->type == "SampleGroup") {
        auto* sg = static_cast<SampleGroup*>(n);
        if (!sg->zones.empty()) sg->zones.pop_back();
        m_pm->setNodeModified(m_sgId, "zones");
    }
}
void AddZoneCommand::redo() {
    Node* n = m_pm->getNode(m_sgId);
    if (n && n->type == "SampleGroup") {
        static_cast<SampleGroup*>(n)->zones.push_back(m_zone);
        m_pm->setNodeModified(m_sgId, "zones");
    }
}

AddMultipleZonesCommand::AddMultipleZonesCommand(ProjectManager* pm, const ds::Uuid& sgId,
                                                 const std::vector<Zone>& zones)
    : ds::UndoCommand("Auto-Map " + std::to_string(zones.size()) + " Zones"),
      m_pm(pm), m_sgId(sgId), m_zones(zones) {}
void AddMultipleZonesCommand::redo() {
    Node* n = m_pm->getNode(m_sgId);
    if (!n || n->type != "SampleGroup") return;
    auto* sg = static_cast<SampleGroup*>(n);
    m_startIndex = static_cast<int>(sg->zones.size());
    sg->zones.insert(sg->zones.end(), m_zones.begin(), m_zones.end());
    m_pm->setNodeModified(m_sgId, "zones");
}
void AddMultipleZonesCommand::undo() {
    if (m_startIndex < 0) return;
    Node* n = m_pm->getNode(m_sgId);
    if (!n || n->type != "SampleGroup") return;
    auto* sg = static_cast<SampleGroup*>(n);
    if (static_cast<size_t>(m_startIndex) + m_zones.size() <= sg->zones.size()) {
        sg->zones.erase(sg->zones.begin() + m_startIndex,
                        sg->zones.begin() + m_startIndex + static_cast<std::ptrdiff_t>(m_zones.size()));
    }
    m_pm->setNodeModified(m_sgId, "zones");
}

RemoveZoneCommand::RemoveZoneCommand(ProjectManager* pm, const ds::Uuid& sgId, int zoneIndex)
    : ds::UndoCommand("Remove Zone"), m_pm(pm), m_sgId(sgId), m_zoneIndex(zoneIndex) {}
void RemoveZoneCommand::undo() {
    Node* n = m_pm->getNode(m_sgId);
    if (!n || n->type != "SampleGroup") return;
    auto* sg = static_cast<SampleGroup*>(n);
    if (m_zoneIndex >= 0 && m_zoneIndex <= static_cast<int>(sg->zones.size())) {
        sg->zones.insert(sg->zones.begin() + m_zoneIndex, m_savedZone);
        m_pm->setNodeModified(m_sgId, "zones");
    }
}
void RemoveZoneCommand::redo() {
    Node* n = m_pm->getNode(m_sgId);
    if (!n || n->type != "SampleGroup") return;
    auto* sg = static_cast<SampleGroup*>(n);
    if (m_zoneIndex >= 0 && m_zoneIndex < static_cast<int>(sg->zones.size())) {
        m_savedZone = sg->zones[static_cast<size_t>(m_zoneIndex)];
        sg->zones.erase(sg->zones.begin() + m_zoneIndex);
        m_pm->setNodeModified(m_sgId, "zones");
    }
}

ModifyZoneCommand::ModifyZoneCommand(ProjectManager* pm, const ds::Uuid& sgId, int zoneIndex,
                                     const Zone& oldZone, const Zone& newZone)
    : ds::UndoCommand("Modify Zone"), m_pm(pm), m_sgId(sgId),
      m_zoneIndex(zoneIndex), m_oldZone(oldZone), m_newZone(newZone) {}
void ModifyZoneCommand::undo() {
    Node* n = m_pm->getNode(m_sgId);
    if (n && n->type == "SampleGroup") {
        auto* sg = static_cast<SampleGroup*>(n);
        if (m_zoneIndex >= 0 && m_zoneIndex < static_cast<int>(sg->zones.size())) {
            sg->zones[static_cast<size_t>(m_zoneIndex)] = m_oldZone;
            m_pm->setNodeModified(m_sgId, "zones");
        }
    }
}
void ModifyZoneCommand::redo() {
    Node* n = m_pm->getNode(m_sgId);
    if (n && n->type == "SampleGroup") {
        auto* sg = static_cast<SampleGroup*>(n);
        if (m_zoneIndex >= 0 && m_zoneIndex < static_cast<int>(sg->zones.size())) {
            sg->zones[static_cast<size_t>(m_zoneIndex)] = m_newZone;
            m_pm->setNodeModified(m_sgId, "zones");
        }
    }
}
bool ModifyZoneCommand::mergeWith(const ds::UndoCommand* command) {
    if (!command || command->id() != id()) return false;
    const auto* cmd = static_cast<const ModifyZoneCommand*>(command);
    if (cmd->m_sgId != m_sgId || cmd->m_zoneIndex != m_zoneIndex) return false;
    m_newZone = cmd->m_newZone;
    return true;
}

ModifyMultipleZonesCommand::ModifyMultipleZonesCommand(ProjectManager* pm, const ds::Uuid& sgId,
                                                       const std::vector<int>& indices,
                                                       const std::vector<Zone>& oldZones,
                                                       const std::vector<Zone>& newZones)
    : ds::UndoCommand("Modify " + std::to_string(indices.size()) + " Zones"),
      m_pm(pm), m_sgId(sgId), m_indices(indices), m_oldZones(oldZones), m_newZones(newZones) {}
void ModifyMultipleZonesCommand::undo() {
    Node* n = m_pm->getNode(m_sgId);
    if (!n || n->type != "SampleGroup") return;
    auto* sg = static_cast<SampleGroup*>(n);
    for (size_t i = 0; i < m_indices.size() && i < m_oldZones.size(); ++i) {
        if (m_indices[i] >= 0 && m_indices[i] < static_cast<int>(sg->zones.size())) {
            sg->zones[static_cast<size_t>(m_indices[i])] = m_oldZones[i];
        }
    }
    m_pm->setNodeModified(m_sgId, "zones");
}
void ModifyMultipleZonesCommand::redo() {
    Node* n = m_pm->getNode(m_sgId);
    if (!n || n->type != "SampleGroup") return;
    auto* sg = static_cast<SampleGroup*>(n);
    for (size_t i = 0; i < m_indices.size() && i < m_newZones.size(); ++i) {
        if (m_indices[i] >= 0 && m_indices[i] < static_cast<int>(sg->zones.size())) {
            sg->zones[static_cast<size_t>(m_indices[i])] = m_newZones[i];
        }
    }
    m_pm->setNodeModified(m_sgId, "zones");
}

RemoveMultipleZonesCommand::RemoveMultipleZonesCommand(ProjectManager* pm, const ds::Uuid& sgId,
                                                       const std::vector<int>& indices)
    : ds::UndoCommand("Remove " + std::to_string(indices.size()) + " Zones"),
      m_pm(pm), m_sgId(sgId), m_indices(indices) {
    std::sort(m_indices.begin(), m_indices.end(), std::greater<int>());
}
void RemoveMultipleZonesCommand::undo() {
    Node* n = m_pm->getNode(m_sgId);
    if (!n || n->type != "SampleGroup") return;
    auto* sg = static_cast<SampleGroup*>(n);
    // Re-insert in reverse of descending removal order (ascending indices!)
    for (size_t k = m_indices.size(); k-- > 0;) {
        if (k < m_savedZones.size()) {
            const int idx = std::clamp(m_indices[k], 0, static_cast<int>(sg->zones.size()));
            sg->zones.insert(sg->zones.begin() + idx, m_savedZones[k]);
        }
    }
    m_pm->setNodeModified(m_sgId, "zones");
}
void RemoveMultipleZonesCommand::redo() {
    Node* n = m_pm->getNode(m_sgId);
    if (!n || n->type != "SampleGroup") return;
    auto* sg = static_cast<SampleGroup*>(n);
    m_savedZones.clear();
    for (int idx : m_indices) {
        if (idx >= 0 && idx < static_cast<int>(sg->zones.size())) {
            m_savedZones.push_back(sg->zones[static_cast<size_t>(idx)]);
            sg->zones.erase(sg->zones.begin() + idx);
        }
    }
    m_pm->setNodeModified(m_sgId, "zones");
}
