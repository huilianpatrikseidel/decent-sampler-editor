#pragma once

#include <chrono>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "common/Signal.h"
#include "common/UndoStack.h"
#include "common/Uuid.h"
#include "CoreLibExport.h"
#include "PresetManager.h"
#include "models/AudioNodes.h"
#include "models/GraphStructures.h"
#include "models/ProjectStates.h"
#include "models/UiComponents.h"

class CORELIB_EXPORT ProjectManager {
    friend class ProjectSerializer;

public:
    ProjectManager();

    bool createNewProject(const std::string& projectName);
    bool loadProject(const std::string& projectData, int id = -1);
    bool saveProject();

    /// Optional periodic UI-thread tick to execute debounced auto-save after 2 seconds of inactivity.
    void tickAutoSave();

    [[nodiscard]] int getCurrentProjectId() const noexcept { return m_currentProjectId; }
    void setCurrentProjectId(int id) noexcept { m_currentProjectId = id; }

    void clearProject();
    void clearProjectNodes();

    [[nodiscard]] const std::string& getCurrentProjectName() const noexcept { return m_currentProjectName; }
    void setCurrentProjectName(const std::string& name) { m_currentProjectName = name; }

    [[nodiscard]] const std::string& getProjectBaseDir() const noexcept { return m_projectBaseDir; }
    void setProjectBaseDir(std::string dir);
    [[nodiscard]] std::string resolveAssetPath(std::string_view assetPath) const;
    [[nodiscard]] std::string makeRelativeAssetPath(std::string_view assetPath) const;

    [[nodiscard]] PresetManager* getPresetManager() noexcept { return m_presetManager.get(); }
    [[nodiscard]] const PresetManager* getPresetManager() const noexcept { return m_presetManager.get(); }

    [[nodiscard]] UiStateModel* getUiState() const noexcept { return m_uiState.get(); }
    [[nodiscard]] AudioStateModel* getAudioState() const noexcept { return m_audioState.get(); }

    [[nodiscard]] ds::UndoStack* getUndoStack() noexcept { return &m_undoStack; }

    void setSignalsBlocked(bool blocked) noexcept { m_signalsBlocked = blocked; }
    [[nodiscard]] bool signalsBlocked() const noexcept { return m_signalsBlocked; }

    void addNode(std::unique_ptr<Node> node);
    [[nodiscard]] Node* getNode(const ds::Uuid& id) const;
    std::unique_ptr<Node> removeNode(const ds::Uuid& id);
    ds::Uuid ensureMasterNode();
    [[nodiscard]] ds::Uuid getMasterNodeId() const;

    void setNodePosition(const ds::Uuid& id, double x, double y);
    [[nodiscard]] Point2D getNodePosition(const ds::Uuid& id) const;

    void addUiComponent(std::unique_ptr<UiComponent> comp);
    [[nodiscard]] UiComponent* getUiComponent(const ds::Uuid& id) const;
    std::unique_ptr<UiComponent> removeUiComponent(const ds::Uuid& id);
    void setUiComponentModified(const ds::Uuid& id, const std::string& propertyName);

    [[nodiscard]] const std::unordered_map<ds::Uuid, std::unique_ptr<Node>>& getAllNodes() const noexcept { return m_nodes; }
    [[nodiscard]] const std::unordered_map<ds::Uuid, std::unique_ptr<UiComponent>>& getAllUiComponents() const noexcept { return m_uiComponents; }

    void addConnection(const Connection& conn);
    void removeConnection(const Connection& conn);
    bool updateConnectionParams(const Connection& conn, const ModConnectionParams& params);
    [[nodiscard]] bool canConnect(const Connection& conn) const;

    [[nodiscard]] ds::Uuid getOutputBus(const ds::Uuid& channelId) const;
    [[nodiscard]] bool canRouteToBus(const ds::Uuid& channelId, const ds::Uuid& busId) const;
    [[nodiscard]] std::vector<Connection> getConnectionsForNode(const ds::Uuid& id) const;
    [[nodiscard]] const std::vector<Connection>& getAllConnections() const noexcept { return m_connections; }

    void setNodeModified(const ds::Uuid& id, const std::string& propertyName);
    void setDirty(bool dirty);
    [[nodiscard]] bool isDirty() const noexcept { return m_isDirty; }

    void reorderEffect(const ds::Uuid& srcFxId, const ds::Uuid& srcChId,
                       const ds::Uuid& tgtFxId, const ds::Uuid& tgtChId);

    // Domain Signals (pure C++20)
    ds::Signal<const ds::Uuid&> onNodeAdded;
    ds::Signal<const ds::Uuid&> onNodeRemoved;
    ds::Signal<const ds::Uuid&, const std::string&> onNodeModified;
    ds::Signal<const Connection&> onConnectionAdded;
    ds::Signal<const Connection&> onConnectionRemoved;
    ds::Signal<const Connection&> onConnectionModified;

    ds::Signal<const ds::Uuid&> onUiComponentAdded;
    ds::Signal<const ds::Uuid&> onUiComponentRemoved;
    ds::Signal<const ds::Uuid&, const std::string&> onUiComponentModified;

    ds::Signal<> onProjectLoaded;
    ds::Signal<> onProjectSaved;
    ds::Signal<int, const std::string&> onProjectSavedWithData;
    ds::Signal<bool> onProjectDirtyChanged;

private:
    bool m_isDirty = false;
    bool m_signalsBlocked = false;
    std::string m_currentProjectName;
    std::string m_projectBaseDir;
    int m_currentProjectId = -1;
    int64_t m_nextOrderIndex = 1;
    bool m_autoSavePending = false;
    std::chrono::steady_clock::time_point m_lastDirtyTime{};

    std::unique_ptr<PresetManager> m_presetManager;
    std::unique_ptr<UiStateModel> m_uiState;
    std::unique_ptr<AudioStateModel> m_audioState;

    std::unordered_map<ds::Uuid, std::unique_ptr<Node>> m_nodes;
    std::unordered_map<ds::Uuid, Point2D> m_nodePositions;
    std::unordered_map<ds::Uuid, std::unique_ptr<UiComponent>> m_uiComponents;
    std::vector<Connection> m_connections;
    ds::UndoStack m_undoStack;
};
