#pragma once

#include <memory>
#include <string>
#include <vector>

#include "common/Signal.h"

namespace ds {

/// Pure C++20 undoable command replacing QUndoCommand.
class UndoCommand {
public:
    explicit UndoCommand(std::string text = {}) : m_text(std::move(text)) {}
    virtual ~UndoCommand() = default;

    virtual void undo() = 0;
    virtual void redo() = 0;
    [[nodiscard]] virtual int id() const noexcept { return -1; }
    virtual bool mergeWith(const UndoCommand* /*other*/) { return false; }

    [[nodiscard]] const std::string& text() const noexcept { return m_text; }
    void setText(std::string text) { m_text = std::move(text); }

private:
    std::string m_text;
};

/// Pure C++20 undo/redo history stack replacing QUndoStack (supports macros, merging, clean state).
class UndoStack {
public:
    UndoStack();
    ~UndoStack();

    UndoStack(const UndoStack&) = delete;
    UndoStack& operator=(const UndoStack&) = delete;

    /// Takes ownership of cmd, executes cmd->redo(), and pushes onto the stack (or merges with top).
    void push(std::unique_ptr<UndoCommand> cmd);
    /// Convenience overload accepting raw pointer (matches legacy QUndoStack::push(new Cmd(...)) ergonomics).
    void push(UndoCommand* cmd) { push(std::unique_ptr<UndoCommand>(cmd)); }

    void undo();
    void redo();
    void clear();

    void beginMacro(std::string text);
    void endMacro();

    void setClean();
    [[nodiscard]] bool isClean() const noexcept { return m_index == m_cleanIndex; }
    [[nodiscard]] bool canUndo() const noexcept { return m_index > 0; }
    [[nodiscard]] bool canRedo() const noexcept { return m_index < m_commands.size(); }

    [[nodiscard]] size_t count() const noexcept { return m_commands.size(); }
    [[nodiscard]] size_t index() const noexcept { return m_index; }
    [[nodiscard]] std::string undoText() const;
    [[nodiscard]] std::string redoText() const;

    void setUndoLimit(size_t limit) noexcept { m_undoLimit = limit; }
    [[nodiscard]] size_t undoLimit() const noexcept { return m_undoLimit; }

    Signal<bool> onCleanChanged;
    Signal<bool> onCanUndoChanged;
    Signal<bool> onCanRedoChanged;
    Signal<size_t> onIndexChanged;

private:
    struct MacroCommand;

    void notifyStateChanges(bool prevClean, bool prevCanUndo, bool prevCanRedo);

    std::vector<std::unique_ptr<UndoCommand>> m_commands;
    size_t m_index{0};
    size_t m_cleanIndex{0};
    size_t m_undoLimit{200};

    std::vector<std::unique_ptr<MacroCommand>> m_macroStack;
};

} // namespace ds
