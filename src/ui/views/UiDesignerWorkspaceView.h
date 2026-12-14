#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <guik/guik.hpp>

#include "common/Signal.h"
#include "core/ApplicationController.h"
#include "ui/AppUiLibExport.h"
#include "ui/SelectionState.h"
#include "ui/ds_designer/DsNativeCanvas.h"

namespace ds::ui {

/// Decent Sampler UI Designer workspace: hosts the authentic native Decent Sampler
/// player canvas (DsNativeCanvas) and toolbar controls (Edit/Live, Grid, Zoom, Delete).
/// Element insertion buttons live inside the right dock AssetsPanelView palette.
class APPUILIB_EXPORT UiDesignerWorkspaceView {
public:
    UiDesignerWorkspaceView(guik::ApplicationContext& app,
                            guik::Widget* parent,
                            ApplicationController& ctrl,
                            SelectionState& selection);
    ~UiDesignerWorkspaceView();

    [[nodiscard]] guik::Widget* root() const noexcept { return m_root; }
    [[nodiscard]] DsNativeCanvas* canvas() const noexcept { return m_canvas; }

    void addComponentByType(const std::string& type);
    void refreshCanvas();
    void refreshLocalization();

    [[nodiscard]] static std::vector<uint8_t> renderProjectBackgroundPng(
        const ProjectManager* pm,
        const guik::ThemeTokens& theme);

private:
    void deleteSelectedComponent();
    void updateZoomLabel();
    void updateApplyDefaultsButton();

    guik::ApplicationContext& m_app;
    ApplicationController& m_ctrl;
    SelectionState& m_selection;

    guik::Widget* m_root{nullptr};
    guik::SegmentedButton* m_modeSeg{nullptr};
    guik::Button* m_applyDefaultsBtn{nullptr};
    guik::DropdownList* m_tabCombo{nullptr};
    guik::Button* m_addTabBtn{nullptr};
    guik::Button* m_gridBtn{nullptr};
    guik::Button* m_zoomOutBtn{nullptr};
    guik::Button* m_zoomResetBtn{nullptr};
    guik::Button* m_zoomInBtn{nullptr};
    guik::Button* m_zoomFitBtn{nullptr};
    guik::Button* m_delBtn{nullptr};
    guik::Label* m_sizeLabel{nullptr};
    DsNativeCanvas* m_canvas{nullptr};

    int m_insertStagger{0};
    std::shared_ptr<std::atomic<bool>> m_alive{std::make_shared<std::atomic<bool>>(true)};
    std::vector<ds::ScopedConnection> m_connections;
};

} // namespace ds::ui
