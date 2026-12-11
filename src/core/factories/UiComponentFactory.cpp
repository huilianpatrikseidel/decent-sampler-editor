#include "UiComponentFactory.h"

std::unique_ptr<UiComponent> UiComponentFactory::fromJson(const nlohmann::json& uiObj) {
    if (!uiObj.is_object()) return nullptr;
    const std::string type = uiObj.value("type", std::string{});
    std::unique_ptr<UiComponent> comp;

    if (type == "UiKnob") {
        auto knob = std::make_unique<UiKnob>();
        knob->filmstripPath = uiObj.value("filmstripPath", std::string{});
        knob->frameCount = uiObj.value("frameCount", 1);
        knob->isVertical = uiObj.value("isVertical", true);
        knob->filmstripHorizontal = uiObj.value("filmstripHorizontal", false);
        knob->currentValue = uiObj.value("currentValue", 0.0);
        knob->minValue = uiObj.value("minValue", 0.0);
        knob->maxValue = uiObj.value("maxValue", 1.0);
        comp = std::move(knob);
    } else if (type == "UiSlider") {
        auto slider = std::make_unique<UiSlider>();
        slider->filmstripPath = uiObj.value("filmstripPath", std::string{});
        slider->frameCount = uiObj.value("frameCount", 1);
        slider->isVertical = uiObj.value("isVertical", true);
        slider->filmstripHorizontal = uiObj.value("filmstripHorizontal", false);
        slider->currentValue = uiObj.value("currentValue", 0.0);
        slider->minValue = uiObj.value("minValue", 0.0);
        slider->maxValue = uiObj.value("maxValue", 1.0);
        comp = std::move(slider);
    } else if (type == "UiButton") {
        auto button = std::make_unique<UiButton>();
        button->imagePathOn = uiObj.value("imagePathOn", std::string{});
        button->imagePathOff = uiObj.value("imagePathOff", std::string{});
        button->isToggle = uiObj.value("isToggle", false);
        button->isPressed = uiObj.value("isPressed", false);
        comp = std::move(button);
    } else if (type == "UiLabel") {
        auto lbl = std::make_unique<UiLabel>();
        lbl->text = uiObj.value("text", std::string{});
        lbl->font = uiObj.value("font", std::string("Arial"));
        lbl->fontSize = uiObj.value("fontSize", 12);
        lbl->colorHex = uiObj.value("colorHex", std::string("#FFFFFF"));
        comp = std::move(lbl);
    } else if (type == "UiShape") {
        auto shape = std::make_unique<UiShape>();
        shape->shapeType = uiObj.value("shapeType", std::string("Rectangle"));
        shape->fillColorHex = uiObj.value("fillColorHex", std::string("#404040"));
        shape->strokeColorHex = uiObj.value("strokeColorHex", std::string("#808080"));
        shape->strokeWidth = uiObj.value("strokeWidth", 1);
        comp = std::move(shape);
    } else if (type == "UiImage") {
        auto img = std::make_unique<UiImage>();
        img->imagePath = uiObj.value("imagePath", std::string{});
        comp = std::move(img);
    } else if (type == "UiKeyboard") {
        auto kb = std::make_unique<UiKeyboard>();
        kb->loNote = uiObj.value("loNote", 0);
        kb->hiNote = uiObj.value("hiNote", 127);
        kb->colorHex = uiObj.value("colorHex", std::string("#FFFFFF"));
        comp = std::move(kb);
    } else if (type == "UiLine") {
        auto line = std::make_unique<UiLine>();
        line->color = uiObj.value("color", std::string("#FFFFFF"));
        line->thickness = uiObj.value("thickness", 1);
        comp = std::move(line);
    } else if (type == "UiMultiFrameImage") {
        auto mimg = std::make_unique<UiMultiFrameImage>();
        mimg->imagePath = uiObj.value("imagePath", std::string{});
        mimg->numFrames = uiObj.value("numFrames", 1);
        mimg->orientation = uiObj.value("orientation", std::string("vertical"));
        comp = std::move(mimg);
    } else if (type == "UiMenu") {
        auto menu = std::make_unique<UiMenu>();
        if (uiObj.contains("options") && uiObj["options"].is_array()) {
            for (const auto& o : uiObj["options"]) {
                if (o.is_string()) menu->options.push_back(o.get<std::string>());
            }
        }
        menu->font = uiObj.value("font", std::string("Arial"));
        menu->fontSize = uiObj.value("fontSize", 12);
        menu->textColorHex = uiObj.value("textColorHex", std::string("#FFFFFF"));
        menu->bgColorHex = uiObj.value("bgColorHex", std::string("#222222"));
        comp = std::move(menu);
    } else if (type == "UiXYPad") {
        auto pad = std::make_unique<UiXYPad>();
        pad->fillColorHex = uiObj.value("fillColorHex", std::string("#000000"));
        pad->indicatorColorHex = uiObj.value("indicatorColorHex", std::string("#00FF00"));
        pad->currentX = uiObj.value("currentX", 0.5);
        pad->currentY = uiObj.value("currentY", 0.5);
        comp = std::move(pad);
    } else if (type == "UiOscilloscope") {
        auto osc = std::make_unique<UiOscilloscope>();
        osc->lineColorHex = uiObj.value("lineColorHex", std::string("#00FF00"));
        osc->bgColorHex = uiObj.value("bgColorHex", std::string("#000000"));
        comp = std::move(osc);
    } else if (type == "UiTab") {
        auto tab = std::make_unique<UiTab>();
        if (uiObj.contains("pages") && uiObj["pages"].is_array()) {
            for (const auto& p : uiObj["pages"]) {
                if (p.is_string()) tab->pages.push_back(p.get<std::string>());
            }
        }
        comp = std::move(tab);
    }

    if (comp) {
        if (uiObj.contains("id") && uiObj["id"].is_string()) {
            const auto parsed = ds::Uuid::fromString(uiObj["id"].get<std::string>());
            if (!parsed.isNull()) comp->id = parsed;
        }
        comp->name = uiObj.value("name", std::string{});
        comp->tabName = uiObj.value("tabName", std::string("main"));
        comp->tooltip = uiObj.value("tooltip", std::string{});
        comp->x = uiObj.value("x", 0.0);
        comp->y = uiObj.value("y", 0.0);
        comp->width = uiObj.value("width", comp->width);
        comp->height = uiObj.value("height", comp->height);
        comp->zIndex = uiObj.value("zIndex", 0);
        if (uiObj.contains("targetNodeId") && uiObj["targetNodeId"].is_string()) {
            comp->targetNodeId = ds::Uuid::fromString(uiObj["targetNodeId"].get<std::string>());
        }
        comp->targetProperty = uiObj.value("targetProperty", std::string{});
        if (uiObj.contains("bindings") && uiObj["bindings"].is_array()) {
            comp->bindings.clear();
            for (const auto& bObj : uiObj["bindings"]) {
                comp->bindings.push_back(UiBinding::fromJson(bObj));
            }
        }
    }

    return comp;
}
