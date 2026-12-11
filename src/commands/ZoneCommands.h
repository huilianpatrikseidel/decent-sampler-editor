#pragma once

#include <vector>

#include "common/UndoStack.h"
#include "common/Uuid.h"
#include "core/CoreLibExport.h"
#include "core/ProjectManager.h"

class CORELIB_EXPORT AddZoneCommand : public ds::UndoCommand {
public:
    AddZoneCommand(ProjectManager* pm, const ds::Uuid& sgId, const Zone& zone);
    void undo() override;
    void redo() override;

private:
    ProjectManager* m_pm;
    ds::Uuid m_sgId;
    Zone m_zone;
};

class CORELIB_EXPORT AddMultipleZonesCommand : public ds::UndoCommand {
public:
    AddMultipleZonesCommand(ProjectManager* pm, const ds::Uuid& sgId, const std::vector<Zone>& zones);
    void undo() override;
    void redo() override;

private:
    ProjectManager* m_pm;
    ds::Uuid m_sgId;
    std::vector<Zone> m_zones;
    int m_startIndex = -1;
};

class CORELIB_EXPORT RemoveZoneCommand : public ds::UndoCommand {
public:
    RemoveZoneCommand(ProjectManager* pm, const ds::Uuid& sgId, int zoneIndex);
    void undo() override;
    void redo() override;

private:
    ProjectManager* m_pm;
    ds::Uuid m_sgId;
    int m_zoneIndex;
    Zone m_savedZone;
};

class CORELIB_EXPORT ModifyZoneCommand : public ds::UndoCommand {
public:
    ModifyZoneCommand(ProjectManager* pm, const ds::Uuid& sgId, int zoneIndex,
                      const Zone& oldZone, const Zone& newZone);
    void undo() override;
    void redo() override;
    bool mergeWith(const ds::UndoCommand* command) override;
    [[nodiscard]] int id() const noexcept override { return 15; }

private:
    ProjectManager* m_pm;
    ds::Uuid m_sgId;
    int m_zoneIndex;
    Zone m_oldZone;
    Zone m_newZone;
};

class CORELIB_EXPORT ModifyMultipleZonesCommand : public ds::UndoCommand {
public:
    ModifyMultipleZonesCommand(ProjectManager* pm, const ds::Uuid& sgId,
                               const std::vector<int>& indices,
                               const std::vector<Zone>& oldZones,
                               const std::vector<Zone>& newZones);
    void undo() override;
    void redo() override;

private:
    ProjectManager* m_pm;
    ds::Uuid m_sgId;
    std::vector<int> m_indices;
    std::vector<Zone> m_oldZones;
    std::vector<Zone> m_newZones;
};

class CORELIB_EXPORT RemoveMultipleZonesCommand : public ds::UndoCommand {
public:
    RemoveMultipleZonesCommand(ProjectManager* pm, const ds::Uuid& sgId, const std::vector<int>& indices);
    void undo() override;
    void redo() override;

private:
    ProjectManager* m_pm;
    ds::Uuid m_sgId;
    std::vector<int> m_indices;
    std::vector<Zone> m_savedZones;
};
