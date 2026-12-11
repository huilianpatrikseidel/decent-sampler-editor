#include "UiCommands.h"

AddUiComponentCommand::AddUiComponentCommand(ProjectManager* pm, std::unique_ptr<UiComponent> comp)
    : ds::UndoCommand("Add UI Component"), m_pm(pm), m_comp(std::move(comp)) {
    if (m_comp) m_id = m_comp->id;
}
void AddUiComponentCommand::undo() { m_comp = m_pm->removeUiComponent(m_id); }
void AddUiComponentCommand::redo() { m_pm->addUiComponent(std::move(m_comp)); }

RemoveUiComponentCommand::RemoveUiComponentCommand(ProjectManager* pm, const ds::Uuid& id)
    : ds::UndoCommand("Remove UI Component"), m_pm(pm), m_id(id) {}
void RemoveUiComponentCommand::undo() { m_pm->addUiComponent(std::move(m_savedComp)); }
void RemoveUiComponentCommand::redo() { m_savedComp = m_pm->removeUiComponent(m_id); }

MoveUiComponentCommand::MoveUiComponentCommand(ProjectManager* pm, const ds::Uuid& id,
                                               const Point2D& oldPos, const Point2D& newPos)
    : ds::UndoCommand("Move UI Component"), m_pm(pm), m_id(id), m_oldPos(oldPos), m_newPos(newPos) {}
void MoveUiComponentCommand::undo() {
    if (auto* c = m_pm->getUiComponent(m_id)) {
        c->x = m_oldPos.x;
        c->y = m_oldPos.y;
        m_pm->setUiComponentModified(m_id, "position");
    }
}
void MoveUiComponentCommand::redo() {
    if (auto* c = m_pm->getUiComponent(m_id)) {
        c->x = m_newPos.x;
        c->y = m_newPos.y;
        m_pm->setUiComponentModified(m_id, "position");
    }
}
bool MoveUiComponentCommand::mergeWith(const ds::UndoCommand* command) {
    if (!command || command->id() != id()) return false;
    const auto* cmd = static_cast<const MoveUiComponentCommand*>(command);
    if (cmd->m_id != m_id) return false;
    m_newPos = cmd->m_newPos;
    return true;
}

ResizeUiComponentCommand::ResizeUiComponentCommand(ProjectManager* pm, const ds::Uuid& id,
                                                   double oldX, double oldY, double oldW, double oldH,
                                                   double newX, double newY, double newW, double newH)
    : ds::UndoCommand("Resize UI Component"),
      m_pm(pm), m_id(id),
      m_oldX(oldX), m_oldY(oldY), m_oldW(oldW), m_oldH(oldH),
      m_newX(newX), m_newY(newY), m_newW(newW), m_newH(newH) {}
void ResizeUiComponentCommand::undo() {
    if (auto* c = m_pm->getUiComponent(m_id)) {
        c->x = m_oldX; c->y = m_oldY; c->width = m_oldW; c->height = m_oldH;
        m_pm->setUiComponentModified(m_id, "geometry");
    }
}
void ResizeUiComponentCommand::redo() {
    if (auto* c = m_pm->getUiComponent(m_id)) {
        c->x = m_newX; c->y = m_newY; c->width = m_newW; c->height = m_newH;
        m_pm->setUiComponentModified(m_id, "geometry");
    }
}
bool ResizeUiComponentCommand::mergeWith(const ds::UndoCommand* command) {
    if (!command || command->id() != id()) return false;
    const auto* cmd = static_cast<const ResizeUiComponentCommand*>(command);
    if (cmd->m_id != m_id) return false;
    m_newX = cmd->m_newX; m_newY = cmd->m_newY; m_newW = cmd->m_newW; m_newH = cmd->m_newH;
    return true;
}

ModifyUiPropertyCommand::ModifyUiPropertyCommand(ProjectManager* pm, const ds::Uuid& id,
                                                 const std::string& prop,
                                                 nlohmann::json oldV, nlohmann::json newV)
    : ds::UndoCommand("Change " + prop),
      m_pm(pm), m_id(id), m_propertyPath(prop), m_oldVal(std::move(oldV)), m_newVal(std::move(newV)) {}
void ModifyUiPropertyCommand::undo() { applyValue(m_oldVal); }
void ModifyUiPropertyCommand::redo() { applyValue(m_newVal); }
void ModifyUiPropertyCommand::applyValue(const nlohmann::json& val) {
    auto* c = m_pm->getUiComponent(m_id);
    if (!c) return;

    if (m_propertyPath == "name") c->name = val.get<std::string>();
    else if (m_propertyPath == "x") c->x = val.get<double>();
    else if (m_propertyPath == "y") c->y = val.get<double>();
    else if (m_propertyPath == "width") c->width = val.get<double>();
    else if (m_propertyPath == "height") c->height = val.get<double>();
    else if (m_propertyPath == "zIndex") c->zIndex = val.get<int>();
    else if (m_propertyPath == "targetNodeId") c->targetNodeId = ds::Uuid::fromString(val.get<std::string>());
    else if (m_propertyPath == "targetProperty") c->targetProperty = val.get<std::string>();
    else if (m_propertyPath == "bindings" && val.is_array()) {
        c->bindings.clear();
        for (const auto& bObj : val) {
            c->bindings.push_back(UiBinding::fromJson(bObj));
        }
    }
    else if (c->type == "UiKnob") {
        auto* k = static_cast<UiKnob*>(c);
        if (m_propertyPath == "currentValue") k->currentValue = val.get<double>();
        else if (m_propertyPath == "filmstripPath") k->filmstripPath = val.get<std::string>();
        else if (m_propertyPath == "frameCount") k->frameCount = val.get<int>();
        else if (m_propertyPath == "isVertical") k->isVertical = val.get<bool>();
    } else if (c->type == "UiSlider") {
        auto* s = static_cast<UiSlider*>(c);
        if (m_propertyPath == "currentValue") s->currentValue = val.get<double>();
        else if (m_propertyPath == "filmstripPath") s->filmstripPath = val.get<std::string>();
        else if (m_propertyPath == "frameCount") s->frameCount = val.get<int>();
        else if (m_propertyPath == "isVertical") s->isVertical = val.get<bool>();
    } else if (c->type == "UiButton") {
        auto* b = static_cast<UiButton*>(c);
        if (m_propertyPath == "imagePathOn") b->imagePathOn = val.get<std::string>();
        else if (m_propertyPath == "imagePathOff") b->imagePathOff = val.get<std::string>();
        else if (m_propertyPath == "isToggle") b->isToggle = val.get<bool>();
        else if (m_propertyPath == "isPressed") b->isPressed = val.get<bool>();
    } else if (c->type == "UiLabel") {
        auto* l = static_cast<UiLabel*>(c);
        if (m_propertyPath == "text") l->text = val.get<std::string>();
        else if (m_propertyPath == "colorHex") l->colorHex = val.get<std::string>();
        else if (m_propertyPath == "fontSize") l->fontSize = val.get<int>();
    } else if (c->type == "UiShape") {
        auto* s = static_cast<UiShape*>(c);
        if (m_propertyPath == "shapeType") s->shapeType = val.get<std::string>();
        else if (m_propertyPath == "fillColorHex") s->fillColorHex = val.get<std::string>();
        else if (m_propertyPath == "strokeColorHex") s->strokeColorHex = val.get<std::string>();
        else if (m_propertyPath == "strokeWidth") s->strokeWidth = val.get<int>();
    } else if (c->type == "UiImage") {
        auto* img = static_cast<UiImage*>(c);
        if (m_propertyPath == "imagePath") img->imagePath = val.get<std::string>();
    } else if (c->type == "UiMultiFrameImage") {
        auto* mimg = static_cast<UiMultiFrameImage*>(c);
        if (m_propertyPath == "imagePath") mimg->imagePath = val.get<std::string>();
        else if (m_propertyPath == "numFrames") mimg->numFrames = val.get<int>();
        else if (m_propertyPath == "orientation") mimg->orientation = val.get<std::string>();
    } else if (c->type == "UiMenu") {
        auto* m = static_cast<UiMenu*>(c);
        if (m_propertyPath == "options" && val.is_array()) {
            m->options.clear();
            for (const auto& item : val) {
                if (item.is_string()) m->options.push_back(item.get<std::string>());
            }
        } else if (m_propertyPath == "fontSize") m->fontSize = val.get<int>();
        else if (m_propertyPath == "textColorHex") m->textColorHex = val.get<std::string>();
        else if (m_propertyPath == "bgColorHex") m->bgColorHex = val.get<std::string>();
    } else if (c->type == "UiXYPad") {
        auto* xy = static_cast<UiXYPad*>(c);
        if (m_propertyPath == "fillColorHex") xy->fillColorHex = val.get<std::string>();
        else if (m_propertyPath == "indicatorColorHex") xy->indicatorColorHex = val.get<std::string>();
        else if (m_propertyPath == "currentX") xy->currentX = val.get<double>();
        else if (m_propertyPath == "currentY") xy->currentY = val.get<double>();
    } else if (c->type == "UiKeyboard") {
        auto* kb = static_cast<UiKeyboard*>(c);
        if (m_propertyPath == "loNote") kb->loNote = val.get<int>();
        else if (m_propertyPath == "hiNote") kb->hiNote = val.get<int>();
        else if (m_propertyPath == "colorHex") kb->colorHex = val.get<std::string>();
    } else if (c->type == "UiLine") {
        auto* ln = static_cast<UiLine*>(c);
        if (m_propertyPath == "color") ln->color = val.get<std::string>();
        else if (m_propertyPath == "thickness") ln->thickness = val.get<int>();
    } else if (c->type == "UiOscilloscope") {
        auto* osc = static_cast<UiOscilloscope*>(c);
        if (m_propertyPath == "lineColorHex") osc->lineColorHex = val.get<std::string>();
        else if (m_propertyPath == "bgColorHex") osc->bgColorHex = val.get<std::string>();
    } else if (c->type == "UiTab") {
        auto* tab = static_cast<UiTab*>(c);
        if (m_propertyPath == "pages" && val.is_array()) {
            tab->pages.clear();
            for (const auto& item : val) {
                if (item.is_string()) tab->pages.push_back(item.get<std::string>());
            }
        }
    }
    m_pm->setUiComponentModified(m_id, m_propertyPath);
}
bool ModifyUiPropertyCommand::mergeWith(const ds::UndoCommand* command) {
    if (!command || command->id() != id()) return false;
    const auto* cmd = static_cast<const ModifyUiPropertyCommand*>(command);
    if (cmd->m_id != m_id || cmd->m_propertyPath != m_propertyPath) return false;
    m_newVal = cmd->m_newVal;
    return true;
}

ModifyCanvasSizeCommand::ModifyCanvasSizeCommand(ProjectManager* pm, int oldW, int oldH, int newW, int newH)
    : ds::UndoCommand("Change Canvas Size"), m_pm(pm), m_oldW(oldW), m_oldH(oldH), m_newW(newW), m_newH(newH) {}
void ModifyCanvasSizeCommand::undo() {
    m_pm->getUiState()->setWidth(m_oldW);
    m_pm->getUiState()->setHeight(m_oldH);
}
void ModifyCanvasSizeCommand::redo() {
    m_pm->getUiState()->setWidth(m_newW);
    m_pm->getUiState()->setHeight(m_newH);
}
bool ModifyCanvasSizeCommand::mergeWith(const ds::UndoCommand* command) {
    if (!command || command->id() != id()) return false;
    const auto* cmd = static_cast<const ModifyCanvasSizeCommand*>(command);
    m_newW = cmd->m_newW;
    m_newH = cmd->m_newH;
    return true;
}

ModifyCanvasBgCommand::ModifyCanvasBgCommand(ProjectManager* pm, std::string oldImg, std::string newImg,
                                             BgMode oldMode, BgMode newMode)
    : ds::UndoCommand("Change Canvas Background"),
      m_pm(pm), m_oldImg(std::move(oldImg)), m_newImg(std::move(newImg)),
      m_oldMode(oldMode), m_newMode(newMode) {}
void ModifyCanvasBgCommand::undo() {
    m_pm->getUiState()->setBgImage(m_oldImg);
    m_pm->getUiState()->setBgMode(m_oldMode);
}
void ModifyCanvasBgCommand::redo() {
    m_pm->getUiState()->setBgImage(m_newImg);
    m_pm->getUiState()->setBgMode(m_newMode);
}
bool ModifyCanvasBgCommand::mergeWith(const ds::UndoCommand* command) {
    if (!command || command->id() != id()) return false;
    const auto* cmd = static_cast<const ModifyCanvasBgCommand*>(command);
    m_newImg = cmd->m_newImg;
    m_newMode = cmd->m_newMode;
    return true;
}
