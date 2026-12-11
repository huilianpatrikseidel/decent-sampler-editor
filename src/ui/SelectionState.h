#pragma once

#include <optional>

#include "common/Signal.h"
#include "common/Uuid.h"
#include "core/models/GraphStructures.h"

namespace ds::ui {

/// Centralized UI selection state shared across all workspaces, dock panels, and Properties Inspector.
class SelectionState {
public:
    [[nodiscard]] const ds::Uuid& selectedNodeId() const noexcept { return m_selectedNodeId; }
    [[nodiscard]] int selectedZoneIndex() const noexcept { return m_selectedZoneIndex; }
    [[nodiscard]] const ds::Uuid& selectedUiComponentId() const noexcept { return m_selectedUiComponentId; }
    [[nodiscard]] const std::optional<Connection>& selectedConnection() const noexcept { return m_selectedConnection; }

    void selectNode(const ds::Uuid& nodeId, int zoneIndex = -1) {
        m_selectedNodeId = nodeId;
        m_selectedZoneIndex = zoneIndex;
        m_selectedUiComponentId = {};
        m_selectedConnection.reset();
        onSelectionChanged.emit();
    }

    void selectZone(const ds::Uuid& groupId, int zoneIndex) {
        m_selectedNodeId = groupId;
        m_selectedZoneIndex = zoneIndex;
        m_selectedUiComponentId = {};
        m_selectedConnection.reset();
        onSelectionChanged.emit();
    }

    void selectUiComponent(const ds::Uuid& compId) {
        m_selectedUiComponentId = compId;
        m_selectedZoneIndex = -1;
        m_selectedConnection.reset();
        onSelectionChanged.emit();
    }

    void selectConnection(const Connection& conn) {
        m_selectedNodeId = {};
        m_selectedZoneIndex = -1;
        m_selectedUiComponentId = {};
        m_selectedConnection = conn;
        onSelectionChanged.emit();
    }

    void clearAll() {
        m_selectedNodeId = {};
        m_selectedZoneIndex = -1;
        m_selectedUiComponentId = {};
        m_selectedConnection.reset();
        onSelectionChanged.emit();
    }

    ds::Signal<> onSelectionChanged;

private:
    ds::Uuid m_selectedNodeId;
    int m_selectedZoneIndex{-1};
    ds::Uuid m_selectedUiComponentId;
    std::optional<Connection> m_selectedConnection;
};

} // namespace ds::ui
