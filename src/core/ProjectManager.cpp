#include "ProjectManager.h"

#include <algorithm>
#include <filesystem>
#include <functional>
#include <unordered_set>

#include "common/Utf8.h"
#include "DecibelUtils.h"
#include "GraphCompiler.h"
#include "ProjectSerializer.h"

ProjectManager::ProjectManager() {
    m_presetManager = std::make_unique<PresetManager>(this);
    m_uiState = std::make_unique<UiStateModel>();
    m_audioState = std::make_unique<AudioStateModel>();

    m_undoStack.setUndoLimit(200);

    m_uiState->onStateModified.connect([this]() { setDirty(true); });
    m_audioState->onAudioStateModified.connect([this]() { setDirty(true); });

    createNewProject("Untitled");
}

void ProjectManager::clearProject() {
    m_projectBaseDir.clear();
    clearProjectNodes();
    m_presetManager->clear();
}

void ProjectManager::clearProjectNodes() {
    m_nodes.clear();
    m_nodePositions.clear();
    m_uiComponents.clear();
    m_connections.clear();
    m_undoStack.clear();
    m_nextOrderIndex = 1;
    m_uiState->clear();
    m_audioState->clear();
}

void ProjectManager::setProjectBaseDir(std::string dir) {
    m_projectBaseDir = ds::cleanPath(ds::fromNativeSeparators(dir));
}

std::string ProjectManager::resolveAssetPath(std::string_view assetPath) const {
    if (assetPath.empty()) return {};
    std::string clean = ds::fromNativeSeparators(ds::trim(assetPath));
    if (clean.empty()) return {};
    const std::filesystem::path p = ds::pathFromUtf8(clean);
    if (p.is_absolute()) {
        return ds::cleanPath(clean);
    }
    if (!m_projectBaseDir.empty()) {
        return ds::cleanPath(ds::joinPath(m_projectBaseDir, clean));
    }
    return ds::cleanPath(clean);
}

std::string ProjectManager::makeRelativeAssetPath(std::string_view assetPath) const {
    if (assetPath.empty()) return {};
    std::string clean = ds::fromNativeSeparators(ds::trim(assetPath));
    if (clean.empty()) return {};
    const std::filesystem::path p = ds::pathFromUtf8(clean);
    if (p.is_absolute() && !m_projectBaseDir.empty()) {
        std::string rel = ds::fromNativeSeparators(ds::relativePath(clean, m_projectBaseDir));
        if (!rel.empty() && rel.rfind("..", 0) != 0) {
            return ds::cleanPath(rel);
        }
    }
    return ds::cleanPath(clean);
}

bool ProjectManager::createNewProject(const std::string& projectName) {
    m_currentProjectId = -1;
    m_currentProjectName = projectName;
    clearProject();

    auto sg = std::make_unique<SampleGroup>();
    sg->name = "Group 1";
    sg->id = ds::Uuid::createUuid();
    const ds::Uuid sgId = sg->id;
    m_nodes[sgId] = std::move(sg);
    m_nodePositions[sgId] = Point2D{140.0, 180.0};

    const ds::Uuid masterId = ensureMasterNode();
    m_nodePositions[masterId] = Point2D{740.0, 180.0};
    m_connections.push_back(Connection{sgId, "audio_out", masterId, "audio_in", {}});

    setDirty(false);
    if (!m_signalsBlocked) onProjectLoaded.emit();
    return true;
}

void ProjectManager::setDirty(bool dirty) {
    if (m_isDirty != dirty) {
        m_isDirty = dirty;
        if (!m_signalsBlocked) onProjectDirtyChanged.emit(m_isDirty);
    }
    if (dirty) {
        m_autoSavePending = true;
        m_lastDirtyTime = std::chrono::steady_clock::now();
    } else {
        m_autoSavePending = false;
    }
}

void ProjectManager::tickAutoSave() {
    if (!m_autoSavePending || m_currentProjectId == -1) return;
    const auto elapsed = std::chrono::steady_clock::now() - m_lastDirtyTime;
    if (elapsed >= std::chrono::seconds(2)) {
        m_autoSavePending = false;
        saveProject();
    }
}

void ProjectManager::setNodeModified(const ds::Uuid& id, const std::string& propertyName) {
    setDirty(true);
    if (!m_signalsBlocked) onNodeModified.emit(id, propertyName);
}

void ProjectManager::addNode(std::unique_ptr<Node> node) {
    if (!node) return;
    if (node->orderIndex <= 0) {
        node->orderIndex = m_nextOrderIndex++;
    } else {
        m_nextOrderIndex = std::max(m_nextOrderIndex, node->orderIndex + 1);
    }
    const ds::Uuid id = node->id;
    m_nodes[id] = std::move(node);
    setDirty(true);
    if (!m_signalsBlocked) onNodeAdded.emit(id);
}

Node* ProjectManager::getNode(const ds::Uuid& id) const {
    const auto it = m_nodes.find(id);
    return (it != m_nodes.end()) ? it->second.get() : nullptr;
}

void ProjectManager::setNodePosition(const ds::Uuid& id, double x, double y) {
    m_nodePositions[id] = Point2D{x, y};
    setDirty(true);
}

Point2D ProjectManager::getNodePosition(const ds::Uuid& id) const {
    const auto it = m_nodePositions.find(id);
    return (it != m_nodePositions.end()) ? it->second : Point2D{0.0, 0.0};
}

ds::Uuid ProjectManager::getMasterNodeId() const {
    for (const auto& [id, node] : m_nodes) {
        if (node && node->type == "MasterOutput") return id;
    }
    return {};
}

ds::Uuid ProjectManager::ensureMasterNode() {
    const ds::Uuid existing = getMasterNodeId();
    if (!existing.isNull()) return existing;

    auto master = std::make_unique<MasterOutputNode>();
    const ds::Uuid id = master->id;
    m_nodes[id] = std::move(master);
    m_nodePositions[id] = Point2D{740.0, 180.0};
    if (!m_signalsBlocked) onNodeAdded.emit(id);
    return id;
}

std::unique_ptr<Node> ProjectManager::removeNode(const ds::Uuid& id) {
    const auto it = m_nodes.find(id);
    if (it == m_nodes.end() || !it->second || !it->second->deletable) return nullptr;

    if (it->second->type == "Subgraph") {
        std::vector<ds::Uuid> children;
        for (const auto& [nid, nptr] : m_nodes) {
            if (nptr && nptr->parentGroupId == id && nid != id) {
                children.push_back(nid);
            }
        }
        for (const ds::Uuid& cid : children) {
            removeNode(cid);
        }
    }

    const auto itNow = m_nodes.find(id);
    if (itNow == m_nodes.end()) return nullptr;
    std::unique_ptr<Node> extractedNode = std::move(itNow->second);
    m_nodes.erase(itNow);
    m_nodePositions.erase(id);

    auto connIt = m_connections.begin();
    while (connIt != m_connections.end()) {
        if (connIt->sourceId == id || connIt->targetId == id) {
            const Connection removed = *connIt;
            connIt = m_connections.erase(connIt);
            if (!m_signalsBlocked) onConnectionRemoved.emit(removed);
        } else {
            ++connIt;
        }
    }

    // Clean references in masterEffects, channel insertEffects, outputBusId, and UI bindings
    if (m_audioState) {
        auto masterFx = m_audioState->getMasterEffects();
        if (std::erase(masterFx, id) > 0) {
            m_audioState->setMasterEffects(masterFx);
        }
    }

    for (const auto& [otherId, otherNode] : m_nodes) {
        if (!otherNode) continue;
        bool modInsert = false;
        bool modBus = false;
        if (otherNode->type == "SampleGroup") {
            auto* sg = static_cast<SampleGroup*>(otherNode.get());
            if (std::erase(sg->insertEffects, id) > 0) modInsert = true;
            if (sg->outputBusId == id) {
                sg->outputBusId = {};
                modBus = true;
            }
        } else if (otherNode->type == "Bus") {
            auto* bus = static_cast<BusNode*>(otherNode.get());
            if (std::erase(bus->insertEffects, id) > 0) modInsert = true;
            if (bus->outputBusId == id) {
                bus->outputBusId = {};
                modBus = true;
            }
        }
        if (!m_signalsBlocked) {
            if (modInsert) onNodeModified.emit(otherId, "insertEffects");
            if (modBus) onNodeModified.emit(otherId, "outputBusId");
        }
    }

    for (const auto& [cid, comp] : m_uiComponents) {
        if (!comp) continue;
        bool modified = false;
        comp->forEachBinding([&](UiBinding& b) {
            if (b.targetNodeId == id) {
                b.targetNodeId = {};
                modified = true;
            }
        });
        if (modified && !m_signalsBlocked) {
            onUiComponentModified.emit(cid, "bindings");
        }
    }

    setDirty(true);
    if (!m_signalsBlocked) onNodeRemoved.emit(id);
    return extractedNode;
}

void ProjectManager::setUiComponentModified(const ds::Uuid& id, const std::string& propertyName) {
    setDirty(true);
    if (!m_signalsBlocked) onUiComponentModified.emit(id, propertyName);
}

void ProjectManager::addUiComponent(std::unique_ptr<UiComponent> comp) {
    if (!comp) return;
    const ds::Uuid id = comp->id;
    m_uiComponents[id] = std::move(comp);
    setDirty(true);
    if (!m_signalsBlocked) onUiComponentAdded.emit(id);
}

UiComponent* ProjectManager::getUiComponent(const ds::Uuid& id) const {
    const auto it = m_uiComponents.find(id);
    return (it != m_uiComponents.end()) ? it->second.get() : nullptr;
}

std::unique_ptr<UiComponent> ProjectManager::removeUiComponent(const ds::Uuid& id) {
    const auto it = m_uiComponents.find(id);
    if (it == m_uiComponents.end()) return nullptr;

    std::unique_ptr<UiComponent> extracted = std::move(it->second);
    m_uiComponents.erase(it);
    setDirty(true);
    if (!m_signalsBlocked) onUiComponentRemoved.emit(id);
    return extracted;
}

void ProjectManager::addConnection(const Connection& conn) {
    if (canConnect(conn)) {
        m_connections.push_back(conn);
        setDirty(true);
        if (!m_signalsBlocked) onConnectionAdded.emit(conn);
    }
}

void ProjectManager::removeConnection(const Connection& conn) {
    const auto it = std::find(m_connections.begin(), m_connections.end(), conn);
    if (it != m_connections.end()) {
        m_connections.erase(it);
        setDirty(true);
        if (!m_signalsBlocked) onConnectionRemoved.emit(conn);
    }
}

bool ProjectManager::updateConnectionParams(const Connection& conn, const ModConnectionParams& params) {
    const auto it = std::find(m_connections.begin(), m_connections.end(), conn);
    if (it == m_connections.end()) return false;
    it->params = params;
    setDirty(true);
    if (!m_signalsBlocked) onConnectionModified.emit(*it);
    return true;
}

std::vector<Connection> ProjectManager::getConnectionsForNode(const ds::Uuid& id) const {
    std::vector<Connection> conns;
    for (const auto& c : m_connections) {
        if (c.sourceId == id || c.targetId == id) {
            conns.push_back(c);
        }
    }
    return conns;
}

ds::Uuid ProjectManager::getOutputBus(const ds::Uuid& channelId) const {
    Node* n = getNode(channelId);
    if (!n) return {};
    if (n->type == "SampleGroup") return static_cast<SampleGroup*>(n)->outputBusId;
    if (n->type == "Bus") return static_cast<BusNode*>(n)->outputBusId;
    return {};
}

bool ProjectManager::canRouteToBus(const ds::Uuid& channelId, const ds::Uuid& busId) const {
    Node* channel = getNode(channelId);
    if (!channel) return false;
    if (channel->type != "SampleGroup" && channel->type != "Bus") return false;

    if (busId.isNull()) return true;

    Node* bus = getNode(busId);
    if (!bus || bus->type != "Bus") return false;
    if (busId == channelId) return false;

    std::unordered_set<ds::Uuid> visited;
    ds::Uuid cursor = busId;
    while (!cursor.isNull()) {
        if (cursor == channelId) return false;
        if (visited.contains(cursor)) return false;
        visited.insert(cursor);
        cursor = getOutputBus(cursor);
    }
    return true;
}

bool ProjectManager::canConnect(const Connection& conn) const {
    if (conn.sourceId == conn.targetId) return false;

    Node* src = getNode(conn.sourceId);
    Node* tgt = getNode(conn.targetId);
    if (!src || !tgt) return false;

    PortDefinition srcDef{}, tgtDef{};
    bool srcFound = false, tgtFound = false;
    for (const auto& p : src->getPorts()) {
        if (p.name == conn.sourcePort && p.direction == PortDefinition::Output) {
            srcDef = p;
            srcFound = true;
            break;
        }
    }
    for (const auto& p : tgt->getPorts()) {
        if (p.name == conn.targetPort && p.direction == PortDefinition::Input) {
            tgtDef = p;
            tgtFound = true;
            break;
        }
    }

    if (!srcFound || !tgtFound || srcDef.type != tgtDef.type) return false;
    if (std::find(m_connections.begin(), m_connections.end(), conn) != m_connections.end()) return false;

    // Enforce single-input constraint when target port does not allow multi-input
    if (!tgtDef.allowMultiInput) {
        for (const auto& existing : m_connections) {
            if (existing.targetId == conn.targetId && existing.targetPort == conn.targetPort) {
                return false;
            }
        }
    }

    // Scope check: must share parentGroupId unless crossing a Subgraph internal boundary port
    const bool srcIsInner = (src->type == "Subgraph") && SubgraphNode::isInnerBoundaryPort(conn.sourcePort);
    const bool tgtIsInner = (tgt->type == "Subgraph") && SubgraphNode::isInnerBoundaryPort(conn.targetPort);
    if (srcIsInner && tgtIsInner) return false;
    if (srcIsInner) {
        if (tgt->parentGroupId != src->id) return false;
    } else if (tgtIsInner) {
        if (src->parentGroupId != tgt->id) return false;
    } else {
        if (src->parentGroupId != tgt->parentGroupId) return false;
    }

    auto edgeSrcPhase = [&](const Connection& c) -> int {
        const Node* s = getNode(c.sourceId);
        return (s && s->type == "Subgraph" && SubgraphNode::isInnerBoundaryPort(c.sourcePort)) ? 1 : 0;
    };
    auto edgeDstPhase = [&](const Connection& c) -> int {
        const Node* t = getNode(c.targetId);
        return (t && t->type == "Subgraph" && !SubgraphNode::isInnerBoundaryPort(c.targetPort)) ? 1 : 0;
    };

    const int candSrcPhase = edgeSrcPhase(conn);
    const int candDstPhase = edgeDstPhase(conn);

    std::unordered_set<std::string> seen;
    std::function<bool(const ds::Uuid&, int)> hasCycle = [&](const ds::Uuid& curId, int curPhase) {
        if (curId == conn.sourceId && curPhase == candSrcPhase) return true;
        const std::string key = curId.toString(false) + ":" + std::to_string(curPhase);
        if (!seen.insert(key).second) return false;
        for (const auto& c : m_connections) {
            if (c.sourceId == curId && edgeSrcPhase(c) == curPhase) {
                if (hasCycle(c.targetId, edgeDstPhase(c))) return true;
            }
        }
        return false;
    };
    if (hasCycle(conn.targetId, candDstPhase)) return false;

    return true;
}

bool ProjectManager::loadProject(const std::string& projectData, int id) {
    clearProject();

    if (projectData.empty()) {
        auto sg = std::make_unique<SampleGroup>();
        sg->name = "Group 1";
        sg->id = ds::Uuid::createUuid();
        const ds::Uuid sgId = sg->id;
        m_nodes[sgId] = std::move(sg);
        m_nodePositions[sgId] = Point2D{140.0, 180.0};
        const ds::Uuid masterId = ensureMasterNode();
        m_nodePositions[masterId] = Point2D{740.0, 180.0};
        m_connections.push_back(Connection{sgId, "audio_out", masterId, "audio_in", {}});
        m_currentProjectId = id;
        setDirty(false);
        if (!m_signalsBlocked) {
            onProjectLoaded.emit();
            onProjectDirtyChanged.emit(m_isDirty);
        }
        return true;
    }

    if (ProjectSerializer::loadProject(this, projectData)) {
        m_currentProjectId = id;
        if (!m_signalsBlocked) {
            onProjectLoaded.emit();
            onProjectDirtyChanged.emit(m_isDirty);
        }
        return true;
    }
    return false;
}

bool ProjectManager::saveProject() {
    if (m_currentProjectId == -1) return false;

    const std::string projectData = ProjectSerializer::saveProject(this);

    setDirty(false);
    if (!m_signalsBlocked) {
        onProjectSaved.emit();
        onProjectSavedWithData.emit(m_currentProjectId, projectData);
    }
    return true;
}

void ProjectManager::reorderEffect(const ds::Uuid& srcFxId, const ds::Uuid& srcChId,
                                   const ds::Uuid& tgtFxId, const ds::Uuid& tgtChId) {
    if (srcFxId.isNull()) return;

    auto getEffectsList = [this](const ds::Uuid& chId, std::vector<ds::Uuid>& listOut) -> bool {
        if (chId.isNull()) {
            listOut = m_audioState->getMasterEffects();
            return true;
        }
        Node* n = getNode(chId);
        if (n && n->type == "SampleGroup") {
            listOut = static_cast<SampleGroup*>(n)->insertEffects;
            return true;
        }
        if (n && n->type == "Bus") {
            listOut = static_cast<BusNode*>(n)->insertEffects;
            return true;
        }
        return false;
    };

    auto setEffectsList = [this](const ds::Uuid& chId, const std::vector<ds::Uuid>& listIn) {
        if (chId.isNull()) {
            m_audioState->setMasterEffects(listIn);
        } else if (Node* n = getNode(chId)) {
            if (n->type == "SampleGroup") static_cast<SampleGroup*>(n)->insertEffects = listIn;
            else if (n->type == "Bus") static_cast<BusNode*>(n)->insertEffects = listIn;
        }
    };

    std::vector<ds::Uuid> srcList, tgtList;
    if (!getEffectsList(srcChId, srcList)) return;

    const auto srcIt = std::find(srcList.begin(), srcList.end(), srcFxId);
    if (srcIt == srcList.end()) return;
    srcList.erase(srcIt);

    if (srcChId == tgtChId) {
        tgtList = srcList;
    } else if (!getEffectsList(tgtChId, tgtList)) {
        return;
    }

    if (tgtFxId.isNull()) {
        tgtList.push_back(srcFxId);
    } else {
        const auto tgtIt = std::find(tgtList.begin(), tgtList.end(), tgtFxId);
        if (tgtIt == tgtList.end()) tgtList.push_back(srcFxId);
        else tgtList.insert(tgtIt, srcFxId);
    }

    if (srcChId != tgtChId) setEffectsList(srcChId, srcList);
    setEffectsList(tgtChId, tgtList);

    setDirty(true);
    if (!m_signalsBlocked) {
        if (!srcChId.isNull()) onNodeModified.emit(srcChId, "insertEffects");
        if (!tgtChId.isNull() && srcChId != tgtChId) onNodeModified.emit(tgtChId, "insertEffects");
        if (srcChId.isNull() || tgtChId.isNull()) onNodeModified.emit(ds::Uuid{}, "masterEffects");
    }
}
