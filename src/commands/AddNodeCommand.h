#pragma once

#include <memory>

#include "common/UndoStack.h"
#include "common/Uuid.h"
#include "core/CoreLibExport.h"
#include "core/ProjectManager.h"

class CORELIB_EXPORT AddNodeCommand : public ds::UndoCommand {
public:
    AddNodeCommand(ProjectManager* manager, std::unique_ptr<Node> node, const Point2D& pos);

    void undo() override;
    void redo() override;

private:
    ProjectManager* m_manager;
    std::unique_ptr<Node> m_node;
    ds::Uuid m_nodeId;
    Point2D m_pos;
};
