#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <guik/guik.hpp>

#include "common/Signal.h"
#include "common/Uuid.h"
#include "core/ApplicationController.h"
#include "ui/AppUiLibExport.h"
#include "ui/SelectionState.h"

namespace ds::ui {

/// Audio & Modulation Node Graph workspace backed by guik::NodeGraphCanvas
/// supporting typed ports, Subgraph drill-down navigation, edge inspection, and Undo/Redo.
class APPUILIB_EXPORT NodeMapWorkspaceView {
public:
    NodeMapWorkspaceView(guik::ApplicationContext& app,
                         guik::Widget* parent,
                         ApplicationController& ctrl,
                         SelectionState& selection,
                         std::function<void(const ds::Uuid&)> onEditEffectRequested = {});
    ~NodeMapWorkspaceView();

    [[nodiscard]] guik::Widget* root() const noexcept { return m_root; }
    [[nodiscard]] guik::NodeGraphCanvas* canvas() const noexcept { return m_canvas; }
    [[nodiscard]] const ds::Uuid& currentSubgraphId() const noexcept { return m_currentSubgraphId; }

    void enterSubgraph(const ds::Uuid& subgraphId);
    void exitToRoot();
    void refresh();
    void refreshLocalization();

    [[nodiscard]] static std::pair<double, double> estimateNodeBoxSize(const Node& n);
    [[nodiscard]] static std::unordered_map<ds::Uuid, Point2D> computeAutoLayoutPositions(
        const ProjectManager* pm, const ds::Uuid& subgraphScopeId);

private:
    void scheduleRefresh();
    void rebuildAddPaletteOptions();
    void addNodeByOptionIndex(size_t idx, guik::Vec2F worldPos = {0.0f, 0.0f}, bool usePos = false);
    void addNodeByType(const std::string& typeName, const std::string& subKind = {},
                       guik::Vec2F worldPos = {0.0f, 0.0f}, bool usePos = false);
    void groupSelectedNodes();
    void autoLayoutScope();
    void deleteSelected(uint64_t nodeFastId, uint64_t edgeId);
    void openContextMenuAt(uint64_t hitNodeFastId, guik::Vec2F worldPos);

    guik::ApplicationContext& m_app;
    ApplicationController& m_ctrl;
    SelectionState& m_selection;
    std::function<void(const ds::Uuid&)> m_onEditEffectRequested;

    guik::Widget* m_root{nullptr};
    guik::Button* m_rootCrumbBtn{nullptr};
    guik::Label* m_crumbSepLabel{nullptr};
    guik::Button* m_subCrumbBtn{nullptr};
    guik::DropdownList* m_catCombo{nullptr};
    guik::DropdownList* m_addCombo{nullptr};
    std::vector<size_t> m_filteredPaletteIndices;
    guik::Button* m_addBtn{nullptr};
    guik::Button* m_groupBtn{nullptr};
    guik::Button* m_layoutBtn{nullptr};
    guik::Button* m_fitBtn{nullptr};
    guik::Button* m_delBtn{nullptr};
    guik::Label* m_dagBadge{nullptr};
    guik::NodeGraphCanvas* m_canvas{nullptr};
    guik::ContextualMenu* m_contextMenu{nullptr};

    ds::Uuid m_currentSubgraphId;
    std::unordered_map<uint64_t, ds::Uuid> m_fastToUuid;
    std::unordered_map<uint64_t, Connection> m_edgeIdToConn;
    bool m_syncing{false};
    bool m_refreshScheduled{false};
    std::shared_ptr<std::atomic<bool>> m_alive{std::make_shared<std::atomic<bool>>(true)};
    std::vector<ds::ScopedConnection> m_connections;
};

} // namespace ds::ui
