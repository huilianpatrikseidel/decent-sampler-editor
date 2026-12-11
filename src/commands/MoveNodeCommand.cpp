#include "MoveNodeCommand.h"

MoveNodeCommand::MoveNodeCommand(ProjectManager* pm, const ds::Uuid& nodeId,
                                 const Point2D& oldPos, const Point2D& newPos)
    : ds::UndoCommand("Move Node"), m_pm(pm), m_nodeId(nodeId), m_oldPos(oldPos), m_newPos(newPos) {}

void MoveNodeCommand::undo() {
    m_pm->setNodePosition(m_nodeId, m_oldPos.x, m_oldPos.y);
    m_pm->setNodeModified(m_nodeId, "position");
}

void MoveNodeCommand::redo() {
    m_pm->setNodePosition(m_nodeId, m_newPos.x, m_newPos.y);
    m_pm->setNodeModified(m_nodeId, "position");
}

bool MoveNodeCommand::mergeWith(const ds::UndoCommand* command) {
    if (!command || command->id() != id()) return false;
    const auto* cmd = static_cast<const MoveNodeCommand*>(command);
    if (cmd->m_nodeId != m_nodeId) return false;
    m_newPos = cmd->m_newPos;
    return true;
}
