#include "DsUiBuilder.h"

#include <algorithm>
#include <vector>

#include "common/DsColor.h"
#include "common/Utf8.h"
#include "../../core/IUiVisitor.h"
#include "../../core/models/UiComponents.h"
#include "../../export/BundleExporter.h"
#include "DsEffectBuilder.h"

namespace {

std::string toDsColorArgb(std::string_view hex) {
    return ds::toDsXmlArgb(hex, "FFFFFFFF");
}

std::string resolveUiAsset(const std::string& path, bool isBundle) {
    if (path.empty()) return {};
    return isBundle ? BundleExporter::getSafeExportName(path, false) : path;
}

const char* bgModeToXml(BgMode mode) noexcept {
    switch (mode) {
        case BgMode::Center: return "center";
        case BgMode::Absolute: return "absolute";
        case BgMode::TopLeft: return "top_left";
        case BgMode::Stretch:
        default: return "stretch";
    }
}

void writeSingleBinding(DsNode* parentNode, const UiBinding& b, const ProjectManager* pm) {
    // Expand GlobalMacro references directly into per-group bindings on export.
    if (!b.targetNodeId.isNull() && b.parameter.empty()) {
        if (Node* targetNode = pm->getNode(b.targetNodeId)) {
            DsNode* bn = parentNode->addChild("binding");
            std::string bType = b.type.empty() ? "effect" : b.type;
            if (targetNode->type == "SampleGroup") bType = "amp";
            bn->setAttribute("type", bType);
            bn->setAttribute("level", bType == "effect" ? "instrument" : "group");
            if (bType == "effect") {
                const int pos = DsEffectBuilder::getEffectPosition(pm, targetNode);
                if (pos >= 0) bn->setAttribute("position", pos);
            }
            return;
        }
        for (const auto& macro : pm->getAudioState()->getGlobalMacros()) {
            if (macro.id != b.targetNodeId) continue;
            const std::string macroSource = "MACRO_" + macro.id.toString(false);
            std::vector<const SampleGroup*> orderedGroups;
            for (const auto& [gnid, gnptr] : pm->getAllNodes()) {
                (void)gnid;
                if (gnptr && gnptr->type == "SampleGroup" &&
                    !static_cast<const SampleGroup*>(gnptr.get())->isSynthContainer) {
                    orderedGroups.push_back(static_cast<const SampleGroup*>(gnptr.get()));
                }
            }
            std::sort(orderedGroups.begin(), orderedGroups.end(), [](const SampleGroup* a, const SampleGroup* b2) {
                if (a->orderIndex != b2->orderIndex) return a->orderIndex < b2->orderIndex;
                return a->id.toString() < b2->id.toString();
            });
            for (size_t gi = 0; gi < orderedGroups.size(); ++gi) {
                const SampleGroup* sg = orderedGroups[gi];
                for (const auto& r : sg->routings) {
                    if (r.source != macroSource) continue;
                    DsNode* bn = parentNode->addChild("binding");
                    std::string bType = "amp";
                    std::string translatedParam = ds::toUpperAscii(r.destination);
                    if (r.destination.starts_with("AmpEnv_")) {
                        translatedParam = "ENV_" + ds::toUpperAscii(r.destination.substr(7));
                    } else if (r.destination == "Pitch") {
                        translatedParam = "GROUP_TUNING";
                    } else if (r.destination == "Volume") {
                        translatedParam = "AMP_VOLUME";
                    } else if (r.destination == "Pan") {
                        translatedParam = "PAN";
                    }
                    bn->setAttribute("type", bType);
                    bn->setAttribute("level", "group");
                    bn->setAttribute("groupIndex", static_cast<int>(gi));
                    bn->setAttribute("parameter", translatedParam);
                    bn->setAttribute("translation", "linear");
                    double paramMax = 1.0;
                    if (translatedParam == "GROUP_TUNING") paramMax = 12.0;
                    bn->setAttribute("translationOutputMin", 0.0);
                    bn->setAttribute("translationOutputMax", paramMax * r.amount);
                }
            }
            return;
        }
        return;
    }

    if (b.parameter.empty()) return;
    DsNode* bn = parentNode->addChild("binding");
    bn->setAttribute("type", b.type.empty() ? "amp" : b.type);
    bn->setAttribute("level", b.level.empty() ? "instrument" : b.level);

    if (b.groupIndex >= 0) bn->setAttribute("groupIndex", b.groupIndex);
    if (b.effectIndex >= 0) bn->setAttribute("effectIndex", b.effectIndex);
    if (b.modulatorIndex >= 0) bn->setAttribute("modulatorIndex", b.modulatorIndex);
    if (b.controlIndex >= 0) bn->setAttribute("controlIndex", b.controlIndex);

    const bool hasTypedTags = !b.groupTags.empty() || !b.effectTags.empty() ||
                              !b.controlTags.empty() || !b.modulatorTags.empty() || !b.tags.empty();
    if ((b.type == "effect" || b.type == "modulator" || b.level == "instrument") && !hasTypedTags &&
        b.groupIndex < 0 && b.effectIndex < 0 && b.modulatorIndex < 0 && b.controlIndex < 0) {
        bn->setAttribute("position", b.position);
    } else if (b.position > 0 && b.groupIndex < 0 && b.effectIndex < 0 &&
               b.modulatorIndex < 0 && b.controlIndex < 0) {
        bn->setAttribute("position", b.position);
    } else if (b.level == "group" && b.groupIndex < 0 && !hasTypedTags && b.identifier.empty()) {
        bn->setAttribute("position", b.position);
    }

    if (!b.identifier.empty()) bn->setAttribute("identifier", b.identifier);
    if (!b.tags.empty()) bn->setAttribute("tags", b.tags);
    if (!b.groupTags.empty()) bn->setAttribute("groupTags", b.groupTags);
    if (!b.effectTags.empty()) bn->setAttribute("effectTags", b.effectTags);
    if (!b.controlTags.empty()) bn->setAttribute("controlTags", b.controlTags);
    if (!b.modulatorTags.empty()) bn->setAttribute("modulatorTags", b.modulatorTags);

    bn->setAttribute("parameter", b.parameter);
    const std::string tr = b.translation.empty() ? "linear" : b.translation;
    if (tr != "none") {
        bn->setAttribute("translation", tr);
        if (tr == "linear") {
            bn->setAttribute("translationOutputMin", b.translationOutputMin);
            bn->setAttribute("translationOutputMax", b.translationOutputMax);
            if (b.translationReverse) bn->setAttribute("translationReverse", "true");
        } else if (tr == "table" && !b.translationTable.empty()) {
            bn->setAttribute("translationTable", b.translationTable);
        } else if (tr == "fixed_value") {
            bn->setAttribute("translationValue", b.translationValue);
        }
    }
    if (!b.modBehavior.empty() && b.modBehavior != "set") {
        bn->setAttribute("modBehavior", b.modBehavior);
    }
    if (!b.enabled) bn->setAttribute("enabled", "false");
    if (!b.triggerOnLoad) bn->setAttribute("triggerOnLoad", "false");
}

void writeBindingsList(DsNode* parentNode, const std::vector<UiBinding>& list, const ProjectManager* pm) {
    for (const auto& b : list) {
        writeSingleBinding(parentNode, b, pm);
    }
}

void writeCommonUiAttrs(DsNode* node, const UiComponent* c) {
    node->setAttribute("x", c->x);
    node->setAttribute("y", c->y);
    node->setAttribute("width", c->width);
    node->setAttribute("height", c->height);
    if (!c->tags.empty()) node->setAttribute("tags", c->tags);
    if (!c->tooltip.empty()) node->setAttribute("tooltip", c->tooltip);
    if (!c->visible) node->setAttribute("visible", "false");
    if (!c->enabled) node->setAttribute("enabled", "false");
}

void writeStatesList(DsNode* parentNode, const std::vector<UiControlState>& states,
                     const ProjectManager* pm, bool isBundle) {
    for (const auto& st : states) {
        DsNode* stNode = parentNode->addChild("state");
        if (!st.name.empty()) stNode->setAttribute("name", st.name);
        if (!st.mainImage.empty()) stNode->setAttribute("mainImage", resolveUiAsset(st.mainImage, isBundle));
        if (!st.hoverImage.empty()) stNode->setAttribute("hoverImage", resolveUiAsset(st.hoverImage, isBundle));
        if (!st.clickImage.empty()) stNode->setAttribute("clickImage", resolveUiAsset(st.clickImage, isBundle));
        writeBindingsList(stNode, st.bindings, pm);
    }
}

void writeControlElement(DsNode* tabNode, const UiControlBase* ctrl,
                         const ProjectManager* pm, bool isBundle, bool defaultLabel) {
    const bool useLabeledTag = ctrl->showLabel && ctrl->style == "rotary_vertical_drag" &&
                               ctrl->filmstripPath.empty() && ctrl->states.empty();
    DsNode* cNode = tabNode->addChild(useLabeledTag ? "labeled-knob" : "control");
    writeCommonUiAttrs(cNode, ctrl);

    if (!ctrl->parameterName.empty()) cNode->setAttribute("parameterName", ctrl->parameterName);
    if (!ctrl->name.empty()) cNode->setAttribute("label", ctrl->name);
    if (!useLabeledTag && ctrl->showLabel != defaultLabel) {
        cNode->setAttribute("showLabel", ctrl->showLabel ? "true" : "false");
    }
    if (!useLabeledTag && !ctrl->style.empty()) {
        cNode->setAttribute("style", ctrl->style);
    }
    if (!ctrl->valueType.empty() && ctrl->valueType != "float") {
        cNode->setAttribute("valueType", ctrl->valueType);
    }
    cNode->setAttribute("minValue", ctrl->minValue);
    cNode->setAttribute("maxValue", ctrl->maxValue);
    cNode->setAttribute("value", ctrl->currentValue);
    if (ctrl->hasDefaultValue) cNode->setAttribute("defaultValue", ctrl->defaultValue);

    cNode->setAttribute("textColor", toDsColorArgb(ctrl->textColorHex));
    cNode->setAttribute("textSize", ctrl->textSize);
    cNode->setAttribute("trackForegroundColor", toDsColorArgb(ctrl->trackForegroundColorHex));
    cNode->setAttribute("trackBackgroundColor", toDsColorArgb(ctrl->trackBackgroundColorHex));

    if (!ctrl->filmstripPath.empty()) {
        cNode->setAttribute("customSkinImage", resolveUiAsset(ctrl->filmstripPath, isBundle));
        cNode->setAttribute("customSkinNumFrames", ctrl->frameCount);
        cNode->setAttribute("customSkinImageOrientation", ctrl->filmstripHorizontal ? "horizontal" : "vertical");
    }
    if (!ctrl->snapMode.empty() && ctrl->snapMode != "none") {
        cNode->setAttribute("snapMode", ctrl->snapMode);
    }
    if (!ctrl->snapStopPoints.empty()) cNode->setAttribute("snapStopPoints", ctrl->snapStopPoints);
    if (ctrl->defeatSnapWithShift) cNode->setAttribute("defeatSnapWithShift", "true");
    if (ctrl->mouseDragSensitivity != 100.0) {
        cNode->setAttribute("mouseDragSensitivity", ctrl->mouseDragSensitivity);
    }

    writeStatesList(cNode, ctrl->states, pm, isBundle);
    writeBindingsList(cNode, ctrl->bindings, pm);
}

} // namespace

void DsUiBuilder::buildUi(DsNode* rootUi, const ProjectManager* pm,
                          const std::string& bgImageName, bool isBundle) {
    const auto* uiState = pm->getUiState();
    rootUi->setAttribute("width", uiState ? uiState->getWidth() : 812);
    rootUi->setAttribute("height", uiState ? uiState->getHeight() : 375);
    if (!bgImageName.empty()) {
        rootUi->setAttribute("bgImage", bgImageName);
    } else if (uiState && !uiState->getBgImage().empty()) {
        rootUi->setAttribute("bgImage", resolveUiAsset(uiState->getBgImage(), isBundle));
    }
    if (uiState && !uiState->getCoverArt().empty()) {
        rootUi->setAttribute("coverArt", resolveUiAsset(uiState->getCoverArt(), isBundle));
    }
    if (uiState && !uiState->getBgColorHex().empty()) {
        rootUi->setAttribute("bgColor", toDsColorArgb(uiState->getBgColorHex()));
    }
    if (uiState) {
        rootUi->setAttribute("bgMode", bgModeToXml(uiState->getBgMode()));
        if (!uiState->getLayoutMode().empty()) {
            rootUi->setAttribute("layoutMode", uiState->getLayoutMode());
        }
    }

    DsNode* kbNode = rootUi->addChild("keyboard");
    for (const auto& color : pm->getAudioState()->getKeyboardColors()) {
        DsNode* colorNode = kbNode->addChild("color");
        colorNode->setAttribute("loNote", color.loNote);
        colorNode->setAttribute("hiNote", color.hiNote);
        colorNode->setAttribute("color", toDsColorArgb(color.color));
    }

    // Export a single <tab name="main"> per official Decent Sampler specification.
    DsNode* tabNode = rootUi->addChild("tab");
    tabNode->setAttribute("name", "main");

    class UiTranspileVisitor : public IUiVisitor {
        DsNode* tabNode;
        const ProjectManager* pm;
        bool isBundle;

    public:
        UiTranspileVisitor(DsNode* t, const ProjectManager* p, bool b)
            : tabNode(t), pm(p), isBundle(b) {}

        void visit(const UiKnob* k) override {
            writeControlElement(tabNode, k, pm, isBundle, true);
        }

        void visit(const UiSlider* s) override {
            writeControlElement(tabNode, s, pm, isBundle, false);
        }

        void visit(const UiButton* b) override {
            DsNode* bNode = tabNode->addChild("button");
            writeCommonUiAttrs(bNode, b);
            bNode->setAttribute("style", b->style.empty() ? "text" : b->style);
            bNode->setAttribute("value", b->stateIndex);
            if (!b->mainImage.empty()) bNode->setAttribute("mainImage", resolveUiAsset(b->mainImage, isBundle));
            if (!b->hoverImage.empty()) bNode->setAttribute("hoverImage", resolveUiAsset(b->hoverImage, isBundle));
            if (!b->clickImage.empty()) bNode->setAttribute("clickImage", resolveUiAsset(b->clickImage, isBundle));
            if (b->disabledOpacity != 0.5) bNode->setAttribute("disabled", b->disabledOpacity);
            writeStatesList(bNode, b->states, pm, isBundle);
            writeBindingsList(bNode, b->bindings, pm);
        }

        void visit(const UiLabel* l) override {
            DsNode* lNode = tabNode->addChild("label");
            writeCommonUiAttrs(lNode, l);
            lNode->setAttribute("text", l->text);
            lNode->setAttribute("textColor", toDsColorArgb(l->colorHex));
            lNode->setAttribute("textSize", l->fontSize);
            if (!l->hAlign.empty() && l->hAlign != "center") lNode->setAttribute("hAlign", l->hAlign);
            if (!l->vAlign.empty() && l->vAlign != "center") lNode->setAttribute("vAlign", l->vAlign);
            if (!l->orientation.empty() && l->orientation != "horizontal") {
                lNode->setAttribute("orientation", l->orientation);
            }
            writeBindingsList(lNode, l->bindings, pm);
        }

        void visit(const UiMenu* m) override {
            DsNode* mNode = tabNode->addChild("menu");
            writeCommonUiAttrs(mNode, m);
            mNode->setAttribute("value", m->selectedIndex);
            mNode->setAttribute("requireSelection", m->requireSelection ? "true" : "false");
            if (!m->placeholderText.empty()) mNode->setAttribute("placeholderText", m->placeholderText);
            mNode->setAttribute("textSize", m->fontSize);
            mNode->setAttribute("textColor", toDsColorArgb(m->textColorHex));
            mNode->setAttribute("backgroundColor", toDsColorArgb(m->bgColorHex));
            mNode->setAttribute("highlightedTextColor", toDsColorArgb(m->highlightedTextColorHex));
            mNode->setAttribute("highlightedBackgroundColor", toDsColorArgb(m->highlightedBgColorHex));
            if (!m->hAlign.empty() && m->hAlign != "left") mNode->setAttribute("hAlign", m->hAlign);
            if (!m->vAlign.empty() && m->vAlign != "center") mNode->setAttribute("vAlign", m->vAlign);
            for (const auto& opt : m->optionItems) {
                DsNode* optNode = mNode->addChild("option");
                optNode->setAttribute("name", opt.name);
                writeBindingsList(optNode, opt.bindings, pm);
            }
            writeBindingsList(mNode, m->bindings, pm);
        }

        void visit(const UiXYPad* p) override {
            DsNode* pNode = tabNode->addChild("xyPad");
            writeCommonUiAttrs(pNode, p);
            if (!p->parameterName.empty()) pNode->setAttribute("parameterName", p->parameterName);
            pNode->setAttribute("xValue", p->currentX);
            pNode->setAttribute("yValue", p->currentY);
            pNode->setAttribute("markerDiameter", p->markerDiameter);
            pNode->setAttribute("bgColor", toDsColorArgb(p->fillColorHex));
            pNode->setAttribute("outlineColor", toDsColorArgb(p->outlineColorHex));
            pNode->setAttribute("markerFillColor", toDsColorArgb(p->indicatorColorHex));
            pNode->setAttribute("markerOutlineColor", toDsColorArgb(p->markerOutlineColorHex));
            if (!p->xBindings.empty()) {
                DsNode* xNode = pNode->addChild("x");
                writeBindingsList(xNode, p->xBindings, pm);
            }
            if (!p->yBindings.empty()) {
                DsNode* yNode = pNode->addChild("y");
                writeBindingsList(yNode, p->yBindings, pm);
            }
            writeBindingsList(pNode, p->bindings, pm);
        }

        void visit(const UiShape* s) override {
            DsNode* rNode = tabNode->addChild("rectangle");
            writeCommonUiAttrs(rNode, s);
            rNode->setAttribute("fillColor", toDsColorArgb(s->fillColorHex));
            if (s->strokeWidth > 0) {
                rNode->setAttribute("borderColor", toDsColorArgb(s->strokeColorHex));
                rNode->setAttribute("borderThickness", s->strokeWidth);
            }
        }

        void visit(const UiImage* i) override {
            DsNode* iNode = tabNode->addChild("image");
            writeCommonUiAttrs(iNode, i);
            iNode->setAttribute("path", resolveUiAsset(i->imagePath, isBundle));
            if (!i->aspectRatioMode.empty()) iNode->setAttribute("aspectRatioMode", i->aspectRatioMode);
            if (i->opacity != 1.0) iNode->setAttribute("opacity", i->opacity);
        }

        void visit(const UiOscilloscope* o) override {
            DsNode* oNode = tabNode->addChild("oscilloscope");
            writeCommonUiAttrs(oNode, o);
            oNode->setAttribute("backgroundColor", toDsColorArgb(o->bgColorHex));
            oNode->setAttribute("waveColor", toDsColorArgb(o->lineColorHex));
            oNode->setAttribute("lineThickness", o->lineThickness);
            if (o->showCenterLine) oNode->setAttribute("showCenterLine", "true");
        }

        void visit(const UiLine* l) override {
            DsNode* lNode = tabNode->addChild("line");
            lNode->setAttribute("x1", l->x1);
            lNode->setAttribute("y1", l->y1);
            lNode->setAttribute("x2", l->x2);
            lNode->setAttribute("y2", l->y2);
            lNode->setAttribute("lineColor", toDsColorArgb(l->color));
            lNode->setAttribute("lineThickness", l->thickness);
            if (!l->visible) lNode->setAttribute("visible", "false");
        }

        void visit(const UiMultiFrameImage* m) override {
            DsNode* mNode = tabNode->addChild("multiFrameImage");
            writeCommonUiAttrs(mNode, m);
            mNode->setAttribute("path", resolveUiAsset(m->imagePath, isBundle));
            mNode->setAttribute("numFrames", m->numFrames);
            mNode->setAttribute("frameRate", m->frameRate);
            mNode->setAttribute("sourceFormat",
                                m->orientation == "horizontal" ? "horizontal_image_strip" : "vertical_image_strip");
            if (!m->playbackMode.empty() && m->playbackMode != "forward_loop") {
                mNode->setAttribute("playbackMode", m->playbackMode);
            }
            if (m->opacity != 1.0) mNode->setAttribute("opacity", m->opacity);
        }
    };

    std::vector<const UiComponent*> sorted;
    sorted.reserve(pm->getAllUiComponents().size());
    for (const auto& [id, comp] : pm->getAllUiComponents()) {
        (void)id;
        if (comp) sorted.push_back(comp.get());
    }
    std::stable_sort(sorted.begin(), sorted.end(), [](const UiComponent* a, const UiComponent* b) {
        return a->zIndex < b->zIndex;
    });

    UiTranspileVisitor visitor(tabNode, pm, isBundle);
    for (const UiComponent* comp : sorted) {
        comp->accept(&visitor);
    }
}
