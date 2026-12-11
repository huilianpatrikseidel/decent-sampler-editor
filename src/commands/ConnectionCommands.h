#pragma once

#include "common/UndoStack.h"
#include "core/CoreLibExport.h"
#include "core/ProjectManager.h"

class CORELIB_EXPORT AddConnectionCommand : public ds::UndoCommand {
public:
    AddConnectionCommand(ProjectManager* pm, const Connection& conn);
    void undo() override;
    void redo() override;

private:
    ProjectManager* m_pm;
    Connection m_conn;
};

class CORELIB_EXPORT RemoveConnectionCommand : public ds::UndoCommand {
public:
    RemoveConnectionCommand(ProjectManager* pm, const Connection& conn);
    void undo() override;
    void redo() override;

private:
    ProjectManager* m_pm;
    Connection m_conn;
};

class CORELIB_EXPORT ModifyConnectionParamsCommand : public ds::UndoCommand {
public:
    ModifyConnectionParamsCommand(ProjectManager* pm, Connection conn,
                                  ModConnectionParams oldParams, ModConnectionParams newParams);
    void undo() override;
    void redo() override;

private:
    ProjectManager* m_pm;
    Connection m_conn;
    ModConnectionParams m_oldParams;
    ModConnectionParams m_newParams;
};
