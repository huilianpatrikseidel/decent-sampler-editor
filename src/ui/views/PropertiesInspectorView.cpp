#include "ui/views/PropertiesInspectorView.h"

#include <algorithm>
#include <set>

#include "commands/ConnectionCommands.h"
#include "commands/ModifyPropertyCommand.h"
#include "commands/ModifyZonePropertyCommand.h"
#include "commands/UiCommands.h"
#include "common/I18n.h"
#include "common/Utf8.h"

namespace ds::ui {

// ============================================================================
// PropertiesInspectorView
// ============================================================================
PropertiesInspectorView::PropertiesInspectorView(guik::ApplicationContext& app,
                                                 guik::Widget* parent,
                                                 ApplicationController& ctrl,
                                                 SelectionState& selection,
                                                 guik::Window* ownerWindow,
                                                 std::function<void(const ds::Uuid&)> onOpenEffectEditor,
                                                 std::function<void()> onProjectMetaChanged)
    : m_app(app),
      m_ctrl(ctrl),
      m_selection(selection),
      m_ownerWindow(ownerWindow),
      m_onOpenEffectEditor(std::move(onOpenEffectEditor)),
      m_onProjectMetaChanged(std::move(onProjectMetaChanged)) {
    m_root = parent->emplaceChild<guik::ScrollView>(&m_app);
    m_root->style().flex_grow = 1.0f;

    m_content = m_root->emplaceChild<guik::Widget>(&m_app);
    m_content->style().direction = guik::FlexDirection::Column;
    m_content->setPadding(guik::SpacingToken::Sm);
    m_content->setGap(guik::SpacingToken::Sm);

    m_connections.push_back(ds::connectScoped(m_selection.onSelectionChanged, [this]() { scheduleRefresh(); }));
    auto* pm = m_ctrl.getProjectManager();
    m_connections.push_back(ds::connectScoped(pm->onProjectLoaded, [this]() { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onNodeAdded, [this](const ds::Uuid&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onNodeRemoved, [this](const ds::Uuid&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onNodeModified, [this](const ds::Uuid&, const std::string&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onConnectionModified, [this](const Connection&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onConnectionRemoved, [this](const Connection&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onUiComponentAdded, [this](const ds::Uuid&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onUiComponentRemoved, [this](const ds::Uuid&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onUiComponentModified, [this](const ds::Uuid&, const std::string&) { scheduleRefresh(); }));
    if (auto* us = pm->getUiState()) {
        m_connections.push_back(ds::connectScoped(us->onCanvasSizeChanged, [this](int, int) { scheduleRefresh(); }));
        m_connections.push_back(ds::connectScoped(us->onBgImageChanged, [this](const std::string&) { scheduleRefresh(); }));
        m_connections.push_back(ds::connectScoped(us->onBgModeChanged, [this](BgMode) { scheduleRefresh(); }));
    }

    refresh();
}

PropertiesInspectorView::~PropertiesInspectorView() {
    if (m_alive) m_alive->store(false, std::memory_order_release);
}

void PropertiesInspectorView::scheduleRefresh() {
    if (m_refreshScheduled) return;
    m_refreshScheduled = true;
    auto alive = m_alive;
    m_app.post([this, alive]() {
        if (!alive->load(std::memory_order_acquire)) return;
        m_refreshScheduled = false;
        refresh();
    });
}

void PropertiesInspectorView::refresh() {
    if (!m_content) return;
    auto* pm = m_ctrl.getProjectManager();
    if (!pm) return;

    m_syncing = true;
    m_content->clearChildren();

    if (!m_selection.selectedUiComponentId().isNull()) {
        if (auto* comp = pm->getUiComponent(m_selection.selectedUiComponentId())) {
            buildUiComponentInspector(comp);
            m_syncing = false;
            return;
        }
    }

    if (!m_selection.selectedNodeId().isNull()) {
        if (Node* node = pm->getNode(m_selection.selectedNodeId())) {
            if (node->type == "SampleGroup" && m_selection.selectedZoneIndex() >= 0) {
                auto* sg = static_cast<SampleGroup*>(node);
                if (m_selection.selectedZoneIndex() < static_cast<int>(sg->zones.size())) {
                    buildZoneInspector(sg, m_selection.selectedZoneIndex());
                    m_syncing = false;
                    return;
                }
            }
            buildNodeInspector(node);
            m_syncing = false;
            return;
        }
    }

    if (const auto& selConn = m_selection.selectedConnection()) {
        buildConnectionInspector(*selConn);
        m_syncing = false;
        return;
    }

    buildCanvasInspector();
    m_syncing = false;
}

void PropertiesInspectorView::buildUiComponentInspector(UiComponent* comp) {
    auto* pm = m_ctrl.getProjectManager();
    auto* sec = m_content->emplaceChild<guik::CollapsibleSection>(comp->type, comp->name, true, &m_app);
    auto* host = sec->content();
    host->style().direction = guik::FlexDirection::Column;
    host->setGap(guik::SpacingToken::Xs);
    const ds::Uuid id = comp->id;

    auto addTextField = [&](const std::string& lbl, const std::string& prop, const std::string& val) {
        auto* ff = host->emplaceChild<guik::FormField>(lbl, guik::FormFieldLayout::Column, &m_app);
        auto* tb = ff->setControl<guik::Textbox>("", &m_app);
        tb->setText(val, false);
        tb->onValueCommitted.connect([this, id, prop, val](std::string_view next) {
            if (m_syncing) return;
            auto* pmLocal = m_ctrl.getProjectManager();
            pmLocal->getUndoStack()->push(std::make_unique<ModifyUiPropertyCommand>(
                pmLocal, id, prop, val, std::string(next)));
        });
    };

    auto addNumFieldInto = [&](guik::Widget* rowHost, const std::string& lbl, const std::string& prop,
                               double minV, double maxV, double step, double val, const std::string& tip = {}) {
        auto* st = rowHost->emplaceChild<guik::InputStepper>(&m_app);
        st->setLabel(lbl);
        st->setRange(minV, maxV, step);
        st->setDecimals((std::abs(step - std::round(step)) < 1e-6) ? 0 : 2);
        st->setValue(val, false);
        st->style().flex_grow = 1.0f;
        st->style().min_width = 108.0f;
        if (!tip.empty()) st->setTooltipText(tip);
        st->onValueCommitted.connect([this, id, prop, val](double next) {
            if (m_syncing) return;
            auto* pmLocal = m_ctrl.getProjectManager();
            if (prop == "zIndex" || prop == "fontSize" || prop == "frameCount" ||
                prop == "strokeWidth" || prop == "numFrames" || prop == "loNote" ||
                prop == "hiNote" || prop == "thickness") {
                pmLocal->getUndoStack()->push(std::make_unique<ModifyUiPropertyCommand>(
                    pmLocal, id, prop, static_cast<int>(val), static_cast<int>(next)));
            } else {
                pmLocal->getUndoStack()->push(std::make_unique<ModifyUiPropertyCommand>(
                    pmLocal, id, prop, val, next));
            }
        });
    };
    auto addNumField = [&](const std::string& lbl, const std::string& prop, double minV, double maxV, double step, double val) {
        addNumFieldInto(host, lbl, prop, minV, maxV, step, val);
    };
    auto makePairRow = [&]() -> guik::Widget* {
        auto* row = host->emplaceChild<guik::Widget>(&m_app);
        row->style().direction = guik::FlexDirection::Row;
        row->setGap(guik::SpacingToken::Xs);
        return row;
    };

    auto addToggleField = [&](const std::string& lbl, const std::string& prop, bool val) {
        auto* tg = host->emplaceChild<guik::Toggle>(lbl, &m_app);
        tg->setChecked(val, false);
        tg->onValueChanged.connect([this, id, prop, val](bool next) {
            if (m_syncing) return;
            auto* pmLocal = m_ctrl.getProjectManager();
            pmLocal->getUndoStack()->push(std::make_unique<ModifyUiPropertyCommand>(
                pmLocal, id, prop, val, next));
        });
    };

    addTextField("Name", "name", comp->name);
    {
        auto* r1 = makePairRow();
        addNumFieldInto(r1, "X", "x", 0.0, 4096.0, 1.0, comp->x, "Horizontal position (px)");
        addNumFieldInto(r1, "Y", "y", 0.0, 4096.0, 1.0, comp->y, "Vertical position (px)");
        auto* r2 = makePairRow();
        addNumFieldInto(r2, "W", "width", 8.0, 4096.0, 1.0, comp->width, "Control width (px)");
        addNumFieldInto(r2, "H", "height", 2.0, 4096.0, 1.0, comp->height, "Control height (px)");
    }
    addNumFieldInto(host, "Z-Idx", "zIndex", -100.0, 100.0, 1.0, static_cast<double>(comp->zIndex), "Render layer Z-order");
    addTextField("UI Tab", "tabName", comp->tabName);
    addTextField("Tooltip", "tooltip", comp->tooltip);

    // Target Node selector for data binding
    std::vector<ds::Uuid> targetIds{ds::Uuid{}};
    std::vector<std::string> targetLabels{"(None)"};
    size_t selectedTargetIdx = 0;
    for (const auto& [nid, n] : pm->getAllNodes()) {
        if (!n) continue;
        if (comp->targetNodeId == nid) selectedTargetIdx = targetIds.size();
        targetIds.push_back(nid);
        targetLabels.push_back("[" + n->type + "] " + (n->name.empty() ? n->type : n->name));
    }
    auto* targetField = host->emplaceChild<guik::FormField>(ds::tr("Inspector", "TargetNode"), guik::FormFieldLayout::Column, &m_app);
    auto* targetCombo = targetField->setControl<guik::DropdownList>(&m_app);
    targetCombo->setOptions(targetLabels);
    targetCombo->setSelectedIndex(selectedTargetIdx, false);
    targetCombo->onSelectionChanged.connect([this, id, targetIds, oldTarget = comp->targetNodeId.toString()](size_t idx, std::string_view) {
        if (m_syncing || idx >= targetIds.size()) return;
        auto* pmLocal = m_ctrl.getProjectManager();
        pmLocal->getUndoStack()->push(std::make_unique<ModifyUiPropertyCommand>(
            pmLocal, id, "targetNodeId", oldTarget, targetIds[idx].toString()));
    });

    addTextField(ds::tr("Inspector", "TargetProp"), "targetProperty", comp->targetProperty);

    if (comp->type == "UiLabel") {
        auto* l = static_cast<UiLabel*>(comp);
        addTextField("Text", "text", l->text);
        addNumField("Font Size", "fontSize", 8.0, 96.0, 1.0, static_cast<double>(l->fontSize));
        addTextField("Color Hex", "colorHex", l->colorHex);
    } else if (comp->type == "UiKnob") {
        auto* k = static_cast<UiKnob*>(comp);
        auto* rMinMax = makePairRow();
        addNumFieldInto(rMinMax, "Min", "minValue", -10000.0, 20000.0, 0.1, k->minValue);
        addNumFieldInto(rMinMax, "Max", "maxValue", -10000.0, 20000.0, 0.1, k->maxValue);
        addTextField("Filmstrip Path", "filmstripPath", k->filmstripPath);
        addNumFieldInto(host, "Frames", "frameCount", 1.0, 256.0, 1.0, static_cast<double>(k->frameCount));
        addToggleField("Horizontal Strip", "filmstripHorizontal", k->filmstripHorizontal);
    } else if (comp->type == "UiSlider") {
        auto* s = static_cast<UiSlider*>(comp);
        auto* rMinMax = makePairRow();
        addNumFieldInto(rMinMax, "Min", "minValue", -10000.0, 20000.0, 0.1, s->minValue);
        addNumFieldInto(rMinMax, "Max", "maxValue", -10000.0, 20000.0, 0.1, s->maxValue);
        addTextField("Filmstrip Path", "filmstripPath", s->filmstripPath);
        addNumFieldInto(host, "Frames", "frameCount", 1.0, 256.0, 1.0, static_cast<double>(s->frameCount));
        addToggleField("Vertical", "isVertical", s->isVertical);
        addToggleField("Horizontal Strip", "filmstripHorizontal", s->filmstripHorizontal);
    } else if (comp->type == "UiShape") {
        auto* sh = static_cast<UiShape*>(comp);
        const std::vector<std::string> shapeTypes{"Rectangle", "Ellipse"};
        auto* sf = host->emplaceChild<guik::FormField>("Shape Type", guik::FormFieldLayout::Column, &m_app);
        auto* sc = sf->setControl<guik::DropdownList>(&m_app);
        sc->setOptions(shapeTypes);
        sc->setSelectedIndex(sh->shapeType == "Ellipse" ? 1 : 0, false);
        sc->onSelectionChanged.connect([this, id, shapeTypes, oldType = sh->shapeType](size_t idx, std::string_view) {
            if (m_syncing || idx >= shapeTypes.size()) return;
            auto* pmLocal = m_ctrl.getProjectManager();
            pmLocal->getUndoStack()->push(std::make_unique<ModifyUiPropertyCommand>(
                pmLocal, id, "shapeType", oldType, shapeTypes[idx]));
        });
        addTextField("Fill Color", "fillColorHex", sh->fillColorHex);
        addTextField("Stroke Color", "strokeColorHex", sh->strokeColorHex);
        addNumField("Stroke Width", "strokeWidth", 0.0, 32.0, 1.0, static_cast<double>(sh->strokeWidth));
    } else if (comp->type == "UiImage") {
        auto* img = static_cast<UiImage*>(comp);
        addTextField("Image Path", "imagePath", img->imagePath);
    } else if (comp->type == "UiButton") {
        auto* b = static_cast<UiButton*>(comp);
        addTextField("Image On", "imagePathOn", b->imagePathOn);
        addTextField("Image Off", "imagePathOff", b->imagePathOff);
        addToggleField("Toggle Mode", "isToggle", b->isToggle);
    } else if (comp->type == "UiMultiFrameImage") {
        auto* mi = static_cast<UiMultiFrameImage*>(comp);
        addTextField("Image Path", "imagePath", mi->imagePath);
        addNumField("Frame Count", "numFrames", 1.0, 512.0, 1.0, static_cast<double>(mi->numFrames));
        const std::vector<std::string> dirs{"vertical", "horizontal"};
        auto* of = host->emplaceChild<guik::FormField>("Orientation", guik::FormFieldLayout::Column, &m_app);
        auto* oc = of->setControl<guik::DropdownList>(&m_app);
        oc->setOptions(dirs);
        oc->setSelectedIndex(mi->orientation == "horizontal" ? 1 : 0, false);
        oc->onSelectionChanged.connect([this, id, dirs, oldDir = mi->orientation](size_t idx, std::string_view) {
            if (m_syncing || idx >= dirs.size()) return;
            auto* pmLocal = m_ctrl.getProjectManager();
            pmLocal->getUndoStack()->push(std::make_unique<ModifyUiPropertyCommand>(
                pmLocal, id, "orientation", oldDir, dirs[idx]));
        });
    } else if (comp->type == "UiMenu") {
        auto* m = static_cast<UiMenu*>(comp);
        nlohmann::json oldOpts = m->options;
        auto* ff = host->emplaceChild<guik::FormField>("Options (comma-sep)", guik::FormFieldLayout::Column, &m_app);
        auto* tb = ff->setControl<guik::Textbox>("", &m_app);
        tb->setText(ds::join(m->options, ", "), false);
        tb->onValueCommitted.connect([this, id, oldOpts](std::string_view next) {
            if (m_syncing) return;
            nlohmann::json newOpts = nlohmann::json::array();
            for (const auto& part : ds::split(next, ',', true)) {
                const std::string t = ds::trim(part);
                if (!t.empty()) newOpts.push_back(t);
            }
            auto* pmLocal = m_ctrl.getProjectManager();
            pmLocal->getUndoStack()->push(std::make_unique<ModifyUiPropertyCommand>(
                pmLocal, id, "options", oldOpts, std::move(newOpts)));
        });
        addNumField("Font Size", "fontSize", 8.0, 48.0, 1.0, static_cast<double>(m->fontSize));
        addTextField("Text Color Hex", "textColorHex", m->textColorHex);
        addTextField("Bg Color Hex", "bgColorHex", m->bgColorHex);
    } else if (comp->type == "UiXYPad") {
        auto* xy = static_cast<UiXYPad*>(comp);
        addTextField("Fill Color Hex", "fillColorHex", xy->fillColorHex);
        addTextField("Indicator Color Hex", "indicatorColorHex", xy->indicatorColorHex);
    } else if (comp->type == "UiKeyboard") {
        auto* kb = static_cast<UiKeyboard*>(comp);
        addNumField("Low Note", "loNote", 0.0, 127.0, 1.0, static_cast<double>(kb->loNote));
        addNumField("High Note", "hiNote", 0.0, 127.0, 1.0, static_cast<double>(kb->hiNote));
        addTextField("Color Hex", "colorHex", kb->colorHex);
    } else if (comp->type == "UiLine") {
        auto* ln = static_cast<UiLine*>(comp);
        addTextField("Color Hex", "color", ln->color);
        addNumField("Thickness", "thickness", 1.0, 32.0, 1.0, static_cast<double>(ln->thickness));
    } else if (comp->type == "UiOscilloscope") {
        auto* osc = static_cast<UiOscilloscope*>(comp);
        addTextField("Line Color Hex", "lineColorHex", osc->lineColorHex);
        addTextField("Bg Color Hex", "bgColorHex", osc->bgColorHex);
    } else if (comp->type == "UiTab") {
        auto* tab = static_cast<UiTab*>(comp);
        nlohmann::json oldPages = tab->pages;
        auto* ff = host->emplaceChild<guik::FormField>("Pages (comma-sep)", guik::FormFieldLayout::Column, &m_app);
        auto* tb = ff->setControl<guik::Textbox>("", &m_app);
        tb->setText(ds::join(tab->pages, ", "), false);
        tb->onValueCommitted.connect([this, id, oldPages](std::string_view next) {
            if (m_syncing) return;
            nlohmann::json newPages = nlohmann::json::array();
            for (const auto& part : ds::split(next, ',', true)) {
                const std::string t = ds::trim(part);
                if (!t.empty()) newPages.push_back(t);
            }
            auto* pmLocal = m_ctrl.getProjectManager();
            pmLocal->getUndoStack()->push(std::make_unique<ModifyUiPropertyCommand>(
                pmLocal, id, "pages", oldPages, std::move(newPages)));
        });
    }

    // Decent Sampler Multi-<binding> Editor
    {
        auto serializeBindings = [](const std::vector<UiBinding>& list) {
            nlohmann::json arr = nlohmann::json::array();
            for (const auto& item : list) arr.push_back(item.toJson());
            return arr;
        };

        auto* bindSec = m_content->emplaceChild<guik::CollapsibleSection>(
            "DS Bindings (" + std::to_string(comp->bindings.size()) + ")",
            "Decent Sampler <binding> targets",
            true,
            &m_app);
        auto* bindHost = bindSec->content();
        bindHost->style().direction = guik::FlexDirection::Column;
        bindHost->setGap(guik::SpacingToken::Xs);

        auto* addBindBtn = bindHost->emplaceChild<guik::Button>("Add Binding", guik::ButtonVariant::Secondary, &m_app);
        addBindBtn->setLeadingIcon("plus");
        addBindBtn->onClick.connect([this, id, serializeBindings]() {
            auto* pmLocal = m_ctrl.getProjectManager();
            auto* cur = pmLocal->getUiComponent(id);
            if (!cur) return;
            const nlohmann::json oldArr = serializeBindings(cur->bindings);
            auto next = cur->bindings;
            UiBinding nb;
            nb.type = "amp";
            nb.level = "instrument";
            nb.parameter = cur->targetProperty.empty() ? "ENV_ATTACK" : cur->targetProperty;
            next.push_back(std::move(nb));
            pmLocal->getUndoStack()->push(std::make_unique<ModifyUiPropertyCommand>(
                pmLocal, id, "bindings", oldArr, serializeBindings(next)));
        });

        static const std::vector<std::string> kBindTypes = {"amp", "effect", "control", "mod", "general"};
        static const std::vector<std::string> kBindLevels = {"instrument", "group", "tag", "ui"};

        for (size_t bi = 0; bi < comp->bindings.size(); ++bi) {
            const UiBinding& b = comp->bindings[bi];
            auto* card = bindHost->emplaceChild<guik::Card>("", &m_app);
            card->style().direction = guik::FlexDirection::Column;
            card->setPadding(guik::SpacingToken::Xs);
            card->setGap(guik::SpacingToken::Xs);

            auto* rowHdr = card->emplaceChild<guik::Container>(&m_app);
            rowHdr->style().direction = guik::FlexDirection::Row;
            rowHdr->style().align_items = guik::AlignItems::Center;
            rowHdr->setGap(guik::SpacingToken::Xs);

            rowHdr->emplaceChild<guik::Badge>("#" + std::to_string(bi + 1), guik::BadgeVariant::Info, &m_app);
            auto* pLabel = rowHdr->emplaceChild<guik::Label>(
                b.parameter.empty() ? "(unset parameter)" : b.parameter, &m_app);
            pLabel->style().flex_grow = 1.0f;
            pLabel->setRole(guik::TextRole::Caption);

            auto* remBtn = rowHdr->emplaceChild<guik::Button>("", guik::ButtonVariant::Ghost, &m_app);
            remBtn->setIconOnly("trash", "Remove Binding");
            remBtn->onClick.connect([this, id, bi, serializeBindings]() {
                auto* pmLocal = m_ctrl.getProjectManager();
                auto* cur = pmLocal->getUiComponent(id);
                if (!cur || bi >= cur->bindings.size()) return;
                const nlohmann::json oldArr = serializeBindings(cur->bindings);
                auto next = cur->bindings;
                next.erase(next.begin() + static_cast<ptrdiff_t>(bi));
                pmLocal->getUndoStack()->push(std::make_unique<ModifyUiPropertyCommand>(
                    pmLocal, id, "bindings", oldArr, serializeBindings(next)));
            });

            auto* paramTb = card->emplaceChild<guik::Textbox>("Parameter (e.g. FX_FILTER_FREQUENCY)", &m_app);
            paramTb->setText(b.parameter, false);
            paramTb->onValueCommitted.connect([this, id, bi, serializeBindings](std::string_view nextVal) {
                if (m_syncing) return;
                auto* pmLocal = m_ctrl.getProjectManager();
                auto* cur = pmLocal->getUiComponent(id);
                if (!cur || bi >= cur->bindings.size()) return;
                const nlohmann::json oldArr = serializeBindings(cur->bindings);
                auto next = cur->bindings;
                next[bi].parameter = std::string(nextVal);
                pmLocal->getUndoStack()->push(std::make_unique<ModifyUiPropertyCommand>(
                    pmLocal, id, "bindings", oldArr, serializeBindings(next)));
            });

            auto* tlRow = card->emplaceChild<guik::Container>(&m_app);
            tlRow->style().direction = guik::FlexDirection::Row;
            tlRow->setGap(guik::SpacingToken::Xs);

            auto* typeCb = tlRow->emplaceChild<guik::DropdownList>(&m_app);
            typeCb->style().flex_grow = 1.0f;
            typeCb->setOptions(kBindTypes);
            const auto tIt = std::find(kBindTypes.begin(), kBindTypes.end(), b.type);
            typeCb->setSelectedIndex(tIt != kBindTypes.end() ? static_cast<size_t>(std::distance(kBindTypes.begin(), tIt)) : 0, false);
            typeCb->onSelectionChanged.connect([this, id, bi, serializeBindings](size_t sel, std::string_view) {
                if (m_syncing || sel >= kBindTypes.size()) return;
                auto* pmLocal = m_ctrl.getProjectManager();
                auto* cur = pmLocal->getUiComponent(id);
                if (!cur || bi >= cur->bindings.size()) return;
                const nlohmann::json oldArr = serializeBindings(cur->bindings);
                auto next = cur->bindings;
                next[bi].type = kBindTypes[sel];
                pmLocal->getUndoStack()->push(std::make_unique<ModifyUiPropertyCommand>(
                    pmLocal, id, "bindings", oldArr, serializeBindings(next)));
            });

            auto* lvlCb = tlRow->emplaceChild<guik::DropdownList>(&m_app);
            lvlCb->style().flex_grow = 1.0f;
            lvlCb->setOptions(kBindLevels);
            const auto lIt = std::find(kBindLevels.begin(), kBindLevels.end(), b.level);
            lvlCb->setSelectedIndex(lIt != kBindLevels.end() ? static_cast<size_t>(std::distance(kBindLevels.begin(), lIt)) : 0, false);
            lvlCb->onSelectionChanged.connect([this, id, bi, serializeBindings](size_t sel, std::string_view) {
                if (m_syncing || sel >= kBindLevels.size()) return;
                auto* pmLocal = m_ctrl.getProjectManager();
                auto* cur = pmLocal->getUiComponent(id);
                if (!cur || bi >= cur->bindings.size()) return;
                const nlohmann::json oldArr = serializeBindings(cur->bindings);
                auto next = cur->bindings;
                next[bi].level = kBindLevels[sel];
                pmLocal->getUndoStack()->push(std::make_unique<ModifyUiPropertyCommand>(
                    pmLocal, id, "bindings", oldArr, serializeBindings(next)));
            });

            auto* posRow = card->emplaceChild<guik::Container>(&m_app);
            posRow->style().direction = guik::FlexDirection::Row;
            posRow->setGap(guik::SpacingToken::Xs);

            auto* posNum = posRow->emplaceChild<guik::InputStepper>(&m_app);
            posNum->setLabel("Pos");
            posNum->style().flex_grow = 1.0f;
            posNum->setRange(0.0, 64.0, 1.0);
            posNum->setValue(static_cast<double>(b.position), false);
            posNum->onValueCommitted.connect([this, id, bi, serializeBindings](double v) {
                if (m_syncing) return;
                auto* pmLocal = m_ctrl.getProjectManager();
                auto* cur = pmLocal->getUiComponent(id);
                if (!cur || bi >= cur->bindings.size()) return;
                const nlohmann::json oldArr = serializeBindings(cur->bindings);
                auto next = cur->bindings;
                next[bi].position = static_cast<int>(std::round(v));
                pmLocal->getUndoStack()->push(std::make_unique<ModifyUiPropertyCommand>(
                    pmLocal, id, "bindings", oldArr, serializeBindings(next)));
            });

            auto* grpNum = posRow->emplaceChild<guik::InputStepper>(&m_app);
            grpNum->setLabel("Grp");
            grpNum->style().flex_grow = 1.0f;
            grpNum->setRange(-1.0, 127.0, 1.0);
            grpNum->setValue(static_cast<double>(b.groupIndex), false);
            grpNum->onValueCommitted.connect([this, id, bi, serializeBindings](double v) {
                if (m_syncing) return;
                auto* pmLocal = m_ctrl.getProjectManager();
                auto* cur = pmLocal->getUiComponent(id);
                if (!cur || bi >= cur->bindings.size()) return;
                const nlohmann::json oldArr = serializeBindings(cur->bindings);
                auto next = cur->bindings;
                next[bi].groupIndex = static_cast<int>(std::round(v));
                pmLocal->getUndoStack()->push(std::make_unique<ModifyUiPropertyCommand>(
                    pmLocal, id, "bindings", oldArr, serializeBindings(next)));
            });

            auto* rangeRow = card->emplaceChild<guik::Container>(&m_app);
            rangeRow->style().direction = guik::FlexDirection::Row;
            rangeRow->setGap(guik::SpacingToken::Xs);

            auto* minNum = rangeRow->emplaceChild<guik::InputStepper>(&m_app);
            minNum->setLabel("Min");
            minNum->setDecimals(2);
            minNum->style().flex_grow = 1.0f;
            minNum->setRange(-24000.0, 24000.0, 0.1);
            minNum->setValue(b.translationOutputMin, false);
            minNum->onValueCommitted.connect([this, id, bi, serializeBindings](double v) {
                if (m_syncing) return;
                auto* pmLocal = m_ctrl.getProjectManager();
                auto* cur = pmLocal->getUiComponent(id);
                if (!cur || bi >= cur->bindings.size()) return;
                const nlohmann::json oldArr = serializeBindings(cur->bindings);
                auto next = cur->bindings;
                next[bi].translationOutputMin = v;
                pmLocal->getUndoStack()->push(std::make_unique<ModifyUiPropertyCommand>(
                    pmLocal, id, "bindings", oldArr, serializeBindings(next)));
            });

            auto* maxNum = rangeRow->emplaceChild<guik::InputStepper>(&m_app);
            maxNum->setLabel("Max");
            maxNum->setDecimals(2);
            maxNum->style().flex_grow = 1.0f;
            maxNum->setRange(-24000.0, 24000.0, 0.1);
            maxNum->setValue(b.translationOutputMax, false);
            maxNum->onValueCommitted.connect([this, id, bi, serializeBindings](double v) {
                if (m_syncing) return;
                auto* pmLocal = m_ctrl.getProjectManager();
                auto* cur = pmLocal->getUiComponent(id);
                if (!cur || bi >= cur->bindings.size()) return;
                const nlohmann::json oldArr = serializeBindings(cur->bindings);
                auto next = cur->bindings;
                next[bi].translationOutputMax = v;
                pmLocal->getUndoStack()->push(std::make_unique<ModifyUiPropertyCommand>(
                    pmLocal, id, "bindings", oldArr, serializeBindings(next)));
            });
        }
    }
}

void PropertiesInspectorView::buildZoneInspector(SampleGroup* sg, int zoneIdx) {
    const Zone& z = sg->zones[static_cast<size_t>(zoneIdx)];
    auto* sec = m_content->emplaceChild<guik::CollapsibleSection>("Sample Zone #" + std::to_string(zoneIdx + 1),
                                                                  sg->name, true, &m_app);
    auto* host = sec->content();
    host->style().direction = guik::FlexDirection::Column;
    host->setGap(guik::SpacingToken::Xs);
    const ds::Uuid sgId = sg->id;

    auto* pathField = host->emplaceChild<guik::FormField>("Sample File", guik::FormFieldLayout::Column, &m_app);
    auto* picker = pathField->setControl<guik::PathPicker>(z.samplePath, &m_app);
    picker->setButtonLabel(ds::tr("Inspector", "Browse"));
    picker->onBrowseRequested.connect([this, sgId, zoneIdx, oldPath = z.samplePath]() {
        guik::FileDialogs::openFiles(
            m_app, m_ownerWindow,
            {{"Audio Files", "wav;flac;aif;aiff"}, {"All Files", "*"}},
            false, {},
            [this, sgId, zoneIdx, oldPath](std::vector<std::string> files) {
                if (files.empty()) return;
                auto* pmLocal = m_ctrl.getProjectManager();
                pmLocal->getUndoStack()->push(std::make_unique<ModifyZonePropertyCommand>(
                    pmLocal, sgId, zoneIdx, "samplePath", oldPath, files.front()));
            });
    });

    auto addIntInto = [&](guik::Widget* rowHost, const std::string& lbl, const std::string& prop, int lo, int hi, int val) {
        auto* st = rowHost->emplaceChild<guik::InputStepper>(&m_app);
        st->setLabel(lbl);
        st->setRange(static_cast<double>(lo), static_cast<double>(hi), 1.0);
        st->setValue(static_cast<double>(val), false);
        st->style().flex_grow = 1.0f;
        st->style().min_width = 108.0f;
        st->onValueCommitted.connect([this, sgId, zoneIdx, prop, val](double next) {
            if (m_syncing) return;
            auto* pmLocal = m_ctrl.getProjectManager();
            pmLocal->getUndoStack()->push(std::make_unique<ModifyZonePropertyCommand>(
                pmLocal, sgId, zoneIdx, prop, val, static_cast<int>(next)));
        });
    };
    auto makeZoneRow = [&]() -> guik::Widget* {
        auto* row = host->emplaceChild<guik::Widget>(&m_app);
        row->style().direction = guik::FlexDirection::Row;
        row->setGap(guik::SpacingToken::Xs);
        return row;
    };

    addIntInto(host, "Root", "rootNote", 0, 127, z.rootNote);
    {
        auto* r1 = makeZoneRow();
        addIntInto(r1, "Lo", "loNote", 0, 127, z.loNote);
        addIntInto(r1, "Hi", "hiNote", 0, 127, z.hiNote);
        auto* r2 = makeZoneRow();
        addIntInto(r2, "LoVel", "loVel", 1, 127, z.loVel);
        addIntInto(r2, "HiVel", "hiVel", 1, 127, z.hiVel);
        auto* r3 = makeZoneRow();
        addIntInto(r3, "RR", "seqPosition", 1, 32, z.seqPosition);
        addIntInto(r3, "KeySw", "keySwitchNote", -1, 127, z.keySwitchNote);
    }
}

void PropertiesInspectorView::buildNodeInspector(Node* node) {
    auto* pm = m_ctrl.getProjectManager();
    auto* sec = m_content->emplaceChild<guik::CollapsibleSection>(node->type, node->name, true, &m_app);
    auto* host = sec->content();
    host->style().direction = guik::FlexDirection::Column;
    host->setGap(guik::SpacingToken::Xs);
    const ds::Uuid id = node->id;

    auto* nameField = host->emplaceChild<guik::FormField>("Name", guik::FormFieldLayout::Column, &m_app);
    auto* nameBox = nameField->setControl<guik::Textbox>("", &m_app);
    nameBox->setText(node->name, false);
    nameBox->onValueCommitted.connect([this, id, oldName = node->name](std::string_view next) {
        if (m_syncing) return;
        auto* pmLocal = m_ctrl.getProjectManager();
        pmLocal->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
            pmLocal, id, "name", oldName, std::string(next)));
    });

    auto* bypassToggle = host->emplaceChild<guik::Toggle>("Bypassed", &m_app);
    bypassToggle->setChecked(node->bypassed, false);
    bypassToggle->onValueChanged.connect([this, id, oldB = node->bypassed](bool next) {
        if (m_syncing) return;
        auto* pmLocal = m_ctrl.getProjectManager();
        pmLocal->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
            pmLocal, id, "bypassed", oldB, next));
    });

    if (node->type == "SampleGroup" || node->type == "Bus") {
        const ds::Uuid curBus = pm->getOutputBus(id);
        std::vector<ds::Uuid> busIds{ds::Uuid{}};
        std::vector<std::string> busNames{"Master Output"};
        size_t selIdx = 0;
        for (const auto& [bid, bnode] : pm->getAllNodes()) {
            if (!bnode || bnode->type != "Bus" || !pm->canRouteToBus(id, bid)) continue;
            if (curBus == bid) selIdx = busIds.size();
            busIds.push_back(bid);
            busNames.push_back(bnode->name.empty() ? "Bus" : bnode->name);
        }
        auto* busField = host->emplaceChild<guik::FormField>(ds::tr("Inspector", "OutputBus"), guik::FormFieldLayout::Column, &m_app);
        auto* busCombo = busField->setControl<guik::DropdownList>(&m_app);
        busCombo->setOptions(busNames);
        busCombo->setSelectedIndex(selIdx, false);
        busCombo->onSelectionChanged.connect([this, id, busIds, oldBus = curBus.toString(false)](size_t idx, std::string_view) {
            if (m_syncing || idx >= busIds.size()) return;
            auto* pmLocal = m_ctrl.getProjectManager();
            pmLocal->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                pmLocal, id, "outputBusId", oldBus, busIds[idx].toString(false)));
        });
    }

    if (node->type == "Bus") {
        auto* bus = static_cast<BusNode*>(node);
        auto* vol = host->emplaceChild<guik::Slider>(&m_app);
        vol->setLabel("Bus Volume");
        vol->setRange(-48.0, 12.0);
        vol->setValueSuffix(" dB");
        vol->setShowValue(true);
        vol->setValue(bus->volume, false);
        vol->onValueCommitted.connect([this, id, oldV = bus->volume](double v) {
            if (m_syncing) return;
            auto* pmLocal = m_ctrl.getProjectManager();
            pmLocal->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(pmLocal, id, "volume", oldV, v));
        });
    } else if (node->type == "MasterOutput") {
        auto* mo = static_cast<MasterOutputNode*>(node);
        auto* vol = host->emplaceChild<guik::Slider>(&m_app);
        vol->setLabel("Master Volume");
        vol->setRange(-60.0, 12.0);
        vol->setValueSuffix(" dB");
        vol->setShowValue(true);
        vol->setValue(mo->masterVolume, false);
        vol->onValueCommitted.connect([this, id, oldV = mo->masterVolume](double v) {
            if (m_syncing) return;
            auto* pmLocal = m_ctrl.getProjectManager();
            pmLocal->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(pmLocal, id, "masterVolume", oldV, v));
        });
        auto* pan = host->emplaceChild<guik::Slider>(&m_app);
        pan->setLabel("Master Pan");
        pan->setRange(-100.0, 100.0);
        pan->setValueSuffix(" %");
        pan->setShowValue(true);
        pan->setValue(mo->masterPan, false);
        pan->onValueCommitted.connect([this, id, oldV = mo->masterPan](double v) {
            if (m_syncing) return;
            auto* pmLocal = m_ctrl.getProjectManager();
            pmLocal->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(pmLocal, id, "masterPan", oldV, v));
        });
    } else if (node->type == "AuxOutput") {
        auto* ao = static_cast<AuxOutputNode*>(node);
        auto* idxStep = host->emplaceChild<guik::InputStepper>(&m_app);
        idxStep->setLabel("Aux Output Index");
        idxStep->setRange(1.0, 8.0, 1.0);
        idxStep->setValue(static_cast<double>(ao->outputIndex), false);
        idxStep->onValueCommitted.connect([this, id, oldIdx = ao->outputIndex](double v) {
            if (m_syncing) return;
            auto* pmLocal = m_ctrl.getProjectManager();
            pmLocal->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                pmLocal, id, "outputIndex", oldIdx, static_cast<int>(v)));
        });
        auto* vol = host->emplaceChild<guik::Slider>(&m_app);
        vol->setLabel("Aux Volume");
        vol->setRange(-48.0, 12.0);
        vol->setValueSuffix(" dB");
        vol->setValue(ao->volume, false);
        vol->onValueCommitted.connect([this, id, oldV = ao->volume](double v) {
            if (m_syncing) return;
            auto* pmLocal = m_ctrl.getProjectManager();
            pmLocal->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(pmLocal, id, "volume", oldV, v));
        });
    } else if (node->type == "Subgraph") {
        auto* sub = static_cast<SubgraphNode*>(node);
        const std::vector<std::string> kinds{"Generic", "SynthRack", "MultiBandEq", "FxRack"};
        const std::string curKind = subgraphKindToString(sub->kind);
        size_t kIdx = 0;
        for (size_t i = 0; i < kinds.size(); ++i) {
            if (kinds[i] == curKind) { kIdx = i; break; }
        }
        auto* kf = host->emplaceChild<guik::FormField>("Subgraph Kind", guik::FormFieldLayout::Column, &m_app);
        auto* kc = kf->setControl<guik::DropdownList>(&m_app);
        kc->setOptions(kinds);
        kc->setSelectedIndex(kIdx, false);
        kc->onSelectionChanged.connect([this, id, kinds, curKind](size_t idx, std::string_view) {
            if (m_syncing || idx >= kinds.size()) return;
            auto* pmLocal = m_ctrl.getProjectManager();
            pmLocal->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                pmLocal, id, "kind", curKind, kinds[idx]));
        });
    } else if (node->type == "Lfo") {
        auto* lfo = static_cast<LfoNode*>(node);
        const std::vector<std::string> shapes{"sine", "square", "saw", "triangle", "random"};
        size_t sIdx = 0;
        for (size_t i = 0; i < shapes.size(); ++i) {
            if (shapes[i] == lfo->shape) { sIdx = i; break; }
        }
        auto* sf = host->emplaceChild<guik::FormField>("Shape", guik::FormFieldLayout::Column, &m_app);
        auto* sc = sf->setControl<guik::DropdownList>(&m_app);
        sc->setOptions(shapes);
        sc->setSelectedIndex(sIdx, false);
        sc->onSelectionChanged.connect([this, id, shapes, oldS = lfo->shape](size_t idx, std::string_view) {
            if (m_syncing || idx >= shapes.size()) return;
            auto* pmLocal = m_ctrl.getProjectManager();
            pmLocal->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(pmLocal, id, "shape", oldS, shapes[idx]));
        });
        auto* freq = host->emplaceChild<guik::Slider>(&m_app);
        freq->setLabel("Frequency");
        freq->setRange(0.05, 20.0);
        freq->setValueSuffix(" Hz");
        freq->setValue(lfo->frequency, false);
        freq->onValueCommitted.connect([this, id, oldF = lfo->frequency](double v) {
            if (m_syncing) return;
            auto* pmLocal = m_ctrl.getProjectManager();
            pmLocal->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(pmLocal, id, "frequency", oldF, v));
        });
        auto* amt = host->emplaceChild<guik::Slider>(&m_app);
        amt->setLabel("Mod Amount");
        amt->setRange(0.0, 1.0);
        amt->setValue(lfo->modAmount, false);
        amt->onValueCommitted.connect([this, id, oldA = lfo->modAmount](double v) {
            if (m_syncing) return;
            auto* pmLocal = m_ctrl.getProjectManager();
            pmLocal->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(pmLocal, id, "modAmount", oldA, v));
        });
    } else if (node->type == "EnvelopeMod") {
        auto* env = static_cast<EnvelopeModNode*>(node);
        auto addEnvSlider = [&](const std::string& lbl, const std::string& prop, double lo, double hi, double val) {
            auto* s = host->emplaceChild<guik::Slider>(&m_app);
            s->setLabel(lbl);
            s->setRange(lo, hi);
            s->setValue(val, false);
            s->onValueCommitted.connect([this, id, prop, val](double next) {
                if (m_syncing) return;
                auto* pmLocal = m_ctrl.getProjectManager();
                pmLocal->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(pmLocal, id, prop, val, next));
            });
        };
        addEnvSlider("Attack (s)", "attack", 0.0, 5.0, env->attack);
        addEnvSlider("Decay (s)", "decay", 0.0, 5.0, env->decay);
        addEnvSlider("Sustain", "sustain", 0.0, 1.0, env->sustain);
        addEnvSlider("Release (s)", "release", 0.0, 10.0, env->release);
    } else if (node->type == "MidiMod") {
        auto* mm = static_cast<MidiModNode*>(node);
        auto* ccStep = host->emplaceChild<guik::InputStepper>(&m_app);
        ccStep->setLabel("CC Number");
        ccStep->setRange(0.0, 127.0, 1.0);
        ccStep->setValue(static_cast<double>(mm->ccNumber), false);
        ccStep->onValueCommitted.connect([this, id, oldCc = mm->ccNumber](double v) {
            if (m_syncing) return;
            auto* pmLocal = m_ctrl.getProjectManager();
            pmLocal->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                pmLocal, id, "ccNumber", oldCc, static_cast<int>(v)));
        });
    } else if (node->type == "Macro") {
        auto* mc = static_cast<MacroNode*>(node);
        auto* def = host->emplaceChild<guik::Slider>(&m_app);
        def->setLabel("Macro Value");
        def->setRange(mc->minValue, mc->maxValue);
        def->setValue(mc->defaultValue, false);
        def->onValueCommitted.connect([this, id, oldV = mc->defaultValue](double v) {
            if (m_syncing) return;
            auto* pmLocal = m_ctrl.getProjectManager();
            pmLocal->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(pmLocal, id, "defaultValue", oldV, v));
        });
    } else if (node->type == "TagRule") {
        auto* tr = static_cast<TagRuleNode*>(node);
        auto* tf = host->emplaceChild<guik::FormField>("Tag Name", guik::FormFieldLayout::Column, &m_app);
        auto* tb = tf->setControl<guik::Textbox>("", &m_app);
        tb->setText(tr->tagName, false);
        tb->onValueCommitted.connect([this, id, oldT = tr->tagName](std::string_view next) {
            if (m_syncing) return;
            auto* pmLocal = m_ctrl.getProjectManager();
            pmLocal->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(pmLocal, id, "tagName", oldT, std::string(next)));
        });
        auto* polyStep = host->emplaceChild<guik::InputStepper>(&m_app);
        polyStep->setLabel("Polyphony (0=unlim)");
        polyStep->setRange(0.0, 64.0, 1.0);
        polyStep->setValue(static_cast<double>(tr->polyphony), false);
        polyStep->onValueCommitted.connect([this, id, oldP = tr->polyphony](double v) {
            if (m_syncing) return;
            auto* pmLocal = m_ctrl.getProjectManager();
            pmLocal->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                pmLocal, id, "polyphony", oldP, static_cast<int>(v)));
        });
    } else if (node->type == "NoteSequence") {
        auto* seq = static_cast<NoteSequenceNode*>(node);
        auto* stepCnt = host->emplaceChild<guik::InputStepper>(&m_app);
        stepCnt->setLabel("Steps");
        stepCnt->setRange(1.0, 32.0, 1.0);
        stepCnt->setValue(static_cast<double>(seq->numSteps), false);
        stepCnt->onValueCommitted.connect([this, id, oldN = seq->numSteps](double v) {
            if (m_syncing) return;
            auto* pmLocal = m_ctrl.getProjectManager();
            pmLocal->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                pmLocal, id, "numSteps", oldN, static_cast<int>(v)));
        });
    } else if (node->type != "SampleGroup") {
        if (m_onOpenEffectEditor) {
            auto* editBtn = host->emplaceChild<guik::Button>(
                ds::tr("Inspector", "EditFxParams"), guik::ButtonVariant::Primary, &m_app);
            editBtn->onClick.connect([this, id]() {
                if (m_onOpenEffectEditor) m_onOpenEffectEditor(id);
            });
        }
        if (node->type == "Compressor") {
            auto* comp = static_cast<CompressorNode*>(node);
            auto addCompSlider = [&](const std::string& lbl, const std::string& prop, double lo, double hi, double val, const std::string& sfx) {
                auto* s = host->emplaceChild<guik::Slider>(&m_app);
                s->setLabel(lbl);
                s->setRange(lo, hi);
                if (!sfx.empty()) s->setValueSuffix(sfx);
                s->setValue(val, false);
                s->onValueCommitted.connect([this, id, prop, val](double next) {
                    if (m_syncing) return;
                    auto* pmLocal = m_ctrl.getProjectManager();
                    pmLocal->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(pmLocal, id, prop, val, next));
                });
            };
            addCompSlider("Threshold", "threshold", -60.0, 0.0, comp->threshold, " dB");
            addCompSlider("Ratio", "ratio", 1.0, 20.0, comp->ratio, ":1");
            addCompSlider("Attack", "attack", 0.1, 200.0, comp->attack, " ms");
            addCompSlider("Release", "release", 5.0, 1000.0, comp->release, " ms");
            addCompSlider("Input Gain", "inputGain", -24.0, 24.0, comp->inputGain, " dB");
            addCompSlider("Output Gain", "outputGain", -24.0, 24.0, comp->outputGain, " dB");
            auto* ab = host->emplaceChild<guik::Toggle>("Auto Bypass", &m_app);
            ab->setChecked(comp->autoBypass, false);
            ab->onValueChanged.connect([this, id, oldAb = comp->autoBypass](bool next) {
                if (m_syncing) return;
                auto* pmLocal = m_ctrl.getProjectManager();
                pmLocal->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(pmLocal, id, "autoBypass", oldAb, next));
            });
        } else if (node->type == "Reverb") {
            auto* rev = static_cast<ReverbNode*>(node);
            auto* irField = host->emplaceChild<guik::FormField>("Convolution IR (.wav)", guik::FormFieldLayout::Column, &m_app);
            auto* picker = irField->setControl<guik::PathPicker>(rev->irPath, &m_app);
            picker->setButtonLabel(ds::tr("Inspector", "Browse"));
            picker->onBrowseRequested.connect([this, id, oldIr = rev->irPath]() {
                guik::FileDialogs::openFiles(
                    m_app, m_ownerWindow,
                    {{"IR Audio Files", "wav;flac;aif;aiff"}, {"All Files", "*"}},
                    false, {},
                    [this, id, oldIr](std::vector<std::string> files) {
                        if (files.empty()) return;
                        auto* pmLocal = m_ctrl.getProjectManager();
                        pmLocal->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                            pmLocal, id, "irPath", oldIr, files.front()));
                    });
            });
        }
    }
}

void PropertiesInspectorView::buildConnectionInspector(const Connection& conn) {
    auto* pm = m_ctrl.getProjectManager();
    const Node* src = pm->getNode(conn.sourceId);
    const Node* tgt = pm->getNode(conn.targetId);
    const std::string title = (src ? src->name : "?") + ":" + conn.sourcePort + " -> " +
                              (tgt ? tgt->name : "?") + ":" + conn.targetPort;

    auto* sec = m_content->emplaceChild<guik::CollapsibleSection>("Connection", title, true, &m_app);
    auto* host = sec->content();
    host->style().direction = guik::FlexDirection::Column;
    host->setGap(guik::SpacingToken::Xs);

    PortDefinition::Type portType = PortDefinition::Audio;
    if (src) {
        for (const auto& p : src->getPorts()) {
            if (p.name == conn.sourcePort) {
                portType = p.type;
                break;
            }
        }
    }

    auto commitParams = [pm, conn](const ModConnectionParams& next) {
        pm->getUndoStack()->push(std::make_unique<ModifyConnectionParamsCommand>(pm, conn, conn.params, next));
    };

    if (portType == PortDefinition::Audio) {
        auto* sendGain = host->emplaceChild<guik::Slider>(&m_app);
        sendGain->setLabel("Send Gain (linear)");
        sendGain->setRange(0.0, 2.0);
        sendGain->setValue(conn.params.sendGain, false);
        sendGain->onValueCommitted.connect([this, conn, commitParams](double v) {
            if (m_syncing) return;
            ModConnectionParams next = conn.params;
            next.sendGain = v;
            commitParams(next);
        });
    } else if (portType == PortDefinition::Control) {
        const std::vector<std::string> targets{"cutoff", "resonance", "volume", "pan", "pitch",
                                               "threshold", "ratio", "wetLevel", "feedback"};
        size_t tIdx = 0;
        for (size_t i = 0; i < targets.size(); ++i) {
            if (targets[i] == conn.params.targetParam) { tIdx = i; break; }
        }
        auto* tf = host->emplaceChild<guik::FormField>("Target Parameter", guik::FormFieldLayout::Column, &m_app);
        auto* tc = tf->setControl<guik::DropdownList>(&m_app);
        tc->setOptions(targets);
        tc->setSelectedIndex(tIdx, false);
        tc->onSelectionChanged.connect([this, conn, targets, commitParams](size_t idx, std::string_view) {
            if (m_syncing || idx >= targets.size()) return;
            ModConnectionParams next = conn.params;
            next.targetParam = targets[idx];
            commitParams(next);
        });

        auto* amt = host->emplaceChild<guik::Slider>(&m_app);
        amt->setLabel("Modulation Amount");
        amt->setRange(-1.0, 1.0);
        amt->setValue(conn.params.modAmount, false);
        amt->onValueCommitted.connect([this, conn, commitParams](double v) {
            if (m_syncing) return;
            ModConnectionParams next = conn.params;
            next.modAmount = v;
            commitParams(next);
        });

        auto* bip = host->emplaceChild<guik::Toggle>("Bipolar", &m_app);
        bip->setChecked(conn.params.bipolar, false);
        bip->onValueChanged.connect([this, conn, commitParams](bool v) {
            if (m_syncing) return;
            ModConnectionParams next = conn.params;
            next.bipolar = v;
            commitParams(next);
        });

        const std::vector<std::string> behaviors{"add", "multiply", "set"};
        size_t bIdx = 0;
        for (size_t i = 0; i < behaviors.size(); ++i) {
            if (behaviors[i] == conn.params.modBehavior) { bIdx = i; break; }
        }
        auto* bf = host->emplaceChild<guik::FormField>("Mod Behavior", guik::FormFieldLayout::Column, &m_app);
        auto* bc = bf->setControl<guik::DropdownList>(&m_app);
        bc->setOptions(behaviors);
        bc->setSelectedIndex(bIdx, false);
        bc->onSelectionChanged.connect([this, conn, behaviors, commitParams](size_t idx, std::string_view) {
            if (m_syncing || idx >= behaviors.size()) return;
            ModConnectionParams next = conn.params;
            next.modBehavior = behaviors[idx];
            commitParams(next);
        });
    } else {
        auto* info = host->emplaceChild<guik::Label>("MIDI Event Route", &m_app);
        (void)info;
    }

    auto* rmBtn = host->emplaceChild<guik::Button>("Disconnect", guik::ButtonVariant::Ghost, &m_app);
    rmBtn->onClick.connect([this, pm, conn]() {
        pm->getUndoStack()->push(std::make_unique<RemoveConnectionCommand>(pm, conn));
        m_selection.clearAll();
    });
}

void PropertiesInspectorView::buildCanvasInspector() {
    auto* pm = m_ctrl.getProjectManager();
    auto* uiState = pm->getUiState();
    auto* sec = m_content->emplaceChild<guik::CollapsibleSection>(
        ds::tr("Inspector", "CanvasTitle"), pm->getCurrentProjectName(), true, &m_app);
    auto* host = sec->content();
    host->style().direction = guik::FlexDirection::Column;
    host->setGap(guik::SpacingToken::Xs);

    auto* projField = host->emplaceChild<guik::FormField>(ds::tr("Inspector", "ProjectName"), guik::FormFieldLayout::Column, &m_app);
    auto* projBox = projField->setControl<guik::Textbox>("", &m_app);
    projBox->setText(pm->getCurrentProjectName(), false);
    projBox->onValueCommitted.connect([this](std::string_view next) {
        if (m_syncing) return;
        const std::string trimmed = ds::trim(next);
        if (trimmed.empty()) return;
        auto* pmLocal = m_ctrl.getProjectManager();
        if (pmLocal->getCurrentProjectName() != trimmed) {
            pmLocal->setCurrentProjectName(trimmed);
            pmLocal->setDirty(true);
            if (m_onProjectMetaChanged) m_onProjectMetaChanged();
        }
    });

    auto* sizeRow = host->emplaceChild<guik::Widget>(&m_app);
    sizeRow->style().direction = guik::FlexDirection::Row;
    sizeRow->setGap(guik::SpacingToken::Xs);

    auto* wStep = sizeRow->emplaceChild<guik::InputStepper>(&m_app);
    wStep->setLabel("Width");
    wStep->style().flex_grow = 1.0f;
    wStep->style().min_width = 108.0f;
    wStep->setRange(200.0, 2048.0, 1.0);
    wStep->setValue(static_cast<double>(uiState->getWidth()), false);
    wStep->onValueCommitted.connect([this](double v) {
        if (m_syncing) return;
        auto* pmLocal = m_ctrl.getProjectManager();
        auto* us = pmLocal->getUiState();
        pmLocal->getUndoStack()->push(std::make_unique<ModifyCanvasSizeCommand>(
            pmLocal, us->getWidth(), us->getHeight(), static_cast<int>(v), us->getHeight()));
    });

    auto* hStep = sizeRow->emplaceChild<guik::InputStepper>(&m_app);
    hStep->setLabel("Height");
    hStep->style().flex_grow = 1.0f;
    hStep->style().min_width = 108.0f;
    hStep->setRange(150.0, 2048.0, 1.0);
    hStep->setValue(static_cast<double>(uiState->getHeight()), false);
    hStep->onValueCommitted.connect([this](double v) {
        if (m_syncing) return;
        auto* pmLocal = m_ctrl.getProjectManager();
        auto* us = pmLocal->getUiState();
        pmLocal->getUndoStack()->push(std::make_unique<ModifyCanvasSizeCommand>(
            pmLocal, us->getWidth(), us->getHeight(), us->getWidth(), static_cast<int>(v)));
    });

    auto* bgColField = host->emplaceChild<guik::FormField>("Bg Color Hex", guik::FormFieldLayout::Column, &m_app);
    auto* bgColBox = bgColField->setControl<guik::Textbox>("#FF181A1D", &m_app);
    bgColBox->setText(uiState->getBgColorHex(), false);
    bgColBox->onValueCommitted.connect([this](std::string_view next) {
        if (m_syncing) return;
        auto* pmLocal = m_ctrl.getProjectManager();
        if (pmLocal && pmLocal->getUiState()) {
            pmLocal->getUiState()->setBgColorHex(ds::trim(next));
            pmLocal->setDirty(true);
            if (m_onProjectMetaChanged) m_onProjectMetaChanged();
        }
    });

    auto* bgField = host->emplaceChild<guik::FormField>(ds::tr("Inspector", "BgImage"), guik::FormFieldLayout::Column, &m_app);
    auto* bgPicker = bgField->setControl<guik::PathPicker>(uiState->getBgImage(), &m_app);
    bgPicker->setButtonLabel(ds::tr("Inspector", "Browse"));
    bgPicker->onBrowseRequested.connect([this]() {
        guik::FileDialogs::openFiles(
            m_app, m_ownerWindow,
            {{"Images", "png;jpg;jpeg;bmp"}, {"All Files", "*"}},
            false, {},
            [this](std::vector<std::string> files) {
                if (files.empty()) return;
                auto* pmLocal = m_ctrl.getProjectManager();
                auto* us = pmLocal->getUiState();
                pmLocal->getUndoStack()->push(std::make_unique<ModifyCanvasBgCommand>(
                    pmLocal, us->getBgImage(), files.front(), us->getBgMode(), us->getBgMode()));
            });
    });

    auto* modeField = host->emplaceChild<guik::FormField>(ds::tr("Inspector", "BgMode"), guik::FormFieldLayout::Column, &m_app);
    auto* modeCombo = modeField->setControl<guik::DropdownList>(&m_app);
    modeCombo->setOptions({"Stretch", "Center", "Absolute"});
    modeCombo->setSelectedIndex(static_cast<size_t>(uiState->getBgMode()), false);
    modeCombo->onSelectionChanged.connect([this](size_t idx, std::string_view) {
        if (m_syncing || idx > 2) return;
        auto* pmLocal = m_ctrl.getProjectManager();
        auto* us = pmLocal->getUiState();
        pmLocal->getUndoStack()->push(std::make_unique<ModifyCanvasBgCommand>(
            pmLocal, us->getBgImage(), us->getBgImage(), us->getBgMode(), static_cast<BgMode>(idx)));
    });
}

// ============================================================================
// ExplorerPanelView
// ============================================================================
ExplorerPanelView::ExplorerPanelView(guik::ApplicationContext& app,
                                     guik::Widget* parent,
                                     ApplicationController& ctrl,
                                     SelectionState& selection)
    : m_app(app), m_ctrl(ctrl), m_selection(selection) {
    m_root = parent->emplaceChild<guik::Container>(&m_app);
    m_root->style().direction = guik::FlexDirection::Column;
    m_root->style().flex_grow = 1.0f;
    m_root->setPadding(guik::SpacingToken::Sm);
    m_root->setGap(guik::SpacingToken::Xs);

    m_titleLabel = m_root->emplaceChild<guik::Label>(ds::tr("Explorer", "Heading"), &m_app);
    m_titleLabel->setRole(guik::TextRole::SectionTitle);

    m_list = m_root->emplaceChild<guik::Listbox>(&m_app);
    m_list->style().flex_grow = 1.0f;
    m_list->setEmptyMessage(ds::tr("Explorer", "Empty"));
    m_list->onSelectionChanged.connect([this](size_t idx) {
        if (idx >= m_entries.size()) return;
        const auto& e = m_entries[idx];
        if (e.isUi) m_selection.selectUiComponent(e.id);
        else m_selection.selectNode(e.id, -1);
    });

    auto* pm = m_ctrl.getProjectManager();
    m_connections.push_back(ds::connectScoped(pm->onProjectLoaded, [this]() { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onNodeAdded, [this](const ds::Uuid&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onNodeRemoved, [this](const ds::Uuid&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onNodeModified, [this](const ds::Uuid&, const std::string&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onConnectionModified, [this](const Connection&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onConnectionRemoved, [this](const Connection&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onUiComponentAdded, [this](const ds::Uuid&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onUiComponentRemoved, [this](const ds::Uuid&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onUiComponentModified, [this](const ds::Uuid&, const std::string&) { scheduleRefresh(); }));

    refresh();
}

ExplorerPanelView::~ExplorerPanelView() {
    if (m_alive) m_alive->store(false, std::memory_order_release);
}

void ExplorerPanelView::refreshLocalization() {
    if (m_titleLabel) m_titleLabel->setText(ds::tr("Explorer", "Heading"));
    if (m_list) m_list->setEmptyMessage(ds::tr("Explorer", "Empty"));
}

void ExplorerPanelView::scheduleRefresh() {
    if (m_refreshScheduled) return;
    m_refreshScheduled = true;
    auto alive = m_alive;
    m_app.post([this, alive]() {
        if (!alive->load(std::memory_order_acquire)) return;
        m_refreshScheduled = false;
        refresh();
    });
}

void ExplorerPanelView::refresh() {
    if (!m_list) return;
    auto* pm = m_ctrl.getProjectManager();
    if (!pm) return;

    m_entries.clear();
    std::vector<std::string> items;
    for (const auto& [id, node] : pm->getAllNodes()) {
        if (!node) continue;
        m_entries.push_back({false, id});
        items.push_back("[" + node->type + "] " + (node->name.empty() ? node->type : node->name));
    }
    for (const auto& [id, comp] : pm->getAllUiComponents()) {
        if (!comp) continue;
        m_entries.push_back({true, id});
        items.push_back("[UI:" + comp->type + "] " + (comp->name.empty() ? comp->type : comp->name));
    }
    m_list->setItems(std::move(items));
}

// ============================================================================
// AssetsPanelView
// ============================================================================
AssetsPanelView::AssetsPanelView(guik::ApplicationContext& app,
                                 guik::Widget* parent,
                                 ApplicationController& ctrl,
                                 std::function<void(const std::string&)> onInsertUiElement)
    : m_app(app), m_ctrl(ctrl), m_onInsertUiElement(std::move(onInsertUiElement)) {
    m_root = parent->emplaceChild<guik::Container>(&m_app);
    m_root->style().direction = guik::FlexDirection::Column;
    m_root->style().flex_grow = 1.0f;
    m_root->setPadding(guik::SpacingToken::Sm);
    m_root->setGap(guik::SpacingToken::Xs);

    // UI Elements Insert Palette (centralized GUIK SVG icons, per Decent Sampler UI Designer workflow)
    {
        auto* palSec = m_root->emplaceChild<guik::CollapsibleSection>(
            "UI Elements", "Insert into DS UI Canvas", true, &m_app);
        auto* palHost = palSec->content();
        palHost->style().direction = guik::FlexDirection::Column;
        palHost->setGap(guik::SpacingToken::Xs);

        struct PaletteEntry {
            const char* type;
            const char* icon;
            const char* label;
        };
        static constexpr PaletteEntry kPalette[] = {
            {"UiKnob",            "knob",         "Knob"},
            {"UiSlider",          "sliders",      "Slider"},
            {"UiButton",          "power",        "Button"},
            {"UiLabel",           "tag",          "Label"},
            {"UiMenu",            "map",          "Menu"},
            {"UiXYPad",           "xy_pad",       "XY Pad"},
            {"UiKeyboard",        "keyboard",     "Keyboard"},
            {"UiImage",           "image",        "Image"},
            {"UiMultiFrameImage", "layers",       "Multi-Img"},
            {"UiShape",           "grid",         "Shape"},
            {"UiLine",            "minus",        "Line"},
            {"UiOscilloscope",    "oscilloscope", "Scope"}
        };

        guik::Widget* palRow = nullptr;
        constexpr size_t kPaletteCount = sizeof(kPalette) / sizeof(kPalette[0]);
        for (size_t i = 0; i < kPaletteCount; ++i) {
            if (i % 2 == 0) {
                palRow = palHost->emplaceChild<guik::Container>(&m_app);
                palRow->style().direction = guik::FlexDirection::Row;
                palRow->setGap(guik::SpacingToken::Xs);
            }
            const auto& item = kPalette[i];
            auto* btn = palRow->emplaceChild<guik::Button>(item.label, guik::ButtonVariant::Secondary, &m_app);
            btn->style().flex_grow = 1.0f;
            btn->style().width = 0.0f;
            btn->setLeadingIcon(item.icon);
            const std::string elemType = item.type;
            btn->onClick.connect([this, elemType]() {
                if (m_onInsertUiElement) m_onInsertUiElement(elemType);
            });
        }
    }

    m_countLabel = m_root->emplaceChild<guik::Label>(ds::tr("Dock", "Assets") + " (0)", &m_app);
    m_countLabel->setRole(guik::TextRole::SectionTitle);

    m_list = m_root->emplaceChild<guik::Listbox>(&m_app);
    m_list->style().flex_grow = 1.0f;
    m_list->setEmptyMessage(ds::tr("Assets", "Empty"));

    auto* pm = m_ctrl.getProjectManager();
    m_connections.push_back(ds::connectScoped(pm->onProjectLoaded, [this]() { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onNodeAdded, [this](const ds::Uuid&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onNodeRemoved, [this](const ds::Uuid&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onNodeModified, [this](const ds::Uuid&, const std::string&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onConnectionModified, [this](const Connection&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onConnectionRemoved, [this](const Connection&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onUiComponentAdded, [this](const ds::Uuid&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onUiComponentRemoved, [this](const ds::Uuid&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onUiComponentModified, [this](const ds::Uuid&, const std::string&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->getUiState()->onBgImageChanged, [this](const std::string&) { scheduleRefresh(); }));

    refresh();
}

AssetsPanelView::~AssetsPanelView() {
    if (m_alive) m_alive->store(false, std::memory_order_release);
}

void AssetsPanelView::scheduleRefresh() {
    if (m_refreshScheduled) return;
    m_refreshScheduled = true;
    auto alive = m_alive;
    m_app.post([this, alive]() {
        if (!alive->load(std::memory_order_acquire)) return;
        m_refreshScheduled = false;
        refresh();
    });
}

void AssetsPanelView::refresh() {
    if (!m_list) return;
    auto* pm = m_ctrl.getProjectManager();
    if (!pm) return;

    std::set<std::string> uniquePaths;
    auto addIf = [&](const std::string& p) { if (!p.empty()) uniquePaths.insert(p); };

    addIf(pm->getUiState()->getBgImage());
    for (const auto& [id, node] : pm->getAllNodes()) {
        if (!node) continue;
        if (node->type == "SampleGroup") {
            const auto* sg = static_cast<const SampleGroup*>(node.get());
            addIf(sg->oscParams.wavetableFile);
            for (const auto& z : sg->zones) addIf(z.samplePath);
        } else if (node->type == "Reverb") {
            addIf(static_cast<const ReverbNode*>(node.get())->irPath);
        }
    }
    for (const auto& [id, comp] : pm->getAllUiComponents()) {
        if (!comp) continue;
        if (comp->type == "UiKnob") addIf(static_cast<const UiKnob*>(comp.get())->filmstripPath);
        else if (comp->type == "UiSlider") addIf(static_cast<const UiSlider*>(comp.get())->filmstripPath);
        else if (comp->type == "UiButton") {
            addIf(static_cast<const UiButton*>(comp.get())->imagePathOn);
            addIf(static_cast<const UiButton*>(comp.get())->imagePathOff);
        } else if (comp->type == "UiImage") addIf(static_cast<const UiImage*>(comp.get())->imagePath);
        else if (comp->type == "UiMultiFrameImage") addIf(static_cast<const UiMultiFrameImage*>(comp.get())->imagePath);
    }

    std::vector<std::string> items;
    std::vector<std::string> tooltips;
    items.reserve(uniquePaths.size());
    tooltips.reserve(uniquePaths.size());
    for (const auto& raw : uniquePaths) {
        const std::string rel = pm->makeRelativeAssetPath(raw);
        const std::string fname = ds::fileNameOf(rel);
        const std::filesystem::path p = ds::pathFromUtf8(rel);
        const std::string parentDir = ds::pathToUtf8(p.parent_path());
        items.push_back(parentDir.empty() ? fname : (fname + "  (" + parentDir + ")"));
        tooltips.push_back(pm->resolveAssetPath(raw));
    }
    if (m_countLabel) {
        m_countLabel->setText(ds::tr("Dock", "Assets") + " (" + std::to_string(items.size()) + ")");
    }
    m_list->setEmptyMessage(ds::tr("Assets", "Empty"));
    m_list->setItems(std::move(items));
    m_list->setItemTooltips(std::move(tooltips));
}

} // namespace ds::ui
