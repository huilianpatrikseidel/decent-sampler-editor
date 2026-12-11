#pragma once

#include "common/UndoStack.h"
#include "common/Uuid.h"
#include "core/CoreLibExport.h"
#include "core/ProjectManager.h"

class CORELIB_EXPORT MoveNodeCommand : public ds::UndoCommand {
public:
    MoveNodeCommand(ProjectManager* pm, const ds::Uuid& nodeId, const Point2D& oldPos, const Point2D& newPos);

    void undo() override;
    void redo() override;
    bool mergeWith(const ds::UndoCommand* command) override;
    [[nodiscard]] int id() const noexcept override { return 1; }

private:
    ProjectManager* m_pm;
    ds::Uuid m_nodeId;
    Point2D m_oldPos;
    Point2D m_newPos;
};
