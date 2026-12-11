#include "DsUiBuilder.h"

#include "common/Utf8.h"
#include "../../core/IUiVisitor.h"
#include "../../core/models/UiComponents.h"
#include "../../export/BundleExporter.h"
#include "DsEffectBuilder.h"

namespace {

std::string toDsColorArgb(std::string_view hex) {
    std::string stripped = ds::replaceAll(hex, "#", "");
    if (stripped.size() == 8) return stripped;
    if (stripped.size() == 6) return "FF" + stripped;
    return "FFFFFFFF";
}

std::string resolveUiAsset(const std::string& path, bool isBundle) {
    if (path.empty()) return {};
    return isBundle ? BundleExporter::getSafeExportName(path, false) : path;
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
    if (uiState && !uiState->getBgColorHex().empty()) {
        rootUi->setAttribute("bgColor", toDsColorArgb(uiState->getBgColorHex()));
    }

    DsNode* kbNode = rootUi->addChild("keyboard");
    for (const auto& color : pm->getAudioState()->getKeyboardColors()) {
        DsNode* colorNode = kbNode->addChild("color");
        colorNode->setAttribute("loNote", color.loNote);
        colorNode->setAttribute("hiNote", color.hiNote);
        colorNode->setAttribute("color", toDsColorArgb(color.color));
    }

    DsNode* tabNode = rootUi->addChild("tab");
    tabNode->setAttribute("name", "main");

    class UiTranspileVisitor : public IUiVisitor {
        DsNode* tabNode;
        const ProjectManager* pm;
        bool isBundle;

        void buildBindings(DsNode* parentNode, const UiComponent* c) {
            if (!c->bindings.empty()) {
                for (const UiBinding& b : c->bindings) {
                    if (b.parameter.empty()) continue;
                    DsNode* bindingNode = parentNode->addChild("binding");
                    bindingNode->setAttribute("type", b.type.empty() ? "amp" : b.type);
                    bindingNode->setAttribute("level", b.level.empty() ? "instrument" : b.level);
                    if (b.type == "effect") {
                        bindingNode->setAttribute("position", b.position);
                    }
                    if (b.level == "group") {
                        bindingNode->setAttribute("groupIndex", b.groupIndex);
                    }
                    bindingNode->setAttribute("parameter", b.parameter);
                    const std::string tr = b.translation.empty() ? "linear" : b.translation;
                    bindingNode->setAttribute("translation", tr);
                    if (tr == "linear") {
                        bindingNode->setAttribute("translationOutputMin", b.translationOutputMin);
                        bindingNode->setAttribute("translationOutputMax", b.translationOutputMax);
                    } else if (tr == "table" && !b.translationTable.empty()) {
                        bindingNode->setAttribute("translationTable", b.translationTable);
                    } else if (tr == "fixed_value") {
                        bindingNode->setAttribute("translationValue", b.translationValue);
                    }
                    if (!b.modBehavior.empty() && b.modBehavior != "set") {
                        bindingNode->setAttribute("modBehavior", b.modBehavior);
                    }
                }
                return;
            }
            if (c->targetNodeId.isNull() || c->targetProperty.empty()) return;

            if (Node* targetNode = pm->getNode(c->targetNodeId)) {
                std::string bType = "effect";
                if (targetNode->type == "SampleGroup") {
                    bType = ds::startsWithIgnoreCase(c->targetProperty, "ampEnv") ? "amp" : "group";
                }
                DsNode* bindingNode = parentNode->addChild("binding");
                bindingNode->setAttribute("type", bType);

                std::string translatedParam = ds::toUpperAscii(c->targetProperty);
                if (bType == "effect") {
                    const int pos = DsEffectBuilder::getEffectPosition(pm, targetNode);
                    if (pos >= 0) bindingNode->setAttribute("position", pos);

                    if (targetNode->type == "Delay") {
                        if (c->targetProperty == "time") translatedParam = "FX_DELAY_TIME";
                        else if (c->targetProperty == "feedback") translatedParam = "FX_DELAY_FEEDBACK";
                        else if (c->targetProperty == "wetLevel") translatedParam = "FX_WET_LEVEL";
                    } else if (targetNode->type == "Reverb") {
                        if (c->targetProperty == "size") translatedParam = "FX_REVERB_ROOM_SIZE";
                        else if (c->targetProperty == "damp") translatedParam = "FX_REVERB_DAMPING";
                        else if (c->targetProperty == "wetLevel") translatedParam = "FX_REVERB_WET_LEVEL";
                    } else if (targetNode->type == "Filter") {
                        if (c->targetProperty == "cutoff") translatedParam = "FX_FILTER_FREQUENCY";
                        else if (c->targetProperty == "resonance") translatedParam = "FX_FILTER_RESONANCE";
                    }
                } else if (bType == "amp") {
                    if (c->targetProperty == "attack" || c->targetProperty == "ampEnv.attack") translatedParam = "ENV_ATTACK";
                    else if (c->targetProperty == "decay" || c->targetProperty == "ampEnv.decay") translatedParam = "ENV_DECAY";
                    else if (c->targetProperty == "sustain" || c->targetProperty == "ampEnv.sustain") translatedParam = "ENV_SUSTAIN";
                    else if (c->targetProperty == "release" || c->targetProperty == "ampEnv.release") translatedParam = "ENV_RELEASE";
                }

                bindingNode->setAttribute("parameter", translatedParam);
            } else {
                // Macro binding expansion
                for (const auto& macro : pm->getAudioState()->getGlobalMacros()) {
                    if (macro.id != c->targetNodeId) continue;
                    const std::string macroSource = "MACRO_" + macro.id.toString(false);

                    for (const auto& [nid, nptr] : pm->getAllNodes()) {
                        (void)nid;
                        if (nptr->type != "SampleGroup") continue;
                        const auto* sg = static_cast<const SampleGroup*>(nptr.get());
                        for (const auto& r : sg->routings) {
                            if (r.source != macroSource) continue;
                            DsNode* bindingNode = parentNode->addChild("binding");
                            std::string bType = "group";
                            std::string translatedParam = ds::toUpperAscii(r.destination);

                            if (r.destination.starts_with("AmpEnv_")) {
                                bType = "amp";
                                translatedParam = "ENV_" + ds::toUpperAscii(r.destination.substr(7));
                            } else if (r.destination == "Pitch") {
                                translatedParam = "TUNING";
                            } else if (r.destination == "Volume") {
                                translatedParam = "VOLUME";
                            } else if (r.destination == "Pan") {
                                translatedParam = "PAN";
                            }

                            bindingNode->setAttribute("type", bType);
                            bindingNode->setAttribute("level", "group");
                            int gIdx = 0;
                            std::vector<const SampleGroup*> orderedGroups;
                            for (const auto& [gnid, gnptr] : pm->getAllNodes()) {
                                (void)gnid;
                                if (gnptr && gnptr->type == "SampleGroup" && !static_cast<const SampleGroup*>(gnptr.get())->isSynthContainer) {
                                    orderedGroups.push_back(static_cast<const SampleGroup*>(gnptr.get()));
                                }
                            }
                            std::sort(orderedGroups.begin(), orderedGroups.end(), [](const SampleGroup* a, const SampleGroup* b) {
                                if (a->orderIndex != b->orderIndex) return a->orderIndex < b->orderIndex;
                                return a->id.toString() < b->id.toString();
                            });
                            for (size_t gi = 0; gi < orderedGroups.size(); ++gi) {
                                if (orderedGroups[gi]->id == sg->id) { gIdx = static_cast<int>(gi); break; }
                            }
                            bindingNode->setAttribute("groupIndex", gIdx);
                            bindingNode->setAttribute("parameter", translatedParam);
                            bindingNode->setAttribute("translation", "linear");
                            double paramMax = 1.0;
                            if (translatedParam == "TUNING" || translatedParam == "VOLUME") paramMax = 12.0;
                            bindingNode->setAttribute("translationOutputMin", 0.0);
                            bindingNode->setAttribute("translationOutputMax", paramMax * r.amount);
                        }
                    }
                    break;
                }
            }
        }

    public:
        UiTranspileVisitor(DsNode* t, const ProjectManager* p, bool b)
            : tabNode(t), pm(p), isBundle(b) {}

        void visit(const UiKnob* k) override {
            DsNode* kNode = tabNode->addChild(k->filmstripPath.empty() ? "labeled-knob" : "control");
            if (!k->filmstripPath.empty()) {
                kNode->setAttribute("style", k->isVertical ? "custom_skin_vertical_drag" : "custom_skin_rotary");
                kNode->setAttribute("customSkinImage", resolveUiAsset(k->filmstripPath, isBundle));
                kNode->setAttribute("customSkinNumFrames", k->frameCount);
                if (k->filmstripHorizontal) kNode->setAttribute("customSkinImageOrientation", "horizontal");
            } else {
                if (!k->name.empty()) kNode->setAttribute("label", k->name);
            }
            if (k->minValue != 0.0 || k->maxValue != 1.0) {
                kNode->setAttribute("minValue", k->minValue);
                kNode->setAttribute("maxValue", k->maxValue);
            }
            if (!k->tooltip.empty()) kNode->setAttribute("tooltip", k->tooltip);
            kNode->setAttribute("x", k->x);
            kNode->setAttribute("y", k->y);
            kNode->setAttribute("width", k->width);
            kNode->setAttribute("height", k->height);
            kNode->setAttribute("value", k->currentValue);
            buildBindings(kNode, k);
        }

        void visit(const UiSlider* s) override {
            DsNode* sNode = tabNode->addChild(s->filmstripPath.empty() ? "slider" : "control");
            if (!s->filmstripPath.empty()) {
                sNode->setAttribute("style", s->isVertical ? "custom_skin_vertical_drag" : "custom_skin_rotary");
                sNode->setAttribute("customSkinImage", resolveUiAsset(s->filmstripPath, isBundle));
                sNode->setAttribute("customSkinNumFrames", s->frameCount);
                if (s->filmstripHorizontal) sNode->setAttribute("customSkinImageOrientation", "horizontal");
            }
            if (s->minValue != 0.0 || s->maxValue != 1.0) {
                sNode->setAttribute("minValue", s->minValue);
                sNode->setAttribute("maxValue", s->maxValue);
            }
            if (!s->tooltip.empty()) sNode->setAttribute("tooltip", s->tooltip);
            sNode->setAttribute("x", s->x);
            sNode->setAttribute("y", s->y);
            sNode->setAttribute("width", s->width);
            sNode->setAttribute("height", s->height);
            sNode->setAttribute("value", s->currentValue);
            buildBindings(sNode, s);
        }

        void visit(const UiButton* b) override {
            DsNode* bNode = tabNode->addChild("button");
            bNode->setAttribute("x", b->x);
            bNode->setAttribute("y", b->y);
            bNode->setAttribute("width", b->width);
            bNode->setAttribute("height", b->height);
            bNode->setAttribute("value", b->isPressed ? 1 : 0);

            if (!b->imagePathOn.empty() || !b->imagePathOff.empty()) {
                bNode->setAttribute("style", "image");
                DsNode* stateOn = bNode->addChild("state");
                stateOn->setAttribute("name", "On");
                if (!b->imagePathOn.empty()) stateOn->setAttribute("mainImage", resolveUiAsset(b->imagePathOn, isBundle));

                DsNode* stateOff = bNode->addChild("state");
                stateOff->setAttribute("name", "Off");
                if (!b->imagePathOff.empty()) stateOff->setAttribute("mainImage", resolveUiAsset(b->imagePathOff, isBundle));
            }
            buildBindings(bNode, b);
        }

        void visit(const UiLabel* l) override {
            DsNode* lNode = tabNode->addChild("label");
            lNode->setAttribute("x", l->x);
            lNode->setAttribute("y", l->y);
            lNode->setAttribute("width", l->width);
            lNode->setAttribute("height", l->height);
            lNode->setAttribute("text", l->text);
            lNode->setAttribute("textColor", toDsColorArgb(l->colorHex));
            lNode->setAttribute("textSize", l->fontSize);
        }

        void visit(const UiMenu* m) override {
            DsNode* mNode = tabNode->addChild("menu");
            mNode->setAttribute("x", m->x);
            mNode->setAttribute("y", m->y);
            mNode->setAttribute("width", m->width);
            mNode->setAttribute("height", m->height);
            mNode->setAttribute("requireSelection", "true");
            for (size_t i = 0; i < m->options.size(); ++i) {
                DsNode* optNode = mNode->addChild("option");
                optNode->setAttribute("name", m->options[i]);
                optNode->setAttribute("value", static_cast<int>(i));
            }
            buildBindings(mNode, m);
        }

        void visit(const UiXYPad* p) override {
            DsNode* pNode = tabNode->addChild("xy-pad");
            pNode->setAttribute("x", p->x);
            pNode->setAttribute("y", p->y);
            pNode->setAttribute("width", p->width);
            pNode->setAttribute("height", p->height);
            buildBindings(pNode, p);
        }

        void visit(const UiShape* s) override {
            if (s->shapeType == "Rectangle") {
                DsNode* rNode = tabNode->addChild("rectangle");
                rNode->setAttribute("x", s->x);
                rNode->setAttribute("y", s->y);
                rNode->setAttribute("width", s->width);
                rNode->setAttribute("height", s->height);
                rNode->setAttribute("fillColor", toDsColorArgb(s->fillColorHex));
            }
        }

        void visit(const UiImage* i) override {
            DsNode* iNode = tabNode->addChild("image");
            iNode->setAttribute("x", i->x);
            iNode->setAttribute("y", i->y);
            iNode->setAttribute("width", i->width);
            iNode->setAttribute("height", i->height);
            iNode->setAttribute("path", resolveUiAsset(i->imagePath, isBundle));
        }

        void visit(const UiOscilloscope* o) override {
            DsNode* oNode = tabNode->addChild("oscilloscope");
            oNode->setAttribute("x", o->x);
            oNode->setAttribute("y", o->y);
            oNode->setAttribute("width", o->width);
            oNode->setAttribute("height", o->height);
        }

        void visit(const UiLine* l) override {
            DsNode* lNode = tabNode->addChild("line");
            lNode->setAttribute("x1", l->x);
            lNode->setAttribute("y1", l->y);
            lNode->setAttribute("x2", l->x + l->width);
            lNode->setAttribute("y2", l->y + l->height);
            lNode->setAttribute("lineColor", toDsColorArgb(l->color));
            lNode->setAttribute("lineThickness", l->thickness);
        }

        void visit(const UiMultiFrameImage* m) override {
            DsNode* mNode = tabNode->addChild("multiFrameImage");
            mNode->setAttribute("x", m->x);
            mNode->setAttribute("y", m->y);
            mNode->setAttribute("width", m->width);
            mNode->setAttribute("height", m->height);
            mNode->setAttribute("path", resolveUiAsset(m->imagePath, isBundle));
            mNode->setAttribute("orientation", m->orientation);
            mNode->setAttribute("numFrames", m->numFrames);
        }

        void visit(const UiKeyboard*) override {}
        void visit(const UiTab*) override {}
    };

    UiTranspileVisitor visitor(tabNode, pm, isBundle);
    for (const auto& [id, comp] : pm->getAllUiComponents()) {
        (void)id;
        comp->accept(&visitor);
    }
}
