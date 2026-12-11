#pragma once

#include <nlohmann/json.hpp>
#include <string>
#include <vector>

#include "common/Uuid.h"
#include "../CoreLibExport.h"
#include "../IUiVisitor.h"

struct UiBinding {
    std::string type = "amp";          // amp, effect, control, mod, general
    std::string level = "instrument";  // instrument, group, tag, ui
    int position = 0;                  // index in parent / effect slot
    int groupIndex = 0;                // group index when level == "group"
    std::string parameter;             // DS XML parameter name (e.g. "FX_FILTER_FREQUENCY", "ENV_ATTACK", "AMP_VOLUME")
    std::string translation = "linear"; // "linear", "table", "fixed_value"
    double translationOutputMin = 0.0;
    double translationOutputMax = 1.0;
    std::string translationTable;
    double translationValue = 1.0;
    std::string modBehavior = "set";   // "set", "add", "multiply"
    ds::Uuid targetNodeId;             // Optional resolved editor node ID

    [[nodiscard]] nlohmann::json toJson() const {
        return {
            {"type", type},
            {"level", level},
            {"position", position},
            {"groupIndex", groupIndex},
            {"parameter", parameter},
            {"translation", translation},
            {"translationOutputMin", translationOutputMin},
            {"translationOutputMax", translationOutputMax},
            {"translationTable", translationTable},
            {"translationValue", translationValue},
            {"modBehavior", modBehavior},
            {"targetNodeId", targetNodeId.toString(false)}
        };
    }

    [[nodiscard]] static UiBinding fromJson(const nlohmann::json& obj) {
        UiBinding b;
        if (!obj.is_object()) return b;
        b.type = obj.value("type", std::string("amp"));
        b.level = obj.value("level", std::string("instrument"));
        b.position = obj.value("position", 0);
        b.groupIndex = obj.value("groupIndex", 0);
        b.parameter = obj.value("parameter", std::string{});
        b.translation = obj.value("translation", std::string("linear"));
        b.translationOutputMin = obj.value("translationOutputMin", 0.0);
        b.translationOutputMax = obj.value("translationOutputMax", 1.0);
        b.translationTable = obj.value("translationTable", std::string{});
        b.translationValue = obj.value("translationValue", 1.0);
        b.modBehavior = obj.value("modBehavior", std::string("set"));
        if (obj.contains("targetNodeId") && obj["targetNodeId"].is_string()) {
            b.targetNodeId = ds::Uuid::fromString(obj["targetNodeId"].get<std::string>());
        }
        return b;
    }
};

struct CORELIB_EXPORT UiComponent {
    ds::Uuid id = ds::Uuid::createUuid();
    std::string type;
    std::string name;
    std::string tabName = "main";
    std::string tooltip;
    double x = 0.0;
    double y = 0.0;
    double width = 50.0;
    double height = 50.0;
    int zIndex = 0;

    // Legacy single-target binding fields (kept for backward compatibility)
    ds::Uuid targetNodeId;
    std::string targetProperty;

    // Multi-binding list per Decent Sampler <binding> specification
    std::vector<UiBinding> bindings;

    virtual ~UiComponent() = default;
    virtual void accept(IUiVisitor* /*v*/) const {}

    [[nodiscard]] virtual nlohmann::json toJson() const {
        nlohmann::json bindingsArr = nlohmann::json::array();
        for (const auto& b : bindings) {
            bindingsArr.push_back(b.toJson());
        }
        return {
            {"id", id.toString()},
            {"type", type},
            {"name", name},
            {"tabName", tabName},
            {"tooltip", tooltip},
            {"x", x},
            {"y", y},
            {"width", width},
            {"height", height},
            {"zIndex", zIndex},
            {"targetNodeId", targetNodeId.toString()},
            {"targetProperty", targetProperty},
            {"bindings", std::move(bindingsArr)}
        };
    }
};

struct UiKnob : public UiComponent {
    std::string filmstripPath;
    int frameCount = 1;
    bool isVertical = true;
    bool filmstripHorizontal = false;
    double currentValue = 0.0;
    double minValue = 0.0;
    double maxValue = 1.0;

    void accept(IUiVisitor* v) const override { v->visit(this); }
    UiKnob() { type = "UiKnob"; width = 60; height = 60; }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = UiComponent::toJson();
        obj["filmstripPath"] = filmstripPath;
        obj["frameCount"] = frameCount;
        obj["isVertical"] = isVertical;
        obj["filmstripHorizontal"] = filmstripHorizontal;
        obj["currentValue"] = currentValue;
        obj["minValue"] = minValue;
        obj["maxValue"] = maxValue;
        return obj;
    }
};

struct UiSlider : public UiComponent {
    std::string filmstripPath;
    int frameCount = 1;
    bool isVertical = true;
    bool filmstripHorizontal = false;
    double currentValue = 0.0;
    double minValue = 0.0;
    double maxValue = 1.0;

    void accept(IUiVisitor* v) const override { v->visit(this); }
    UiSlider() { type = "UiSlider"; width = 30; height = 120; }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = UiComponent::toJson();
        obj["filmstripPath"] = filmstripPath;
        obj["frameCount"] = frameCount;
        obj["isVertical"] = isVertical;
        obj["filmstripHorizontal"] = filmstripHorizontal;
        obj["currentValue"] = currentValue;
        obj["minValue"] = minValue;
        obj["maxValue"] = maxValue;
        return obj;
    }
};

struct UiButton : public UiComponent {
    std::string imagePathOn;
    std::string imagePathOff;
    bool isToggle = false;
    bool isPressed = false;

    void accept(IUiVisitor* v) const override { v->visit(this); }
    UiButton() { type = "UiButton"; width = 80; height = 30; }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = UiComponent::toJson();
        obj["imagePathOn"] = imagePathOn;
        obj["imagePathOff"] = imagePathOff;
        obj["isToggle"] = isToggle;
        obj["isPressed"] = isPressed;
        return obj;
    }
};

struct UiLabel : public UiComponent {
    std::string text;
    std::string font = "Arial";
    int fontSize = 12;
    std::string colorHex = "#FFFFFF";

    void accept(IUiVisitor* v) const override { v->visit(this); }
    UiLabel() { type = "UiLabel"; width = 100; height = 25; }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = UiComponent::toJson();
        obj["text"] = text;
        obj["font"] = font;
        obj["fontSize"] = fontSize;
        obj["colorHex"] = colorHex;
        return obj;
    }
};

struct UiShape : public UiComponent {
    std::string shapeType = "Rectangle";
    std::string fillColorHex = "#404040";
    std::string strokeColorHex = "#808080";
    int strokeWidth = 1;

    void accept(IUiVisitor* v) const override { v->visit(this); }
    UiShape() { type = "UiShape"; }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = UiComponent::toJson();
        obj["shapeType"] = shapeType;
        obj["fillColorHex"] = fillColorHex;
        obj["strokeColorHex"] = strokeColorHex;
        obj["strokeWidth"] = strokeWidth;
        return obj;
    }
};

struct UiImage : public UiComponent {
    std::string imagePath;

    void accept(IUiVisitor* v) const override { v->visit(this); }
    UiImage() { type = "UiImage"; }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = UiComponent::toJson();
        obj["imagePath"] = imagePath;
        return obj;
    }
};

struct UiMultiFrameImage : public UiComponent {
    std::string imagePath;
    int numFrames = 1;
    std::string orientation = "vertical";

    void accept(IUiVisitor* v) const override { v->visit(this); }
    UiMultiFrameImage() { type = "UiMultiFrameImage"; }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = UiComponent::toJson();
        obj["imagePath"] = imagePath;
        obj["numFrames"] = numFrames;
        obj["orientation"] = orientation;
        return obj;
    }
};

struct UiLine : public UiComponent {
    std::string color = "#FFFFFF";
    int thickness = 1;

    void accept(IUiVisitor* v) const override { v->visit(this); }
    UiLine() { type = "UiLine"; }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = UiComponent::toJson();
        obj["color"] = color;
        obj["thickness"] = thickness;
        return obj;
    }
};

struct UiMenu : public UiComponent {
    std::vector<std::string> options;
    std::string font = "Arial";
    int fontSize = 12;
    std::string textColorHex = "#FFFFFF";
    std::string bgColorHex = "#222222";

    void accept(IUiVisitor* v) const override { v->visit(this); }
    UiMenu() { type = "UiMenu"; width = 120; height = 24; }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = UiComponent::toJson();
        obj["options"] = options;
        obj["font"] = font;
        obj["fontSize"] = fontSize;
        obj["textColorHex"] = textColorHex;
        obj["bgColorHex"] = bgColorHex;
        return obj;
    }
};

struct UiXYPad : public UiComponent {
    std::string fillColorHex = "#000000";
    std::string indicatorColorHex = "#00FF00";
    double currentX = 0.5;
    double currentY = 0.5;

    void accept(IUiVisitor* v) const override { v->visit(this); }
    UiXYPad() { type = "UiXYPad"; width = 100; height = 100; }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = UiComponent::toJson();
        obj["fillColorHex"] = fillColorHex;
        obj["indicatorColorHex"] = indicatorColorHex;
        obj["currentX"] = currentX;
        obj["currentY"] = currentY;
        return obj;
    }
};

struct UiOscilloscope : public UiComponent {
    std::string lineColorHex = "#00FF00";
    std::string bgColorHex = "#000000";

    void accept(IUiVisitor* v) const override { v->visit(this); }
    UiOscilloscope() { type = "UiOscilloscope"; width = 150; height = 50; }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = UiComponent::toJson();
        obj["lineColorHex"] = lineColorHex;
        obj["bgColorHex"] = bgColorHex;
        return obj;
    }
};

struct UiKeyboard : public UiComponent {
    int loNote = 0;
    int hiNote = 127;
    std::string colorHex = "#FFFFFF";

    void accept(IUiVisitor* v) const override { v->visit(this); }
    UiKeyboard() { type = "UiKeyboard"; width = 400; height = 60; }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = UiComponent::toJson();
        obj["loNote"] = loNote;
        obj["hiNote"] = hiNote;
        obj["colorHex"] = colorHex;
        return obj;
    }
};

struct UiTab : public UiComponent {
    std::vector<std::string> pages;

    void accept(IUiVisitor* v) const override { v->visit(this); }
    UiTab() { type = "UiTab"; width = 200; height = 30; }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = UiComponent::toJson();
        obj["pages"] = pages;
        return obj;
    }
};
