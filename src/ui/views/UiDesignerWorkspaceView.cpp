#include "ui/views/UiDesignerWorkspaceView.h"

#include <cmath>
#include <memory>

#include "commands/UiCommands.h"
#include "common/I18n.h"
#include "core/LivePreviewEngine.h"
#include "core/ProjectManager.h"
#include "core/models/UiComponents.h"

namespace ds::ui {

UiDesignerWorkspaceView::UiDesignerWorkspaceView(guik::ApplicationContext& app,
                                                 guik::Widget* parent,
                                                 ApplicationController& ctrl,
                                                 SelectionState& selection)
    : m_app(app), m_ctrl(ctrl), m_selection(selection) {
    m_root = parent->emplaceChild<guik::Container>(&m_app);
    m_root->style().direction = guik::FlexDirection::Column;
    m_root->style().flex_grow = 1.0f;
    m_root->setPadding(guik::SpacingToken::Xs);
    m_root->setGap(guik::SpacingToken::Xs);

    // Clean UI Designer Toolbar (Edit/Live Mode, Grid Snap, Zoom, Delete — NO element creation buttons)
    auto* toolbar = m_root->emplaceChild<guik::Toolbar>(&m_app);
    toolbar->setPadding(guik::SpacingToken::Xs, guik::SpacingToken::Sm);
    toolbar->setGap(guik::SpacingToken::Sm);

    m_modeSeg = toolbar->emplaceChild<guik::SegmentedButton>(&m_app);
    m_modeSeg->setSegments({ds::tr("UiDesigner", "EditMode"), ds::tr("UiDesigner", "LivePreview")});
    m_modeSeg->style().width = 192.0f;
    m_modeSeg->style().min_width = 192.0f;
    m_modeSeg->style().flex_shrink = 0.0f;
    m_modeSeg->setSelectedIndex(0, false);
    m_modeSeg->onSelectionChanged.connect([this](size_t idx) {
        const bool live = (idx == 1);
        if (auto* eng = m_ctrl.livePreviewEngine()) {
            if (live) {
                eng->enter();
            } else {
                eng->exit();
            }
        }
        if (m_canvas) m_canvas->setLiveMode(live);
        updateApplyDefaultsButton();
    });

    m_applyDefaultsBtn = toolbar->emplaceChild<guik::Button>("Apply Defaults", guik::ButtonVariant::Secondary, &m_app);
    m_applyDefaultsBtn->style().flex_shrink = 0.0f;
    m_applyDefaultsBtn->setTooltipText("Commit adjusted Live Preview control values into project defaults");
    m_applyDefaultsBtn->setVisible(false);
    m_applyDefaultsBtn->setEnabled(false);
    m_applyDefaultsBtn->onClick.connect([this]() {
        if (auto* eng = m_ctrl.livePreviewEngine()) {
            eng->applyToProject();
        }
        updateApplyDefaultsButton();
        refreshCanvas();
    });

    m_tabCombo = toolbar->emplaceChild<guik::DropdownList>(&m_app);
    m_tabCombo->style().width = 104.0f;
    m_tabCombo->setTooltipText("Active <ui> <tab>");
    m_tabCombo->onSelectionChanged.connect([this](size_t, std::string_view tabName) {
        if (auto* pm = m_ctrl.getProjectManager(); pm && pm->getUiState()) {
            pm->getUiState()->setActiveTabName(std::string(tabName));
            refreshCanvas();
        }
    });

    m_addTabBtn = toolbar->emplaceChild<guik::Button>("+ Tab", guik::ButtonVariant::Ghost, &m_app);
    m_addTabBtn->style().flex_shrink = 0.0f;
    m_addTabBtn->setTooltipText("Add <tab> to <ui>");
    m_addTabBtn->onClick.connect([this]() {
        auto* pm = m_ctrl.getProjectManager();
        if (!pm || !pm->getUiState()) return;
        auto* ui = pm->getUiState();
        std::vector<std::string> tabs = ui->getTabNames();
        if (tabs.empty()) tabs.push_back("main");
        const std::string nextName = "tab" + std::to_string(tabs.size() + 1);
        tabs.push_back(nextName);
        ui->setTabNames(tabs);
        ui->setActiveTabName(nextName);
        refreshCanvas();
    });

    m_gridBtn = toolbar->emplaceChild<guik::Button>("Grid On", guik::ButtonVariant::Secondary, &m_app);
    m_gridBtn->style().flex_shrink = 0.0f;
    m_gridBtn->setLeadingIcon("grid");
    m_gridBtn->onClick.connect([this]() {
        if (!m_canvas) return;
        const bool next = !m_canvas->showGrid();
        m_canvas->setShowGrid(next);
        m_canvas->setSnapToGrid(next);
        m_gridBtn->setLabel(next ? "Grid On" : "Grid Off");
    });

    m_zoomOutBtn = toolbar->emplaceChild<guik::Button>("", guik::ButtonVariant::Ghost, &m_app);
    m_zoomOutBtn->setIconOnly("minus", "Zoom Out");
    m_zoomOutBtn->onClick.connect([this]() {
        if (!m_canvas) return;
        m_canvas->setZoom(m_canvas->zoom() - 0.15f);
        updateZoomLabel();
    });

    m_zoomResetBtn = toolbar->emplaceChild<guik::Button>("100%", guik::ButtonVariant::Ghost, &m_app);
    m_zoomResetBtn->style().flex_shrink = 0.0f;
    m_zoomResetBtn->onClick.connect([this]() {
        if (!m_canvas) return;
        m_canvas->resetView();
        updateZoomLabel();
    });

    m_zoomInBtn = toolbar->emplaceChild<guik::Button>("", guik::ButtonVariant::Ghost, &m_app);
    m_zoomInBtn->setIconOnly("plus", "Zoom In");
    m_zoomInBtn->onClick.connect([this]() {
        if (!m_canvas) return;
        m_canvas->setZoom(m_canvas->zoom() + 0.15f);
        updateZoomLabel();
    });

    m_zoomFitBtn = toolbar->emplaceChild<guik::Button>("Fit", guik::ButtonVariant::Ghost, &m_app);
    m_zoomFitBtn->style().flex_shrink = 0.0f;
    m_zoomFitBtn->onClick.connect([this]() {
        if (!m_canvas) return;
        m_canvas->fitToViewport();
        updateZoomLabel();
    });

    m_delBtn = toolbar->emplaceChild<guik::Button>("", guik::ButtonVariant::Danger, &m_app);
    m_delBtn->setIconOnly("trash", ds::tr("UiDesigner", "DeleteSelected"));
    m_delBtn->onClick.connect([this]() { deleteSelectedComponent(); });

    auto* spacer = toolbar->emplaceChild<guik::Widget>(&m_app);
    spacer->style().flex_grow = 1.0f;

    m_sizeLabel = toolbar->emplaceChild<guik::Label>("812 x 375", &m_app);
    m_sizeLabel->setRole(guik::TextRole::Caption);
    m_sizeLabel->style().flex_shrink = 0.0f;

    m_canvas = m_root->emplaceChild<DsNativeCanvas>(m_app, m_ctrl, m_selection);
    m_canvas->setOnZoomChanged([this](float) { updateZoomLabel(); });

    auto* pm = m_ctrl.getProjectManager();
    m_connections.push_back(ds::connectScoped(pm->onProjectLoaded, [this]() { refreshCanvas(); }));
    m_connections.push_back(ds::connectScoped(pm->onUiComponentAdded, [this](const ds::Uuid&) { refreshCanvas(); }));
    m_connections.push_back(ds::connectScoped(pm->onUiComponentRemoved, [this](const ds::Uuid&) { refreshCanvas(); }));
    m_connections.push_back(ds::connectScoped(pm->onUiComponentModified, [this](const ds::Uuid&, const std::string&) { refreshCanvas(); }));
    m_connections.push_back(ds::connectScoped(pm->getUiState()->onCanvasSizeChanged, [this](int, int) { refreshCanvas(); }));
    m_connections.push_back(ds::connectScoped(pm->getAudioState()->onAudioStateModified, [this]() { refreshCanvas(); }));
    m_connections.push_back(ds::connectScoped(m_selection.onSelectionChanged, [this]() {
        if (m_canvas) m_canvas->markVisualDirty();
    }));
    if (auto* eng = m_ctrl.livePreviewEngine()) {
        m_connections.push_back(ds::connectScoped(eng->onStateChanged, [this]() {
            updateApplyDefaultsButton();
            if (m_canvas) m_canvas->markVisualDirty();
        }));
    }

    refreshCanvas();
}

UiDesignerWorkspaceView::~UiDesignerWorkspaceView() {
    m_alive->store(false, std::memory_order_release);
}

void UiDesignerWorkspaceView::updateApplyDefaultsButton() {
    if (!m_applyDefaultsBtn) return;
    const auto* eng = m_ctrl.livePreviewEngine();
    const bool show = eng && eng->isActive() && eng->isDirtyFromProject();
    m_applyDefaultsBtn->setVisible(show);
    m_applyDefaultsBtn->setEnabled(show);
}

void UiDesignerWorkspaceView::updateZoomLabel() {
    if (!m_zoomResetBtn || !m_canvas) return;
    const int pct = static_cast<int>(std::round(m_canvas->zoom() * 100.0f));
    m_zoomResetBtn->setLabel(std::to_string(pct) + "%");
}

void UiDesignerWorkspaceView::addComponentByType(const std::string& type) {
    auto* pm = m_ctrl.getProjectManager();
    if (!pm) return;

    std::unique_ptr<UiComponent> comp;
    if (type == "UiKnob") {
        auto k = std::make_unique<UiKnob>();
        k->name = "Knob";
        k->width = 64.0;
        k->height = 80.0;
        comp = std::move(k);
    } else if (type == "UiSlider") {
        auto s = std::make_unique<UiSlider>();
        s->name = "Slider";
        s->width = 28.0;
        s->height = 76.0;
        s->style = "linear_vertical";
        comp = std::move(s);
    } else if (type == "UiButton") {
        auto b = std::make_unique<UiButton>();
        b->name = "Button";
        b->width = 110.0;
        b->height = 28.0;
        UiControlState s0;
        s0.name = "Off";
        UiControlState s1;
        s1.name = "On";
        b->states = {std::move(s0), std::move(s1)};
        comp = std::move(b);
    } else if (type == "UiLabel") {
        auto l = std::make_unique<UiLabel>();
        l->name = "Label";
        l->text = "Label";
        l->width = 140.0;
        l->height = 28.0;
        comp = std::move(l);
    } else if (type == "UiMenu") {
        auto m = std::make_unique<UiMenu>();
        m->name = "Menu";
        m->optionItems = {UiMenuOption{"Option A"}, UiMenuOption{"Option B"}};
        m->width = 120.0;
        m->height = 28.0;
        comp = std::move(m);
    } else if (type == "UiXYPad") {
        auto xy = std::make_unique<UiXYPad>();
        xy->name = "XY Pad";
        xy->width = 120.0;
        xy->height = 100.0;
        comp = std::move(xy);
    } else if (type == "UiImage") {
        auto img = std::make_unique<UiImage>();
        img->name = "Image";
        img->width = 120.0;
        img->height = 80.0;
        comp = std::move(img);
    } else if (type == "UiMultiFrameImage") {
        auto mf = std::make_unique<UiMultiFrameImage>();
        mf->name = "Multi-Image";
        mf->width = 64.0;
        mf->height = 64.0;
        comp = std::move(mf);
    } else if (type == "UiShape") {
        auto sh = std::make_unique<UiShape>();
        sh->name = "Rectangle";
        sh->width = 140.0;
        sh->height = 80.0;
        comp = std::move(sh);
    } else if (type == "UiLine") {
        auto ln = std::make_unique<UiLine>();
        ln->name = "Line";
        ln->x1 = 0.0;
        ln->y1 = 0.0;
        ln->x2 = 140.0;
        ln->y2 = 0.0;
        ln->syncBoundsFromEndpoints();
        comp = std::move(ln);
    } else if (type == "UiOscilloscope") {
        auto osc = std::make_unique<UiOscilloscope>();
        osc->name = "Scope";
        osc->width = 180.0;
        osc->height = 60.0;
        comp = std::move(osc);
    }

    if (!comp) return;
    const int offset = (m_insertStagger++ % 6) * 20;
    comp->setPosition(40.0 + static_cast<double>(offset), 40.0 + static_cast<double>(offset));
    comp->zIndex = static_cast<int>(pm->getAllUiComponents().size()) + 1;

    const ds::Uuid newId = comp->id;
    pm->getUndoStack()->push(std::make_unique<AddUiComponentCommand>(pm, std::move(comp)));
    m_selection.selectUiComponent(newId);
    refreshCanvas();
}

void UiDesignerWorkspaceView::deleteSelectedComponent() {
    auto* pm = m_ctrl.getProjectManager();
    const ds::Uuid selId = m_selection.selectedUiComponentId();
    if (!pm || selId.isNull() || !pm->getUiComponent(selId)) return;
    pm->getUndoStack()->push(std::make_unique<RemoveUiComponentCommand>(pm, selId));
    m_selection.selectUiComponent({});
    refreshCanvas();
}

void UiDesignerWorkspaceView::refreshCanvas() {
    auto* pm = m_ctrl.getProjectManager();
    if (pm && pm->getUiState()) {
        if (m_sizeLabel) {
            m_sizeLabel->setText(
                std::to_string(pm->getUiState()->getWidth()) + " x " +
                std::to_string(pm->getUiState()->getHeight()));
        }
        if (m_tabCombo) {
            std::vector<std::string> tabs = pm->getUiState()->getTabNames();
            if (tabs.empty()) tabs = {"main"};
            m_tabCombo->setOptions(tabs);
            const std::string active = pm->getUiState()->getActiveTabName();
            size_t sel = 0;
            for (size_t i = 0; i < tabs.size(); ++i) {
                if (tabs[i] == active) { sel = i; break; }
            }
            m_tabCombo->setSelectedIndex(sel, false);
        }
    }
    if (m_canvas) m_canvas->markVisualDirty();
}

void UiDesignerWorkspaceView::refreshLocalization() {
    if (m_modeSeg) {
        m_modeSeg->setSegments({ds::tr("UiDesigner", "EditMode"), ds::tr("UiDesigner", "LivePreview")});
    }
    if (m_delBtn) {
        m_delBtn->setIconOnly("trash", ds::tr("UiDesigner", "DeleteSelected"));
    }
}

std::vector<uint8_t> UiDesignerWorkspaceView::renderProjectBackgroundPng(
    const ProjectManager* pm,
    const guik::ThemeTokens& theme) {
    return DsNativeCanvas::renderBackgroundPng(pm, theme);
}

} // namespace ds::ui
