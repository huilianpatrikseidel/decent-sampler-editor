#pragma once

#include <memory>
#include <vector>

#include "common/UndoStack.h"
#include "common/Uuid.h"
#include "core/CoreLibExport.h"
#include "core/ProjectManager.h"

class CORELIB_EXPORT RemoveNodeCommand : public ds::UndoCommand {
public:
    RemoveNodeCommand(ProjectManager* pm, const ds::Uuid& nodeId);

    void undo() override;
    void redo() override;

private:
    struct InsertOwnerBackup {
        ds::Uuid ownerId;
        std::vector<ds::Uuid> insertEffects;
    };

    ProjectManager* m_pm;
    ds::Uuid m_nodeId;
    Point2D m_savedPos{};
    std::unique_ptr<Node> m_savedNode;
    std::vector<Connection> m_orphanedConnections;
    std::vector<ds::Uuid> m_savedMasterEffects;
    bool m_hadMasterEffect{false};
    std::vector<InsertOwnerBackup> m_savedInsertOwners;
    std::vector<ds::Uuid> m_savedOutputBusReferrers;
    std::vector<ds::Uuid> m_savedUiTargetComponents;
};
