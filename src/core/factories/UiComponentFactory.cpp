#include "UiComponentFactory.h"

std::unique_ptr<UiComponent> UiComponentFactory::fromJson(const nlohmann::json& uiObj) {
    if (!uiObj.is_object()) return nullptr;
    const std::string type = uiObj.value("type", std::string{});
    std::unique_ptr<UiComponent> comp;

    if (type == "UiKnob") {
        auto knob = std::make_unique<UiKnob>();
        knob->deserializeControlFields(uiObj);
        comp = std::move(knob);
    } else if (type == "UiSlider") {
        auto slider = std::make_unique<UiSlider>();
        slider->deserializeControlFields(uiObj);
        comp = std::move(slider);
    } else if (type == "UiButton") {
        auto btn = std::make_unique<UiButton>();
        btn->style = uiObj.value("style", std::string("text"));
        btn->stateIndex = uiObj.value("stateIndex", 0);
        btn->mainImage = uiObj.value("mainImage", std::string{});
        btn->hoverImage = uiObj.value("hoverImage", std::string{});
        btn->clickImage = uiObj.value("clickImage", std::string{});
        btn->disabledOpacity = uiObj.value("disabledOpacity", 0.5);
        if (uiObj.contains("states") && uiObj["states"].is_array()) {
            for (const auto& st : uiObj["states"]) {
                btn->states.push_back(UiControlState::fromJson(st));
            }
        }
        comp = std::move(btn);
    } else if (type == "UiLabel") {
        auto lbl = std::make_unique<UiLabel>();
        lbl->text = uiObj.value("text", std::string{});
        lbl->font = uiObj.value("font", std::string("Arial"));
        lbl->fontSize = uiObj.value("fontSize", 12);
        lbl->colorHex = uiObj.value("colorHex", std::string("#FFFFFFFF"));
        lbl->hAlign = uiObj.value("hAlign", std::string("center"));
        lbl->vAlign = uiObj.value("vAlign", std::string("center"));
        lbl->orientation = uiObj.value("orientation", std::string("horizontal"));
        comp = std::move(lbl);
    } else if (type == "UiShape") {
        auto shape = std::make_unique<UiShape>();
        shape->shapeType = uiObj.value("shapeType", std::string("Rectangle"));
        shape->fillColorHex = uiObj.value("fillColorHex", std::string("#FF808080"));
        shape->strokeColorHex = uiObj.value("strokeColorHex", std::string("#00000000"));
        shape->strokeWidth = uiObj.value("strokeWidth", 0);
        comp = std::move(shape);
    } else if (type == "UiImage") {
        auto img = std::make_unique<UiImage>();
        img->imagePath = uiObj.value("imagePath", std::string{});
        img->aspectRatioMode = uiObj.value("aspectRatioMode", std::string("preserve"));
        img->opacity = uiObj.value("opacity", 1.0);
        comp = std::move(img);
    } else if (type == "UiLine") {
        auto line = std::make_unique<UiLine>();
        line->x1 = uiObj.value("x1", 0.0);
        line->y1 = uiObj.value("y1", 0.0);
        line->x2 = uiObj.value("x2", 120.0);
        line->y2 = uiObj.value("y2", 0.0);
        line->color = uiObj.value("color", std::string("#FFFFFFFF"));
        line->thickness = uiObj.value("thickness", 1.0);
        line->syncBoundsFromEndpoints();
        comp = std::move(line);
    } else if (type == "UiMultiFrameImage") {
        auto mimg = std::make_unique<UiMultiFrameImage>();
        mimg->imagePath = uiObj.value("imagePath", std::string{});
        mimg->numFrames = uiObj.value("numFrames", 1);
        mimg->frameRate = uiObj.value("frameRate", 24);
        mimg->orientation = uiObj.value("orientation", std::string("vertical"));
        mimg->playbackMode = uiObj.value("playbackMode", std::string("forward_loop"));
        mimg->opacity = uiObj.value("opacity", 1.0);
        comp = std::move(mimg);
    } else if (type == "UiMenu") {
        auto menu = std::make_unique<UiMenu>();
        menu->selectedIndex = uiObj.value("selectedIndex", 1);
        menu->requireSelection = uiObj.value("requireSelection", true);
        menu->placeholderText = uiObj.value("placeholderText", std::string("Choose..."));
        menu->font = uiObj.value("font", std::string("Arial"));
        menu->fontSize = uiObj.value("fontSize", 12);
        menu->textColorHex = uiObj.value("textColorHex", std::string("#FFFFFFFF"));
        menu->bgColorHex = uiObj.value("bgColorHex", std::string("#FF222222"));
        menu->highlightedTextColorHex = uiObj.value("highlightedTextColorHex", std::string("#FF000000"));
        menu->highlightedBgColorHex = uiObj.value("highlightedBgColorHex", std::string("#FFCCCCCC"));
        menu->hAlign = uiObj.value("hAlign", std::string("left"));
        menu->vAlign = uiObj.value("vAlign", std::string("center"));
        if (uiObj.contains("optionItems") && uiObj["optionItems"].is_array()) {
            for (const auto& optObj : uiObj["optionItems"]) {
                menu->optionItems.push_back(UiMenuOption::fromJson(optObj));
            }
        }
        comp = std::move(menu);
    } else if (type == "UiXYPad") {
        auto pad = std::make_unique<UiXYPad>();
        pad->parameterName = uiObj.value("parameterName", std::string{});
        pad->fillColorHex = uiObj.value("fillColorHex", std::string("#FF121418"));
        pad->outlineColorHex = uiObj.value("outlineColorHex", std::string("#FF454B58"));
        pad->indicatorColorHex = uiObj.value("indicatorColorHex", std::string("#FFE07A38"));
        pad->markerOutlineColorHex = uiObj.value("markerOutlineColorHex", std::string("#FFFFFFFF"));
        pad->markerDiameter = uiObj.value("markerDiameter", 10.0);
        pad->currentX = uiObj.value("currentX", 0.5);
        pad->currentY = uiObj.value("currentY", 0.5);
        ds::ui_detail::deserializeBindingsArray(uiObj, "xBindings", pad->xBindings);
        ds::ui_detail::deserializeBindingsArray(uiObj, "yBindings", pad->yBindings);
        comp = std::move(pad);
    } else if (type == "UiOscilloscope") {
        auto osc = std::make_unique<UiOscilloscope>();
        osc->lineColorHex = uiObj.value("lineColorHex", std::string("#FF00FF88"));
        osc->bgColorHex = uiObj.value("bgColorHex", std::string("#FF101010"));
        osc->lineThickness = uiObj.value("lineThickness", 1.5);
        osc->showCenterLine = uiObj.value("showCenterLine", false);
        comp = std::move(osc);
    }

    if (comp) {
        if (uiObj.contains("id") && uiObj["id"].is_string()) {
            const auto parsed = ds::Uuid::fromString(uiObj["id"].get<std::string>());
            if (!parsed.isNull()) comp->id = parsed;
        }
        comp->name = uiObj.value("name", std::string{});
        comp->tabName = uiObj.value("tabName", std::string("main"));
        comp->tags = uiObj.value("tags", std::string{});
        comp->tooltip = uiObj.value("tooltip", std::string{});
        if (type != "UiLine") {
            comp->x = uiObj.value("x", 0.0);
            comp->y = uiObj.value("y", 0.0);
            comp->width = uiObj.value("width", comp->width);
            comp->height = uiObj.value("height", comp->height);
        }
        comp->zIndex = uiObj.value("zIndex", 0);
        comp->visible = uiObj.value("visible", true);
        comp->enabled = uiObj.value("enabled", true);
        ds::ui_detail::deserializeBindingsArray(uiObj, "bindings", comp->bindings);
    }

    return comp;
}
