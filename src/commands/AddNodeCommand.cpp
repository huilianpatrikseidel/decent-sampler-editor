#include "AddNodeCommand.h"

AddNodeCommand::AddNodeCommand(ProjectManager* manager, std::unique_ptr<Node> node, const Point2D& pos)
    : m_manager(manager), m_node(std::move(node)), m_pos(pos) {
    if (m_node) {
        m_nodeId = m_node->id;
        setText("Add " + m_node->type);
    }
}

void AddNodeCommand::undo() {
    m_node = m_manager->removeNode(m_nodeId);
}

void AddNodeCommand::redo() {
    if (m_node) {
        m_manager->addNode(std::move(m_node));
        m_manager->setNodePosition(m_nodeId, m_pos.x, m_pos.y);
    }
}
