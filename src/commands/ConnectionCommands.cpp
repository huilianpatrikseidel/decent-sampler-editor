#include "ConnectionCommands.h"

AddConnectionCommand::AddConnectionCommand(ProjectManager* pm, const Connection& conn)
    : ds::UndoCommand("Connect Nodes"), m_pm(pm), m_conn(conn) {}

void AddConnectionCommand::undo() {
    m_pm->removeConnection(m_conn);
}

void AddConnectionCommand::redo() {
    m_pm->addConnection(m_conn);
}

RemoveConnectionCommand::RemoveConnectionCommand(ProjectManager* pm, const Connection& conn)
    : ds::UndoCommand("Disconnect Nodes"), m_pm(pm), m_conn(conn) {}

void RemoveConnectionCommand::undo() {
    m_pm->addConnection(m_conn);
}

void RemoveConnectionCommand::redo() {
    m_pm->removeConnection(m_conn);
}

ModifyConnectionParamsCommand::ModifyConnectionParamsCommand(ProjectManager* pm, Connection conn,
                                                             ModConnectionParams oldParams, ModConnectionParams newParams)
    : ds::UndoCommand("Edit Connection"),
      m_pm(pm),
      m_conn(std::move(conn)),
      m_oldParams(std::move(oldParams)),
      m_newParams(std::move(newParams)) {}

void ModifyConnectionParamsCommand::undo() {
    m_pm->updateConnectionParams(m_conn, m_oldParams);
}

void ModifyConnectionParamsCommand::redo() {
    m_pm->updateConnectionParams(m_conn, m_newParams);
}
