#pragma once

#include <nlohmann/json.hpp>
#include <string>

#include "common/UndoStack.h"
#include "common/Uuid.h"
#include "core/CoreLibExport.h"
#include "core/ProjectManager.h"

class CORELIB_EXPORT ModifyPropertyCommand : public ds::UndoCommand {
public:
    ModifyPropertyCommand(ProjectManager* pm, const ds::Uuid& nodeId, const std::string& propertyPath,
                          nlohmann::json oldVal, nlohmann::json newVal);
    void undo() override;
    void redo() override;
    bool mergeWith(const ds::UndoCommand* command) override;
    [[nodiscard]] int id() const noexcept override { return 2; }

private:
    ProjectManager* m_pm;
    ds::Uuid m_nodeId;
    std::string m_propertyPath;
    nlohmann::json m_oldVal;
    nlohmann::json m_newVal;

    void applyValue(const nlohmann::json& val);
};

class CORELIB_EXPORT AddLfoCommand : public ds::UndoCommand {
public:
    AddLfoCommand(ProjectManager* pm, const LFO& lfo);
    void undo() override;
    void redo() override;
    [[nodiscard]] int id() const noexcept override { return 3; }

private:
    ProjectManager* m_pm;
    LFO m_lfo;
};

class CORELIB_EXPORT RemoveLfoCommand : public ds::UndoCommand {
public:
    RemoveLfoCommand(ProjectManager* pm, const LFO& lfo);
    void undo() override;
    void redo() override;
    [[nodiscard]] int id() const noexcept override { return 4; }

private:
    ProjectManager* m_pm;
    LFO m_lfo;
};

class CORELIB_EXPORT ModifyLfoCommand : public ds::UndoCommand {
public:
    ModifyLfoCommand(ProjectManager* pm, const ds::Uuid& lfoId, const LFO& oldLfo, const LFO& newLfo);
    void undo() override;
    void redo() override;
    bool mergeWith(const ds::UndoCommand* command) override;
    [[nodiscard]] int id() const noexcept override { return 5; }

private:
    ProjectManager* m_pm;
    ds::Uuid m_lfoId;
    LFO m_oldLfo;
    LFO m_newLfo;
};

class CORELIB_EXPORT SetMasterEffectsCommand : public ds::UndoCommand {
public:
    SetMasterEffectsCommand(ProjectManager* pm, std::vector<ds::Uuid> oldFx, std::vector<ds::Uuid> newFx);
    void undo() override;
    void redo() override;

private:
    ProjectManager* m_pm;
    std::vector<ds::Uuid> m_oldFx;
    std::vector<ds::Uuid> m_newFx;
};

class CORELIB_EXPORT SetGlobalAudioParamCommand : public ds::UndoCommand {
public:
    SetGlobalAudioParamCommand(ProjectManager* pm, std::string prop, double oldVal, double newVal);
    void undo() override;
    void redo() override;
    bool mergeWith(const ds::UndoCommand* command) override;
    [[nodiscard]] int id() const noexcept override { return 6; }

private:
    void applyValue(double v);

    ProjectManager* m_pm;
    std::string m_prop;
    double m_oldVal;
    double m_newVal;
};

class CORELIB_EXPORT AddMacroCommand : public ds::UndoCommand {
public:
    AddMacroCommand(ProjectManager* pm, const GlobalMacro& macro);
    void undo() override;
    void redo() override;

private:
    ProjectManager* m_pm;
    GlobalMacro m_macro;
};

class CORELIB_EXPORT RemoveMacroCommand : public ds::UndoCommand {
public:
    RemoveMacroCommand(ProjectManager* pm, const GlobalMacro& macro);
    void undo() override;
    void redo() override;

private:
    ProjectManager* m_pm;
    GlobalMacro m_macro;
};

class CORELIB_EXPORT ModifyMacroCommand : public ds::UndoCommand {
public:
    ModifyMacroCommand(ProjectManager* pm, const ds::Uuid& macroId,
                       const GlobalMacro& oldMacro, const GlobalMacro& newMacro);
    void undo() override;
    void redo() override;
    bool mergeWith(const ds::UndoCommand* command) override;
    [[nodiscard]] int id() const noexcept override { return 7; }

private:
    ProjectManager* m_pm;
    ds::Uuid m_macroId;
    GlobalMacro m_oldMacro;
    GlobalMacro m_newMacro;
};

class CORELIB_EXPORT SetNoteSequencesCommand : public ds::UndoCommand {
public:
    SetNoteSequencesCommand(ProjectManager* pm,
                            std::vector<NoteSequence> oldSeqs,
                            std::vector<NoteSequence> newSeqs);
    void undo() override;
    void redo() override;

private:
    ProjectManager* m_pm;
    std::vector<NoteSequence> m_oldSeqs;
    std::vector<NoteSequence> m_newSeqs;
};
