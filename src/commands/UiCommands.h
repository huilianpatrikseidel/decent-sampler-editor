#pragma once

#include <memory>
#include <nlohmann/json.hpp>
#include <string>

#include "common/UndoStack.h"
#include "common/Uuid.h"
#include "core/CoreLibExport.h"
#include "core/ProjectManager.h"

class CORELIB_EXPORT AddUiComponentCommand : public ds::UndoCommand {
public:
    AddUiComponentCommand(ProjectManager* pm, std::unique_ptr<UiComponent> comp);
    void undo() override;
    void redo() override;

private:
    ProjectManager* m_pm;
    std::unique_ptr<UiComponent> m_comp;
    ds::Uuid m_id;
};

class CORELIB_EXPORT RemoveUiComponentCommand : public ds::UndoCommand {
public:
    RemoveUiComponentCommand(ProjectManager* pm, const ds::Uuid& id);
    void undo() override;
    void redo() override;

private:
    ProjectManager* m_pm;
    ds::Uuid m_id;
    std::unique_ptr<UiComponent> m_savedComp;
};

class CORELIB_EXPORT MoveUiComponentCommand : public ds::UndoCommand {
public:
    MoveUiComponentCommand(ProjectManager* pm, const ds::Uuid& id, const Point2D& oldPos, const Point2D& newPos);
    void undo() override;
    void redo() override;
    bool mergeWith(const ds::UndoCommand* command) override;
    [[nodiscard]] int id() const noexcept override { return 10; }

private:
    ProjectManager* m_pm;
    ds::Uuid m_id;
    Point2D m_oldPos;
    Point2D m_newPos;
};

class CORELIB_EXPORT ResizeUiComponentCommand : public ds::UndoCommand {
public:
    ResizeUiComponentCommand(ProjectManager* pm, const ds::Uuid& id,
                             double oldX, double oldY, double oldW, double oldH,
                             double newX, double newY, double newW, double newH);
    void undo() override;
    void redo() override;
    bool mergeWith(const ds::UndoCommand* command) override;
    [[nodiscard]] int id() const noexcept override { return 14; }

private:
    ProjectManager* m_pm;
    ds::Uuid m_id;
    double m_oldX, m_oldY, m_oldW, m_oldH;
    double m_newX, m_newY, m_newW, m_newH;
};

class CORELIB_EXPORT ModifyUiPropertyCommand : public ds::UndoCommand {
public:
    ModifyUiPropertyCommand(ProjectManager* pm, const ds::Uuid& id, const std::string& propertyPath,
                            nlohmann::json oldVal, nlohmann::json newVal);
    void undo() override;
    void redo() override;
    bool mergeWith(const ds::UndoCommand* command) override;
    [[nodiscard]] int id() const noexcept override { return 11; }

private:
    ProjectManager* m_pm;
    ds::Uuid m_id;
    std::string m_propertyPath;
    nlohmann::json m_oldVal;
    nlohmann::json m_newVal;
    void applyValue(const nlohmann::json& val);
};

class CORELIB_EXPORT ModifyCanvasSizeCommand : public ds::UndoCommand {
public:
    ModifyCanvasSizeCommand(ProjectManager* pm, int oldW, int oldH, int newW, int newH);
    void undo() override;
    void redo() override;
    bool mergeWith(const ds::UndoCommand* command) override;
    [[nodiscard]] int id() const noexcept override { return 12; }

private:
    ProjectManager* m_pm;
    int m_oldW, m_oldH;
    int m_newW, m_newH;
};

class CORELIB_EXPORT ModifyCanvasBgCommand : public ds::UndoCommand {
public:
    ModifyCanvasBgCommand(ProjectManager* pm, std::string oldImg, std::string newImg,
                          BgMode oldMode, BgMode newMode);
    void undo() override;
    void redo() override;
    bool mergeWith(const ds::UndoCommand* command) override;
    [[nodiscard]] int id() const noexcept override { return 13; }

private:
    ProjectManager* m_pm;
    std::string m_oldImg;
    std::string m_newImg;
    BgMode m_oldMode;
    BgMode m_newMode;
};
