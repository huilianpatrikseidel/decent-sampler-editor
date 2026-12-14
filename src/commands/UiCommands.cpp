#include "UiCommands.h"

namespace {

void applyControlProperty(UiControlBase* ctrl, std::string_view prop, const nlohmann::json& val) {
    if (prop == "style") ctrl->style = val.get<std::string>();
    else if (prop == "parameterName") ctrl->parameterName = val.get<std::string>();
    else if (prop == "showLabel") ctrl->showLabel = val.get<bool>();
    else if (prop == "valueType") ctrl->valueType = val.get<std::string>();
    else if (prop == "minValue") ctrl->minValue = val.get<double>();
    else if (prop == "maxValue") ctrl->maxValue = val.get<double>();
    else if (prop == "currentValue") ctrl->currentValue = val.get<double>();
    else if (prop == "defaultValue") {
        ctrl->defaultValue = val.get<double>();
        ctrl->hasDefaultValue = true;
    } else if (prop == "hasDefaultValue") ctrl->hasDefaultValue = val.get<bool>();
    else if (prop == "textColorHex") ctrl->textColorHex = val.get<std::string>();
    else if (prop == "textSize") ctrl->textSize = val.get<int>();
    else if (prop == "trackForegroundColorHex") ctrl->trackForegroundColorHex = val.get<std::string>();
    else if (prop == "trackBackgroundColorHex") ctrl->trackBackgroundColorHex = val.get<std::string>();
    else if (prop == "filmstripPath") ctrl->filmstripPath = val.get<std::string>();
    else if (prop == "frameCount") ctrl->frameCount = val.get<int>();
    else if (prop == "filmstripHorizontal") ctrl->filmstripHorizontal = val.get<bool>();
    else if (prop == "snapMode") ctrl->snapMode = val.get<std::string>();
    else if (prop == "snapStopPoints") ctrl->snapStopPoints = val.get<std::string>();
    else if (prop == "defeatSnapWithShift") ctrl->defeatSnapWithShift = val.get<bool>();
    else if (prop == "mouseDragSensitivity") ctrl->mouseDragSensitivity = val.get<double>();
    else if (prop == "states" && val.is_array()) {
        ctrl->states.clear();
        for (const auto& st : val) ctrl->states.push_back(UiControlState::fromJson(st));
    }
}

} // namespace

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
        c->setPosition(m_oldPos.x, m_oldPos.y);
        m_pm->setUiComponentModified(m_id, "position");
    }
}
void MoveUiComponentCommand::redo() {
    if (auto* c = m_pm->getUiComponent(m_id)) {
        c->setPosition(m_newPos.x, m_newPos.y);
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
        c->setFrame(m_oldX, m_oldY, m_oldW, m_oldH);
        m_pm->setUiComponentModified(m_id, "geometry");
    }
}
void ResizeUiComponentCommand::redo() {
    if (auto* c = m_pm->getUiComponent(m_id)) {
        c->setFrame(m_newX, m_newY, m_newW, m_newH);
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
    else if (m_propertyPath == "tabName") c->tabName = val.get<std::string>();
    else if (m_propertyPath == "tags") c->tags = val.get<std::string>();
    else if (m_propertyPath == "tooltip") c->tooltip = val.get<std::string>();
    else if (m_propertyPath == "x") c->setPosition(val.get<double>(), c->y);
    else if (m_propertyPath == "y") c->setPosition(c->x, val.get<double>());
    else if (m_propertyPath == "width") c->setFrame(c->x, c->y, val.get<double>(), c->height);
    else if (m_propertyPath == "height") c->setFrame(c->x, c->y, c->width, val.get<double>());
    else if (m_propertyPath == "zIndex") c->zIndex = val.get<int>();
    else if (m_propertyPath == "visible") c->visible = val.get<bool>();
    else if (m_propertyPath == "enabled") c->enabled = val.get<bool>();
    else if (m_propertyPath == "bindings" && val.is_array()) {
        c->bindings.clear();
        for (const auto& bObj : val) c->bindings.push_back(UiBinding::fromJson(bObj));
    } else if (c->type == "UiKnob" || c->type == "UiSlider") {
        applyControlProperty(static_cast<UiControlBase*>(c), m_propertyPath, val);
    } else if (c->type == "UiButton") {
        auto* b = static_cast<UiButton*>(c);
        if (m_propertyPath == "style") b->style = val.get<std::string>();
        else if (m_propertyPath == "stateIndex") b->stateIndex = val.get<int>();
        else if (m_propertyPath == "mainImage") b->mainImage = val.get<std::string>();
        else if (m_propertyPath == "hoverImage") b->hoverImage = val.get<std::string>();
        else if (m_propertyPath == "clickImage") b->clickImage = val.get<std::string>();
        else if (m_propertyPath == "disabledOpacity") b->disabledOpacity = val.get<double>();
        else if (m_propertyPath == "states" && val.is_array()) {
            b->states.clear();
            for (const auto& st : val) b->states.push_back(UiControlState::fromJson(st));
        }
    } else if (c->type == "UiLabel") {
        auto* l = static_cast<UiLabel*>(c);
        if (m_propertyPath == "text") l->text = val.get<std::string>();
        else if (m_propertyPath == "colorHex") l->colorHex = val.get<std::string>();
        else if (m_propertyPath == "fontSize") l->fontSize = val.get<int>();
        else if (m_propertyPath == "hAlign") l->hAlign = val.get<std::string>();
        else if (m_propertyPath == "vAlign") l->vAlign = val.get<std::string>();
        else if (m_propertyPath == "orientation") l->orientation = val.get<std::string>();
    } else if (c->type == "UiShape") {
        auto* s = static_cast<UiShape*>(c);
        if (m_propertyPath == "shapeType") s->shapeType = val.get<std::string>();
        else if (m_propertyPath == "fillColorHex") s->fillColorHex = val.get<std::string>();
        else if (m_propertyPath == "strokeColorHex") s->strokeColorHex = val.get<std::string>();
        else if (m_propertyPath == "strokeWidth") s->strokeWidth = val.get<int>();
    } else if (c->type == "UiImage") {
        auto* img = static_cast<UiImage*>(c);
        if (m_propertyPath == "imagePath") img->imagePath = val.get<std::string>();
        else if (m_propertyPath == "aspectRatioMode") img->aspectRatioMode = val.get<std::string>();
        else if (m_propertyPath == "opacity") img->opacity = val.get<double>();
    } else if (c->type == "UiMultiFrameImage") {
        auto* mimg = static_cast<UiMultiFrameImage*>(c);
        if (m_propertyPath == "imagePath") mimg->imagePath = val.get<std::string>();
        else if (m_propertyPath == "numFrames") mimg->numFrames = val.get<int>();
        else if (m_propertyPath == "frameRate") mimg->frameRate = val.get<int>();
        else if (m_propertyPath == "orientation") mimg->orientation = val.get<std::string>();
        else if (m_propertyPath == "playbackMode") mimg->playbackMode = val.get<std::string>();
        else if (m_propertyPath == "opacity") mimg->opacity = val.get<double>();
    } else if (c->type == "UiMenu") {
        auto* m = static_cast<UiMenu*>(c);
        if (m_propertyPath == "selectedIndex") m->selectedIndex = val.get<int>();
        else if (m_propertyPath == "requireSelection") m->requireSelection = val.get<bool>();
        else if (m_propertyPath == "placeholderText") m->placeholderText = val.get<std::string>();
        else if (m_propertyPath == "fontSize") m->fontSize = val.get<int>();
        else if (m_propertyPath == "textColorHex") m->textColorHex = val.get<std::string>();
        else if (m_propertyPath == "bgColorHex") m->bgColorHex = val.get<std::string>();
        else if (m_propertyPath == "highlightedTextColorHex") m->highlightedTextColorHex = val.get<std::string>();
        else if (m_propertyPath == "highlightedBgColorHex") m->highlightedBgColorHex = val.get<std::string>();
        else if (m_propertyPath == "hAlign") m->hAlign = val.get<std::string>();
        else if (m_propertyPath == "vAlign") m->vAlign = val.get<std::string>();
        else if (m_propertyPath == "optionItems" && val.is_array()) {
            m->optionItems.clear();
            for (const auto& item : val) m->optionItems.push_back(UiMenuOption::fromJson(item));
        }
    } else if (c->type == "UiXYPad") {
        auto* xy = static_cast<UiXYPad*>(c);
        if (m_propertyPath == "parameterName") xy->parameterName = val.get<std::string>();
        else if (m_propertyPath == "fillColorHex") xy->fillColorHex = val.get<std::string>();
        else if (m_propertyPath == "outlineColorHex") xy->outlineColorHex = val.get<std::string>();
        else if (m_propertyPath == "indicatorColorHex") xy->indicatorColorHex = val.get<std::string>();
        else if (m_propertyPath == "markerOutlineColorHex") xy->markerOutlineColorHex = val.get<std::string>();
        else if (m_propertyPath == "markerDiameter") xy->markerDiameter = val.get<double>();
        else if (m_propertyPath == "currentX") xy->currentX = val.get<double>();
        else if (m_propertyPath == "currentY") xy->currentY = val.get<double>();
        else if (m_propertyPath == "xBindings" && val.is_array()) {
            xy->xBindings.clear();
            for (const auto& item : val) xy->xBindings.push_back(UiBinding::fromJson(item));
        } else if (m_propertyPath == "yBindings" && val.is_array()) {
            xy->yBindings.clear();
            for (const auto& item : val) xy->yBindings.push_back(UiBinding::fromJson(item));
        }
    } else if (c->type == "UiLine") {
        auto* ln = static_cast<UiLine*>(c);
        if (m_propertyPath == "x1") { ln->x1 = val.get<double>(); ln->syncBoundsFromEndpoints(); }
        else if (m_propertyPath == "y1") { ln->y1 = val.get<double>(); ln->syncBoundsFromEndpoints(); }
        else if (m_propertyPath == "x2") { ln->x2 = val.get<double>(); ln->syncBoundsFromEndpoints(); }
        else if (m_propertyPath == "y2") { ln->y2 = val.get<double>(); ln->syncBoundsFromEndpoints(); }
        else if (m_propertyPath == "color") ln->color = val.get<std::string>();
        else if (m_propertyPath == "thickness") ln->thickness = val.get<double>();
    } else if (c->type == "UiOscilloscope") {
        auto* osc = static_cast<UiOscilloscope*>(c);
        if (m_propertyPath == "lineColorHex") osc->lineColorHex = val.get<std::string>();
        else if (m_propertyPath == "bgColorHex") osc->bgColorHex = val.get<std::string>();
        else if (m_propertyPath == "lineThickness") osc->lineThickness = val.get<double>();
        else if (m_propertyPath == "showCenterLine") osc->showCenterLine = val.get<bool>();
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
