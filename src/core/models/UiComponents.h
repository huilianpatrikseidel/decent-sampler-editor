#pragma once

#include <algorithm>
#include <cstdlib>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

#include "common/Utf8.h"
#include "common/Uuid.h"
#include "../CoreLibExport.h"
#include "../IUiVisitor.h"

/// Represents a Decent Sampler <binding> element attached to a control, state, menu option, or XY axis.
struct UiBinding {
    std::string type = "amp";           // amp, effect, control, modulator, general, keyboard_color
    std::string level = "instrument";   // ui, instrument, group, tag, midi
    int position = 0;                   // 0-based index
    int groupIndex = -1;                // explicit groupIndex (-1 => use position)
    int effectIndex = -1;               // explicit effectIndex (-1 => use position)
    int modulatorIndex = -1;            // explicit modulatorIndex (-1 => use position)
    int controlIndex = -1;              // explicit controlIndex (-1 => use position)
    std::string identifier;             // tag identifier when level == "tag"
    std::string tags;                   // generic comma-separated tags attribute
    std::string groupTags;              // typed groupTags
    std::string effectTags;             // typed effectTags
    std::string controlTags;            // typed controlTags
    std::string modulatorTags;          // typed modulatorTags
    std::string parameter;              // DS XML parameter token (e.g. FX_FILTER_FREQUENCY, ENABLED, TEXT)
    std::string translation = "linear"; // "linear", "table", "fixed_value"
    double translationOutputMin = 0.0;
    double translationOutputMax = 1.0;
    bool translationReverse = false;
    std::string translationTable;
    std::string translationValue = "1"; // string value for fixed_value (bool/number/text)
    std::string modBehavior = "set";    // "set", "add", "multiply"
    bool enabled = true;
    bool triggerOnLoad = true;
    ds::Uuid targetNodeId;              // Optional resolved editor node/macro ID for NodeMap & Undo cleanup

    [[nodiscard]] double translationValueNumber(double fallback = 0.0) const noexcept {
        if (translationValue.empty()) return fallback;
        const std::string low = ds::toLowerAscii(ds::trim(translationValue));
        if (low == "true") return 1.0;
        if (low == "false") return 0.0;
        char* end = nullptr;
        const double v = std::strtod(low.c_str(), &end);
        return (end && end != low.c_str()) ? v : fallback;
    }

    [[nodiscard]] bool translationValueBool(bool fallback = false) const noexcept {
        const std::string low = ds::toLowerAscii(ds::trim(translationValue));
        if (low == "true" || low == "1" || low == "yes") return true;
        if (low == "false" || low == "0" || low == "no") return false;
        return fallback;
    }

    [[nodiscard]] nlohmann::json toJson() const {
        return {
            {"type", type},
            {"level", level},
            {"position", position},
            {"groupIndex", groupIndex},
            {"effectIndex", effectIndex},
            {"modulatorIndex", modulatorIndex},
            {"controlIndex", controlIndex},
            {"identifier", identifier},
            {"tags", tags},
            {"groupTags", groupTags},
            {"effectTags", effectTags},
            {"controlTags", controlTags},
            {"modulatorTags", modulatorTags},
            {"parameter", parameter},
            {"translation", translation},
            {"translationOutputMin", translationOutputMin},
            {"translationOutputMax", translationOutputMax},
            {"translationReverse", translationReverse},
            {"translationTable", translationTable},
            {"translationValue", translationValue},
            {"modBehavior", modBehavior},
            {"enabled", enabled},
            {"triggerOnLoad", triggerOnLoad},
            {"targetNodeId", targetNodeId.toString(false)}
        };
    }

    [[nodiscard]] static UiBinding fromJson(const nlohmann::json& obj) {
        UiBinding b;
        if (!obj.is_object()) return b;
        b.type = obj.value("type", std::string("amp"));
        b.level = obj.value("level", std::string("instrument"));
        b.position = obj.value("position", 0);
        b.groupIndex = obj.value("groupIndex", -1);
        b.effectIndex = obj.value("effectIndex", -1);
        b.modulatorIndex = obj.value("modulatorIndex", -1);
        b.controlIndex = obj.value("controlIndex", -1);
        b.identifier = obj.value("identifier", std::string{});
        b.tags = obj.value("tags", std::string{});
        b.groupTags = obj.value("groupTags", std::string{});
        b.effectTags = obj.value("effectTags", std::string{});
        b.controlTags = obj.value("controlTags", std::string{});
        b.modulatorTags = obj.value("modulatorTags", std::string{});
        b.parameter = obj.value("parameter", std::string{});
        b.translation = obj.value("translation", std::string("linear"));
        b.translationOutputMin = obj.value("translationOutputMin", 0.0);
        b.translationOutputMax = obj.value("translationOutputMax", 1.0);
        b.translationReverse = obj.value("translationReverse", false);
        b.translationTable = obj.value("translationTable", std::string{});
        if (obj.contains("translationValue")) {
            if (obj["translationValue"].is_string()) {
                b.translationValue = obj["translationValue"].get<std::string>();
            } else if (obj["translationValue"].is_number()) {
                b.translationValue = ds::formatNumberCompact(obj["translationValue"].get<double>(), 6);
            } else if (obj["translationValue"].is_boolean()) {
                b.translationValue = obj["translationValue"].get<bool>() ? "true" : "false";
            }
        }
        b.modBehavior = obj.value("modBehavior", std::string("set"));
        b.enabled = obj.value("enabled", true);
        b.triggerOnLoad = obj.value("triggerOnLoad", true);
        if (obj.contains("targetNodeId") && obj["targetNodeId"].is_string()) {
            b.targetNodeId = ds::Uuid::fromString(obj["targetNodeId"].get<std::string>());
        }
        return b;
    }
};

namespace ds::ui_detail {

[[nodiscard]] inline nlohmann::json serializeBindingsArray(const std::vector<UiBinding>& list) {
    nlohmann::json arr = nlohmann::json::array();
    for (const auto& b : list) arr.push_back(b.toJson());
    return arr;
}

inline void deserializeBindingsArray(const nlohmann::json& obj, const char* key, std::vector<UiBinding>& out) {
    if (!obj.contains(key) || !obj[key].is_array()) return;
    out.clear();
    for (const auto& item : obj[key]) {
        out.push_back(UiBinding::fromJson(item));
    }
}

} // namespace ds::ui_detail

/// Represents a <state> child element for <button> or multi_state <control>.
struct UiControlState {
    std::string name;
    std::string mainImage;
    std::string hoverImage;
    std::string clickImage;
    std::vector<UiBinding> bindings;

    [[nodiscard]] nlohmann::json toJson() const {
        return {
            {"name", name},
            {"mainImage", mainImage},
            {"hoverImage", hoverImage},
            {"clickImage", clickImage},
            {"bindings", ds::ui_detail::serializeBindingsArray(bindings)}
        };
    }

    [[nodiscard]] static UiControlState fromJson(const nlohmann::json& obj) {
        UiControlState st;
        if (!obj.is_object()) return st;
        st.name = obj.value("name", std::string{});
        st.mainImage = obj.value("mainImage", std::string{});
        st.hoverImage = obj.value("hoverImage", std::string{});
        st.clickImage = obj.value("clickImage", std::string{});
        ds::ui_detail::deserializeBindingsArray(obj, "bindings", st.bindings);
        return st;
    }
};

/// Represents an <option> child element inside <menu>.
struct UiMenuOption {
    std::string name;
    std::vector<UiBinding> bindings;

    [[nodiscard]] nlohmann::json toJson() const {
        return {
            {"name", name},
            {"bindings", ds::ui_detail::serializeBindingsArray(bindings)}
        };
    }

    [[nodiscard]] static UiMenuOption fromJson(const nlohmann::json& obj) {
        UiMenuOption opt;
        if (!obj.is_object()) return opt;
        opt.name = obj.value("name", std::string{});
        ds::ui_detail::deserializeBindingsArray(obj, "bindings", opt.bindings);
        return opt;
    }
};

struct CORELIB_EXPORT UiComponent {
    ds::Uuid id = ds::Uuid::createUuid();
    std::string type;
    std::string name;
    std::string tabName = "main";
    std::string tags;
    std::string tooltip;
    double x = 0.0;
    double y = 0.0;
    double width = 50.0;
    double height = 50.0;
    int zIndex = 0;
    bool visible = true;
    bool enabled = true;

    std::vector<UiBinding> bindings;

    virtual ~UiComponent() = default;
    virtual void accept(IUiVisitor* /*v*/) const {}

    /// Translates component position by delta (overridden by endpoints-based components such as UiLine).
    virtual void setPosition(double newX, double newY) noexcept {
        x = newX;
        y = newY;
    }

    /// Resizes component frame (overridden by endpoints-based components such as UiLine).
    virtual void setFrame(double newX, double newY, double newW, double newH) noexcept {
        x = newX;
        y = newY;
        width = newW;
        height = newH;
    }

    /// Visits every UiBinding owned by this component (direct bindings + state/option/XY bindings).
    template <typename Fn>
    void forEachBinding(Fn&& fn);

    template <typename Fn>
    void forEachBinding(Fn&& fn) const;

    [[nodiscard]] virtual nlohmann::json toJson() const {
        return {
            {"id", id.toString()},
            {"type", type},
            {"name", name},
            {"tabName", tabName},
            {"tags", tags},
            {"tooltip", tooltip},
            {"x", x},
            {"y", y},
            {"width", width},
            {"height", height},
            {"zIndex", zIndex},
            {"visible", visible},
            {"enabled", enabled},
            {"bindings", ds::ui_detail::serializeBindingsArray(bindings)}
        };
    }
};

/// Shared base class for continuous/multi-state <labeled-knob>, <control>, and <slider> components.
struct UiControlBase : public UiComponent {
    std::string style = "rotary_vertical_drag";
    std::string parameterName;
    bool showLabel = true;
    std::string valueType = "float"; // float, integer, percent, multi_state, musical_time
    double minValue = 0.0;
    double maxValue = 1.0;
    double currentValue = 0.0;
    double defaultValue = 0.0;
    bool hasDefaultValue = false;

    std::string textColorHex = "#FFFFFFFF";
    int textSize = 12;
    std::string trackForegroundColorHex = "#FFE07A38";
    std::string trackBackgroundColorHex = "#FF3A3F4B";

    std::string filmstripPath;
    int frameCount = 1;
    bool filmstripHorizontal = false;

    std::string snapMode = "none"; // none, whole_numbers, tenths, hundredths, thousandths, stop_points
    std::string snapStopPoints;
    bool defeatSnapWithShift = false;
    double mouseDragSensitivity = 100.0;

    std::vector<UiControlState> states;

    [[nodiscard]] bool isLinearBarStyle() const noexcept {
        return style == "linear_bar" || style == "linear_bar_vertical";
    }

    [[nodiscard]] bool isVerticalLinearStyle() const noexcept {
        return style == "linear_vertical" || style == "linear_bar_vertical";
    }

    [[nodiscard]] bool isHorizontalLinearStyle() const noexcept {
        return style == "linear_horizontal" || style == "linear_bar";
    }

    [[nodiscard]] bool usesHorizontalDrag() const noexcept {
        return style == "rotary_horizontal_drag" || style == "linear_horizontal" ||
               style == "linear_bar" || style == "custom_skin_horizontal_drag";
    }

    [[nodiscard]] bool usesBothDragAxes() const noexcept {
        return style == "rotary_horizontal_vertical_drag" || style == "rotary";
    }

    void serializeControlFields(nlohmann::json& obj) const {
        obj["style"] = style;
        obj["parameterName"] = parameterName;
        obj["showLabel"] = showLabel;
        obj["valueType"] = valueType;
        obj["minValue"] = minValue;
        obj["maxValue"] = maxValue;
        obj["currentValue"] = currentValue;
        obj["defaultValue"] = defaultValue;
        obj["hasDefaultValue"] = hasDefaultValue;
        obj["textColorHex"] = textColorHex;
        obj["textSize"] = textSize;
        obj["trackForegroundColorHex"] = trackForegroundColorHex;
        obj["trackBackgroundColorHex"] = trackBackgroundColorHex;
        obj["filmstripPath"] = filmstripPath;
        obj["frameCount"] = frameCount;
        obj["filmstripHorizontal"] = filmstripHorizontal;
        obj["snapMode"] = snapMode;
        obj["snapStopPoints"] = snapStopPoints;
        obj["defeatSnapWithShift"] = defeatSnapWithShift;
        obj["mouseDragSensitivity"] = mouseDragSensitivity;
        nlohmann::json stArr = nlohmann::json::array();
        for (const auto& s : states) stArr.push_back(s.toJson());
        obj["states"] = std::move(stArr);
    }

    void deserializeControlFields(const nlohmann::json& obj) {
        style = obj.value("style", style);
        parameterName = obj.value("parameterName", std::string{});
        showLabel = obj.value("showLabel", showLabel);
        valueType = obj.value("valueType", std::string("float"));
        minValue = obj.value("minValue", 0.0);
        maxValue = obj.value("maxValue", 1.0);
        currentValue = obj.value("currentValue", 0.0);
        defaultValue = obj.value("defaultValue", 0.0);
        hasDefaultValue = obj.value("hasDefaultValue", false);
        textColorHex = obj.value("textColorHex", std::string("#FFFFFFFF"));
        textSize = obj.value("textSize", 12);
        trackForegroundColorHex = obj.value("trackForegroundColorHex", std::string("#FFE07A38"));
        trackBackgroundColorHex = obj.value("trackBackgroundColorHex", std::string("#FF3A3F4B"));
        filmstripPath = obj.value("filmstripPath", std::string{});
        frameCount = obj.value("frameCount", 1);
        filmstripHorizontal = obj.value("filmstripHorizontal", false);
        snapMode = obj.value("snapMode", std::string("none"));
        snapStopPoints = obj.value("snapStopPoints", std::string{});
        defeatSnapWithShift = obj.value("defeatSnapWithShift", false);
        mouseDragSensitivity = obj.value("mouseDragSensitivity", 100.0);
        states.clear();
        if (obj.contains("states") && obj["states"].is_array()) {
            for (const auto& st : obj["states"]) {
                states.push_back(UiControlState::fromJson(st));
            }
        }
    }
};

struct UiKnob : public UiControlBase {
    void accept(IUiVisitor* v) const override { v->visit(this); }
    UiKnob() {
        type = "UiKnob";
        width = 68.0;
        height = 80.0;
        style = "rotary_vertical_drag";
        showLabel = true;
    }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = UiComponent::toJson();
        serializeControlFields(obj);
        return obj;
    }
};

struct UiSlider : public UiControlBase {
    void accept(IUiVisitor* v) const override { v->visit(this); }
    UiSlider() {
        type = "UiSlider";
        width = 28.0;
        height = 76.0;
        style = "linear_vertical";
        showLabel = false;
    }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = UiComponent::toJson();
        serializeControlFields(obj);
        return obj;
    }
};

struct UiButton : public UiComponent {
    std::string style = "text"; // "text" | "image"
    int stateIndex = 0;         // 0-based active <state> index (value attribute)
    std::string mainImage;
    std::string hoverImage;
    std::string clickImage;
    double disabledOpacity = 0.5;
    std::vector<UiControlState> states;

    void accept(IUiVisitor* v) const override { v->visit(this); }
    UiButton() {
        type = "UiButton";
        width = 110.0;
        height = 28.0;
    }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = UiComponent::toJson();
        obj["style"] = style;
        obj["stateIndex"] = stateIndex;
        obj["mainImage"] = mainImage;
        obj["hoverImage"] = hoverImage;
        obj["clickImage"] = clickImage;
        obj["disabledOpacity"] = disabledOpacity;
        nlohmann::json stArr = nlohmann::json::array();
        for (const auto& s : states) stArr.push_back(s.toJson());
        obj["states"] = std::move(stArr);
        return obj;
    }
};

struct UiLabel : public UiComponent {
    std::string text;
    std::string font = "Arial";
    int fontSize = 12;
    std::string colorHex = "#FFFFFFFF";
    std::string hAlign = "center";          // left, center, right
    std::string vAlign = "center";          // top, center, bottom
    std::string orientation = "horizontal"; // horizontal, vertical_up, vertical_down

    void accept(IUiVisitor* v) const override { v->visit(this); }
    UiLabel() {
        type = "UiLabel";
        width = 120.0;
        height = 24.0;
    }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = UiComponent::toJson();
        obj["text"] = text;
        obj["font"] = font;
        obj["fontSize"] = fontSize;
        obj["colorHex"] = colorHex;
        obj["hAlign"] = hAlign;
        obj["vAlign"] = vAlign;
        obj["orientation"] = orientation;
        return obj;
    }
};

struct UiShape : public UiComponent {
    std::string shapeType = "Rectangle";
    std::string fillColorHex = "#FF808080";
    std::string strokeColorHex = "#00000000";
    int strokeWidth = 0; // Decent Sampler <rectangle> defaults borderThickness=0

    void accept(IUiVisitor* v) const override { v->visit(this); }
    UiShape() {
        type = "UiShape";
        width = 140.0;
        height = 80.0;
    }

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
    std::string aspectRatioMode = "preserve"; // preserve, stretch
    double opacity = 1.0;

    void accept(IUiVisitor* v) const override { v->visit(this); }
    UiImage() {
        type = "UiImage";
        width = 120.0;
        height = 80.0;
    }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = UiComponent::toJson();
        obj["imagePath"] = imagePath;
        obj["aspectRatioMode"] = aspectRatioMode;
        obj["opacity"] = opacity;
        return obj;
    }
};

struct UiMultiFrameImage : public UiComponent {
    std::string imagePath;
    int numFrames = 1;
    int frameRate = 24;
    std::string orientation = "vertical";        // vertical, horizontal
    std::string playbackMode = "forward_loop";   // forward_loop, forward_once, reverse_loop, reverse_once, ping_pong_loop, stopped
    double opacity = 1.0;

    void accept(IUiVisitor* v) const override { v->visit(this); }
    UiMultiFrameImage() {
        type = "UiMultiFrameImage";
        width = 64.0;
        height = 64.0;
    }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = UiComponent::toJson();
        obj["imagePath"] = imagePath;
        obj["numFrames"] = numFrames;
        obj["frameRate"] = frameRate;
        obj["orientation"] = orientation;
        obj["playbackMode"] = playbackMode;
        obj["opacity"] = opacity;
        return obj;
    }
};

struct UiLine : public UiComponent {
    double x1 = 0.0;
    double y1 = 0.0;
    double x2 = 120.0;
    double y2 = 0.0;
    std::string color = "#FFFFFFFF";
    double thickness = 1.0;

    void accept(IUiVisitor* v) const override { v->visit(this); }
    UiLine() {
        type = "UiLine";
        syncBoundsFromEndpoints();
    }

    void syncBoundsFromEndpoints() noexcept {
        x = std::min(x1, x2);
        y = std::min(y1, y2);
        width = std::max(1.0, std::abs(x2 - x1));
        height = std::max(1.0, std::abs(y2 - y1));
    }

    void setPosition(double newX, double newY) noexcept override {
        const double dx = newX - x;
        const double dy = newY - y;
        x1 += dx;
        y1 += dy;
        x2 += dx;
        y2 += dy;
        syncBoundsFromEndpoints();
    }

    void setFrame(double newX, double newY, double newW, double newH) noexcept override {
        const bool leftToRight = (x1 <= x2);
        const bool topToBottom = (y1 <= y2);
        x1 = leftToRight ? newX : (newX + newW);
        x2 = leftToRight ? (newX + newW) : newX;
        y1 = topToBottom ? newY : (newY + newH);
        y2 = topToBottom ? (newY + newH) : newY;
        syncBoundsFromEndpoints();
    }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = UiComponent::toJson();
        obj["x1"] = x1;
        obj["y1"] = y1;
        obj["x2"] = x2;
        obj["y2"] = y2;
        obj["color"] = color;
        obj["thickness"] = thickness;
        return obj;
    }
};

struct UiMenu : public UiComponent {
    int selectedIndex = 1; // 1-based option index per DS specification (0 = none/placeholder)
    bool requireSelection = true;
    std::string placeholderText = "Choose...";
    std::string font = "Arial";
    int fontSize = 12;
    std::string textColorHex = "#FFFFFFFF";
    std::string bgColorHex = "#FF222222";
    std::string highlightedTextColorHex = "#FF000000";
    std::string highlightedBgColorHex = "#FFCCCCCC";
    std::string hAlign = "left";
    std::string vAlign = "center";
    std::vector<UiMenuOption> optionItems;

    void accept(IUiVisitor* v) const override { v->visit(this); }
    UiMenu() {
        type = "UiMenu";
        width = 120.0;
        height = 28.0;
    }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = UiComponent::toJson();
        obj["selectedIndex"] = selectedIndex;
        obj["requireSelection"] = requireSelection;
        obj["placeholderText"] = placeholderText;
        obj["font"] = font;
        obj["fontSize"] = fontSize;
        obj["textColorHex"] = textColorHex;
        obj["bgColorHex"] = bgColorHex;
        obj["highlightedTextColorHex"] = highlightedTextColorHex;
        obj["highlightedBgColorHex"] = highlightedBgColorHex;
        obj["hAlign"] = hAlign;
        obj["vAlign"] = vAlign;
        nlohmann::json optsArr = nlohmann::json::array();
        for (const auto& opt : optionItems) optsArr.push_back(opt.toJson());
        obj["optionItems"] = std::move(optsArr);
        return obj;
    }
};

struct UiXYPad : public UiComponent {
    std::string parameterName;
    std::string fillColorHex = "#FF121418";
    std::string outlineColorHex = "#FF454B58";
    std::string indicatorColorHex = "#FFE07A38";
    std::string markerOutlineColorHex = "#FFFFFFFF";
    double markerDiameter = 10.0;
    double currentX = 0.5;
    double currentY = 0.5;
    std::vector<UiBinding> xBindings;
    std::vector<UiBinding> yBindings;

    void accept(IUiVisitor* v) const override { v->visit(this); }
    UiXYPad() {
        type = "UiXYPad";
        width = 120.0;
        height = 100.0;
    }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = UiComponent::toJson();
        obj["parameterName"] = parameterName;
        obj["fillColorHex"] = fillColorHex;
        obj["outlineColorHex"] = outlineColorHex;
        obj["indicatorColorHex"] = indicatorColorHex;
        obj["markerOutlineColorHex"] = markerOutlineColorHex;
        obj["markerDiameter"] = markerDiameter;
        obj["currentX"] = currentX;
        obj["currentY"] = currentY;
        obj["xBindings"] = ds::ui_detail::serializeBindingsArray(xBindings);
        obj["yBindings"] = ds::ui_detail::serializeBindingsArray(yBindings);
        return obj;
    }
};

struct UiOscilloscope : public UiComponent {
    std::string lineColorHex = "#FF00FF88";
    std::string bgColorHex = "#FF101010";
    double lineThickness = 1.5;
    bool showCenterLine = false;

    void accept(IUiVisitor* v) const override { v->visit(this); }
    UiOscilloscope() {
        type = "UiOscilloscope";
        width = 180.0;
        height = 60.0;
    }

    [[nodiscard]] nlohmann::json toJson() const override {
        nlohmann::json obj = UiComponent::toJson();
        obj["lineColorHex"] = lineColorHex;
        obj["bgColorHex"] = bgColorHex;
        obj["lineThickness"] = lineThickness;
        obj["showCenterLine"] = showCenterLine;
        return obj;
    }
};

template <typename Fn>
inline void UiComponent::forEachBinding(Fn&& fn) {
    for (auto& b : bindings) fn(b);
    if (type == "UiKnob" || type == "UiSlider") {
        for (auto& st : static_cast<UiControlBase*>(this)->states) {
            for (auto& b : st.bindings) fn(b);
        }
    } else if (type == "UiButton") {
        for (auto& st : static_cast<UiButton*>(this)->states) {
            for (auto& b : st.bindings) fn(b);
        }
    } else if (type == "UiMenu") {
        for (auto& opt : static_cast<UiMenu*>(this)->optionItems) {
            for (auto& b : opt.bindings) fn(b);
        }
    } else if (type == "UiXYPad") {
        auto* xy = static_cast<UiXYPad*>(this);
        for (auto& b : xy->xBindings) fn(b);
        for (auto& b : xy->yBindings) fn(b);
    }
}

template <typename Fn>
inline void UiComponent::forEachBinding(Fn&& fn) const {
    for (const auto& b : bindings) fn(b);
    if (type == "UiKnob" || type == "UiSlider") {
        for (const auto& st : static_cast<const UiControlBase*>(this)->states) {
            for (const auto& b : st.bindings) fn(b);
        }
    } else if (type == "UiButton") {
        for (const auto& st : static_cast<const UiButton*>(this)->states) {
            for (const auto& b : st.bindings) fn(b);
        }
    } else if (type == "UiMenu") {
        for (const auto& opt : static_cast<const UiMenu*>(this)->optionItems) {
            for (const auto& b : opt.bindings) fn(b);
        }
    } else if (type == "UiXYPad") {
        const auto* xy = static_cast<const UiXYPad*>(this);
        for (const auto& b : xy->xBindings) fn(b);
        for (const auto& b : xy->yBindings) fn(b);
    }
}
