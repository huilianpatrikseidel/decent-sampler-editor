#include "RemoveNodeCommand.h"

#include <algorithm>

RemoveNodeCommand::RemoveNodeCommand(ProjectManager* pm, const ds::Uuid& nodeId)
    : ds::UndoCommand("Remove Node"), m_pm(pm), m_nodeId(nodeId) {}

void RemoveNodeCommand::undo() {
    if (m_savedNode) {
        m_pm->addNode(std::move(m_savedNode));
        m_pm->setNodePosition(m_nodeId, m_savedPos.x, m_savedPos.y);
        for (const auto& conn : m_orphanedConnections) {
            m_pm->addConnection(conn);
        }
        if (m_hadMasterEffect && m_pm->getAudioState()) {
            m_pm->getAudioState()->setMasterEffects(m_savedMasterEffects);
        }
        for (const auto& owner : m_savedInsertOwners) {
            if (Node* n = m_pm->getNode(owner.ownerId)) {
                if (n->type == "SampleGroup") {
                    static_cast<SampleGroup*>(n)->insertEffects = owner.insertEffects;
                    m_pm->setNodeModified(owner.ownerId, "insertEffects");
                } else if (n->type == "Bus") {
                    static_cast<BusNode*>(n)->insertEffects = owner.insertEffects;
                    m_pm->setNodeModified(owner.ownerId, "insertEffects");
                }
            }
        }
        for (const auto& refId : m_savedOutputBusReferrers) {
            if (Node* n = m_pm->getNode(refId)) {
                if (n->type == "SampleGroup") {
                    static_cast<SampleGroup*>(n)->outputBusId = m_nodeId;
                    m_pm->setNodeModified(refId, "outputBusId");
                } else if (n->type == "Bus") {
                    static_cast<BusNode*>(n)->outputBusId = m_nodeId;
                    m_pm->setNodeModified(refId, "outputBusId");
                }
            }
        }
        for (const auto& cid : m_savedUiTargetComponents) {
            if (UiComponent* c = m_pm->getUiComponent(cid)) {
                c->forEachBinding([&](UiBinding& b) {
                    if (b.targetNodeId.isNull()) {
                        b.targetNodeId = m_nodeId;
                    }
                });
                m_pm->setUiComponentModified(cid, "bindings");
            }
        }
    }
}

void RemoveNodeCommand::redo() {
    m_savedPos = m_pm->getNodePosition(m_nodeId);
    m_orphanedConnections = m_pm->getConnectionsForNode(m_nodeId);

    m_savedMasterEffects.clear();
    m_hadMasterEffect = false;
    m_savedInsertOwners.clear();
    m_savedOutputBusReferrers.clear();
    m_savedUiTargetComponents.clear();

    if (m_pm->getAudioState()) {
        const auto& mfx = m_pm->getAudioState()->getMasterEffects();
        if (std::find(mfx.begin(), mfx.end(), m_nodeId) != mfx.end()) {
            m_savedMasterEffects = mfx;
            m_hadMasterEffect = true;
        }
    }

    for (const auto& [otherId, otherNode] : m_pm->getAllNodes()) {
        if (!otherNode || otherId == m_nodeId) continue;
        if (otherNode->type == "SampleGroup") {
            const auto* sg = static_cast<const SampleGroup*>(otherNode.get());
            if (std::find(sg->insertEffects.begin(), sg->insertEffects.end(), m_nodeId) != sg->insertEffects.end()) {
                m_savedInsertOwners.push_back({otherId, sg->insertEffects});
            }
            if (sg->outputBusId == m_nodeId) {
                m_savedOutputBusReferrers.push_back(otherId);
            }
        } else if (otherNode->type == "Bus") {
            const auto* bus = static_cast<const BusNode*>(otherNode.get());
            if (std::find(bus->insertEffects.begin(), bus->insertEffects.end(), m_nodeId) != bus->insertEffects.end()) {
                m_savedInsertOwners.push_back({otherId, bus->insertEffects});
            }
            if (bus->outputBusId == m_nodeId) {
                m_savedOutputBusReferrers.push_back(otherId);
            }
        }
    }

    for (const auto& [cid, comp] : m_pm->getAllUiComponents()) {
        if (!comp) continue;
        bool hasTarget = false;
        comp->forEachBinding([&](const UiBinding& b) {
            if (b.targetNodeId == m_nodeId) hasTarget = true;
        });
        if (hasTarget) m_savedUiTargetComponents.push_back(cid);
    }

    m_savedNode = m_pm->removeNode(m_nodeId);
}
