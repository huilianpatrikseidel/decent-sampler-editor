#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <guik/guik.hpp>

#include "common/Signal.h"
#include "common/Uuid.h"
#include "core/ApplicationController.h"
#include "ui/AppUiLibExport.h"
#include "ui/SelectionState.h"

namespace ds::ui {

/// Right-dock contextual Properties Inspector for UI components, sample zones, audio nodes, and canvas.
class APPUILIB_EXPORT PropertiesInspectorView {
public:
    PropertiesInspectorView(guik::ApplicationContext& app,
                            guik::Widget* parent,
                            ApplicationController& ctrl,
                            SelectionState& selection,
                            guik::Window* ownerWindow,
                            std::function<void(const ds::Uuid&)> onOpenEffectEditor = {},
                            std::function<void()> onProjectMetaChanged = {});
    ~PropertiesInspectorView();

    [[nodiscard]] guik::Widget* root() const noexcept { return m_root; }
    void refresh();
    void scheduleRefresh();

private:
    void buildUiComponentInspector(UiComponent* comp);
    void buildZoneInspector(SampleGroup* sg, int zoneIdx);
    void buildNodeInspector(Node* node);
    void buildConnectionInspector(const Connection& conn);
    void buildCanvasInspector();

    guik::ApplicationContext& m_app;
    ApplicationController& m_ctrl;
    SelectionState& m_selection;
    guik::Window* m_ownerWindow{nullptr};
    std::function<void(const ds::Uuid&)> m_onOpenEffectEditor;
    std::function<void()> m_onProjectMetaChanged;

    guik::ScrollView* m_root{nullptr};
    guik::Widget* m_content{nullptr};
    bool m_syncing{false};
    bool m_refreshScheduled{false};
    std::shared_ptr<std::atomic<bool>> m_alive{std::make_shared<std::atomic<bool>>(true)};
    std::vector<ds::ScopedConnection> m_connections;
};

/// Right-dock Project Explorer listing all Audio Nodes and UI Components.
class APPUILIB_EXPORT ExplorerPanelView {
public:
    ExplorerPanelView(guik::ApplicationContext& app,
                      guik::Widget* parent,
                      ApplicationController& ctrl,
                      SelectionState& selection);
    ~ExplorerPanelView();

    [[nodiscard]] guik::Widget* root() const noexcept { return m_root; }
    void refresh();
    void refreshLocalization();

private:
    void scheduleRefresh();

    struct Entry {
        bool isUi{false};
        ds::Uuid id;
    };

    guik::ApplicationContext& m_app;
    ApplicationController& m_ctrl;
    SelectionState& m_selection;

    guik::Widget* m_root{nullptr};
    guik::Label* m_titleLabel{nullptr};
    guik::Listbox* m_list{nullptr};
    std::vector<Entry> m_entries;
    bool m_refreshScheduled{false};
    std::shared_ptr<std::atomic<bool>> m_alive{std::make_shared<std::atomic<bool>>(true)};
    std::vector<ds::ScopedConnection> m_connections;
};

/// Right-dock Assets panel listing all referenced audio samples, IRs, wavetables, and images.
class APPUILIB_EXPORT AssetsPanelView {
public:
    AssetsPanelView(guik::ApplicationContext& app,
                    guik::Widget* parent,
                    ApplicationController& ctrl,
                    std::function<void(const std::string&)> onInsertUiElement = {});
    ~AssetsPanelView();

    [[nodiscard]] guik::Widget* root() const noexcept { return m_root; }
    void setOnInsertUiElement(std::function<void(const std::string&)> cb) {
        m_onInsertUiElement = std::move(cb);
    }
    void refresh();

private:
    void scheduleRefresh();

    guik::ApplicationContext& m_app;
    ApplicationController& m_ctrl;
    std::function<void(const std::string&)> m_onInsertUiElement;

    guik::Widget* m_root{nullptr};
    guik::Label* m_countLabel{nullptr};
    guik::Listbox* m_list{nullptr};
    bool m_refreshScheduled{false};
    std::shared_ptr<std::atomic<bool>> m_alive{std::make_shared<std::atomic<bool>>(true)};
    std::vector<ds::ScopedConnection> m_connections;
};

} // namespace ds::ui
