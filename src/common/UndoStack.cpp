#include "common/UndoStack.h"

#include <limits>

namespace ds {

struct UndoStack::MacroCommand final : public UndoCommand {
    explicit MacroCommand(std::string text) : UndoCommand(std::move(text)) {}

    std::vector<std::unique_ptr<UndoCommand>> children;

    void undo() override {
        for (auto it = children.rbegin(); it != children.rend(); ++it) {
            if (*it) (*it)->undo();
        }
    }

    void redo() override {
        for (auto& c : children) {
            if (c) c->redo();
        }
    }
};

UndoStack::UndoStack() = default;
UndoStack::~UndoStack() = default;

void UndoStack::push(std::unique_ptr<UndoCommand> cmd) {
    if (!cmd) return;

    if (!m_macroStack.empty()) {
        cmd->redo();
        m_macroStack.back()->children.push_back(std::move(cmd));
        return;
    }

    const bool prevClean = isClean();
    const bool prevCanUndo = canUndo();
    const bool prevCanRedo = canRedo();

    cmd->redo();

    // Truncate redo branch
    if (m_index < m_commands.size()) {
        if (m_cleanIndex > m_index) {
            m_cleanIndex = std::numeric_limits<size_t>::max();
        }
        m_commands.resize(m_index);
    }

    // Attempt merge with previous command if non-clean or same ID
    bool merged = false;
    if (m_index > 0 && cmd->id() != -1 && m_commands[m_index - 1]->id() == cmd->id() &&
        m_cleanIndex != m_index) {
        if (m_commands[m_index - 1]->mergeWith(cmd.get())) {
            merged = true;
        }
    }

    if (!merged) {
        m_commands.push_back(std::move(cmd));
        m_index = m_commands.size();

        if (m_undoLimit > 0 && m_commands.size() > m_undoLimit) {
            const size_t excess = m_commands.size() - m_undoLimit;
            m_commands.erase(m_commands.begin(), m_commands.begin() + static_cast<std::ptrdiff_t>(excess));
            m_index = (m_index > excess) ? (m_index - excess) : 0;
            if (m_cleanIndex != std::numeric_limits<size_t>::max()) {
                m_cleanIndex = (m_cleanIndex >= excess) ? (m_cleanIndex - excess) : std::numeric_limits<size_t>::max();
            }
        }
    }

    notifyStateChanges(prevClean, prevCanUndo, prevCanRedo);
}

void UndoStack::undo() {
    if (!canUndo()) return;
    const bool prevClean = isClean();
    const bool prevCanUndo = canUndo();
    const bool prevCanRedo = canRedo();

    --m_index;
    m_commands[m_index]->undo();

    notifyStateChanges(prevClean, prevCanUndo, prevCanRedo);
}

void UndoStack::redo() {
    if (!canRedo()) return;
    const bool prevClean = isClean();
    const bool prevCanUndo = canUndo();
    const bool prevCanRedo = canRedo();

    m_commands[m_index]->redo();
    ++m_index;

    notifyStateChanges(prevClean, prevCanUndo, prevCanRedo);
}

void UndoStack::clear() {
    const bool prevClean = isClean();
    const bool prevCanUndo = canUndo();
    const bool prevCanRedo = canRedo();

    m_commands.clear();
    m_macroStack.clear();
    m_index = 0;
    m_cleanIndex = 0;

    notifyStateChanges(prevClean, prevCanUndo, prevCanRedo);
}

void UndoStack::beginMacro(std::string text) {
    m_macroStack.push_back(std::make_unique<MacroCommand>(std::move(text)));
}

void UndoStack::endMacro() {
    if (m_macroStack.empty()) return;
    auto macro = std::move(m_macroStack.back());
    m_macroStack.pop_back();
    if (macro->children.empty()) return;

    if (!m_macroStack.empty()) {
        m_macroStack.back()->children.push_back(std::move(macro));
        return;
    }

    // Children already had redo() called when pushed inside the macro.
    const bool prevClean = isClean();
    const bool prevCanUndo = canUndo();
    const bool prevCanRedo = canRedo();

    if (m_index < m_commands.size()) {
        if (m_cleanIndex > m_index) {
            m_cleanIndex = std::numeric_limits<size_t>::max();
        }
        m_commands.resize(m_index);
    }
    m_commands.push_back(std::move(macro));
    m_index = m_commands.size();

    notifyStateChanges(prevClean, prevCanUndo, prevCanRedo);
}

void UndoStack::setClean() {
    const bool prevClean = isClean();
    m_cleanIndex = m_index;
    if (prevClean != isClean()) {
        onCleanChanged.emit(isClean());
    }
}

std::string UndoStack::undoText() const {
    return canUndo() ? m_commands[m_index - 1]->text() : std::string{};
}

std::string UndoStack::redoText() const {
    return canRedo() ? m_commands[m_index]->text() : std::string{};
}

void UndoStack::notifyStateChanges(bool prevClean, bool prevCanUndo, bool prevCanRedo) {
    onIndexChanged.emit(m_index);
    if (prevClean != isClean()) onCleanChanged.emit(isClean());
    if (prevCanUndo != canUndo()) onCanUndoChanged.emit(canUndo());
    if (prevCanRedo != canRedo()) onCanRedoChanged.emit(canRedo());
}

} // namespace ds
