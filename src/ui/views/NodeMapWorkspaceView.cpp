#include "ui/views/NodeMapWorkspaceView.h"

#include <algorithm>
#include <queue>
#include <sstream>
#include <unordered_set>

#include "commands/AddNodeCommand.h"
#include "commands/ConnectionCommands.h"
#include "commands/ModifyPropertyCommand.h"
#include "commands/MoveNodeCommand.h"
#include "commands/RemoveNodeCommand.h"
#include "common/I18n.h"
#include "common/Utf8.h"
#include "core/GraphCompiler.h"
#include "core/factories/NodeFactory.h"

namespace ds::ui {

namespace {

constexpr uint64_t kVirtualSubInputFastId  = 0xFFFFFFFFFFFFFF01ULL;
constexpr uint64_t kVirtualSubOutputFastId = 0xFFFFFFFFFFFFFF02ULL;

struct NodePaletteItem {
    std::string label;
    std::string type;
    std::string subKind;
};

const std::vector<NodePaletteItem> kNodePalette = {
    {"Group: Sample / Synth", "SampleGroup", ""},
    {"Bus (Stereo Mix)", "Bus", ""},
    {"Aux Output (1..8)", "AuxOutput", ""},
    {"Subgraph: Synth Rack", "Subgraph", "SynthRack"},
    {"Subgraph: Multi-Band EQ", "Subgraph", "MultiBandEq"},
    {"Subgraph: FX Rack", "Subgraph", "FxRack"},
    {"Subgraph: Generic", "Subgraph", "Generic"},
    {"FX: Compressor (DS 1.43)", "Compressor", ""},
    {"FX: Equalizer", "Equalizer", ""},
    {"FX: Reverb", "Reverb", ""},
    {"FX: Delay", "Delay", ""},
    {"FX: Filter", "Filter", ""},
    {"FX: Chorus", "Chorus", ""},
    {"FX: Gain", "Gain", ""},
    {"FX: Phaser", "Phaser", ""},
    {"FX: Pitch Shifter", "PitchShifter", ""},
    {"FX: Wave Folder", "WaveFolder", ""},
    {"FX: Wave Shaper", "WaveShaper", ""},
    {"FX: Stereo Simulator", "StereoSimulator", ""},
    {"FX: Bit Crusher", "BitCrusher", ""},
    {"Mod: LFO", "Lfo", ""},
    {"Mod: Envelope", "EnvelopeMod", ""},
    {"Mod: MIDI CC / Vel", "MidiMod", ""},
    {"Mod: Macro", "Macro", ""},
    {"Routing: Tag Rule", "TagRule", ""},
    {"Routing: Note Sequence", "NoteSequence", ""},
};

bool isFxType(const std::string& t) {
    return t == "Delay" || t == "Reverb" || t == "Filter" || t == "Chorus" ||
           t == "Compressor" || t == "Gain" || t == "Phaser" || t == "PitchShifter" ||
           t == "WaveFolder" || t == "WaveShaper" || t == "StereoSimulator" ||
           t == "BitCrusher" || t == "Equalizer";
}

uint32_t categoryIndexForNode(const Node& n) {
    if (n.type == "SampleGroup") return 0;
    if (n.type == "Bus") return 1;
    if (n.type == "Subgraph" || n.type == "Equalizer") return 3;
    if (n.type == "MasterOutput" || n.type == "AuxOutput") return 4;
    if (n.type == "Lfo" || n.type == "EnvelopeMod" || n.type == "MidiMod" ||
        n.type == "Macro" || n.type == "TagRule" || n.type == "NoteSequence") return 5;
    return 2;
}

std::string iconForNode(const Node& n) {
    if (n.type == "SampleGroup") {
        const auto& sg = static_cast<const SampleGroup&>(n);
        return sg.isOscillator ? "node_synth" : "node_sample";
    }
    if (n.type == "Subgraph") return "node_group";
    if (n.type == "Bus") return "node_bus";
    if (n.type == "MasterOutput") return "node_master";
    if (n.type == "AuxOutput") return "node_aux";
    if (n.type == "Equalizer") return "node_eq";
    if (n.type == "Lfo") return "node_lfo";
    if (n.type == "EnvelopeMod") return "node_env";
    if (n.type == "MidiMod") return "node_midi";
    if (n.type == "Macro") return "node_macro";
    if (n.type == "TagRule") return "node_tag";
    if (n.type == "NoteSequence") return "node_sequence";
    return "node_fx";
}

guik::GraphPortKind toGuikPortKind(PortDefinition::Type t) {
    switch (t) {
        case PortDefinition::Audio:   return guik::GraphPortKind::Audio;
        case PortDefinition::Midi:    return guik::GraphPortKind::Midi;
        case PortDefinition::Control: return guik::GraphPortKind::Control;
    }
    return guik::GraphPortKind::Audio;
}

std::string formatPortLabel(const std::string& name) {
    if (name == "audio_in" || name == SubgraphNode::kInnerAudioInPort) return "Audio In";
    if (name == "audio_out" || name == SubgraphNode::kInnerAudioOutPort) return "Audio Out";
    if (name == "send_out") return "Send";
    if (name == "midi_in" || name == SubgraphNode::kInnerMidiInPort) return "MIDI In";
    if (name == "midi_out") return "MIDI Out";
    if (name == "mod_in" || name == SubgraphNode::kInnerModInPort) return "Mod In";
    if (name == "mod_out") return "Mod Out";
    if (name == "tag_out") return "Tag Out";
    return name;
}

std::string summarizeNode(const Node& n, const ProjectManager* pm) {
    if (n.type == "SampleGroup") {
        const auto& sg = static_cast<const SampleGroup&>(n);
        if (sg.isOscillator) return "Osc: " + sg.oscParams.waveform;
        return std::to_string(sg.zones.size()) + " zone(s)";
    }
    if (n.type == "Bus") {
        const auto& b = static_cast<const BusNode&>(n);
        return ds::formatNumberCompact(b.volume, 1) + " dB";
    }
    if (n.type == "MasterOutput") {
        const auto& m = static_cast<const MasterOutputNode&>(n);
        return "Main " + ds::formatNumberCompact(m.masterVolume, 1) + " dB";
    }
    if (n.type == "AuxOutput") {
        const auto& a = static_cast<const AuxOutputNode&>(n);
        return "AUX_STEREO_" + std::to_string(a.outputIndex);
    }
    if (n.type == "Compressor") {
        const auto& c = static_cast<const CompressorNode&>(n);
        return ds::formatNumberCompact(c.threshold, 1) + "dB " + ds::formatNumberCompact(c.ratio, 1) + ":1";
    }
    if (n.type == "Subgraph" && pm) {
        int count = 0;
        for (const auto& [cid, cn] : pm->getAllNodes()) {
            (void)cid;
            if (cn && cn->parentGroupId == n.id) ++count;
        }
        return subgraphKindToString(static_cast<const SubgraphNode&>(n).kind) + " (" + std::to_string(count) + " nodes · Dbl-click)";
    }
    if (n.type == "Lfo") {
        const auto& l = static_cast<const LfoNode&>(n);
        return l.shape + " " + ds::formatNumberCompact(l.frequency, 2) + " Hz";
    }
    return {};
}

std::string formatEdgeLabel(const ProjectManager* pm, const Connection& c) {
    const Node* src = pm ? pm->getNode(c.sourceId) : nullptr;
    if (!src) return {};
    for (const auto& p : src->getPorts()) {
        if (p.name == c.sourcePort) {
            if (p.type == PortDefinition::Control) {
                return c.params.targetParam + " " + ds::formatNumberCompact(c.params.modAmount, 2);
            }
            if (p.type == PortDefinition::Audio && std::abs(c.params.sendGain - 1.0) > 1e-3) {
                return "x" + ds::formatNumberCompact(c.params.sendGain, 2);
            }
            break;
        }
    }
    return {};
}

} // namespace

NodeMapWorkspaceView::NodeMapWorkspaceView(guik::ApplicationContext& app,
                                           guik::Widget* parent,
                                           ApplicationController& ctrl,
                                           SelectionState& selection,
                                           std::function<void(const ds::Uuid&)> onEditEffectRequested)
    : m_app(app),
      m_ctrl(ctrl),
      m_selection(selection),
      m_onEditEffectRequested(std::move(onEditEffectRequested)) {
    m_root = parent->emplaceChild<guik::Container>(&m_app);
    m_root->style().direction = guik::FlexDirection::Column;
    m_root->style().flex_grow = 1.0f;
    m_root->setGap(guik::SpacingToken::Xs);

    auto* toolbar = m_root->emplaceChild<guik::Toolbar>(&m_app);
    toolbar->setPadding(guik::SpacingToken::Xs, guik::SpacingToken::Sm);
    toolbar->setGap(guik::SpacingToken::Xs);

    m_rootCrumbBtn = toolbar->emplaceChild<guik::Button>("Root", guik::ButtonVariant::Ghost, &m_app);
    m_rootCrumbBtn->setLeadingIcon("node_master");
    m_rootCrumbBtn->onClick.connect([this]() { exitToRoot(); });

    m_crumbSepLabel = toolbar->emplaceChild<guik::Label>(">", &m_app);
    m_crumbSepLabel->setVisible(false);

    m_subCrumbBtn = toolbar->emplaceChild<guik::Button>("Subgraph", guik::ButtonVariant::Secondary, &m_app);
    m_subCrumbBtn->setLeadingIcon("node_group");
    m_subCrumbBtn->setVisible(false);

    m_catCombo = toolbar->emplaceChild<guik::DropdownList>(&m_app);
    m_catCombo->style().width = 128.0f;
    m_catCombo->setOptions({"All Nodes", "Groups & Buses", "Effects", "Modulators", "Subgraphs"});
    m_catCombo->setSelectedIndex(0, false);
    m_catCombo->onSelectionChanged.connect([this](size_t, std::string_view) { rebuildAddPaletteOptions(); });

    m_addCombo = toolbar->emplaceChild<guik::DropdownList>(&m_app);
    m_addCombo->style().width = 185.0f;
    rebuildAddPaletteOptions();

    m_addBtn = toolbar->emplaceChild<guik::Button>("Add", guik::ButtonVariant::Primary, &m_app);
    m_addBtn->setLeadingIcon("plus");
    m_addBtn->onClick.connect([this]() {
        const size_t idx = m_addCombo ? m_addCombo->selectedIndex() : 0;
        const size_t palIdx = (idx < m_filteredPaletteIndices.size()) ? m_filteredPaletteIndices[idx] : 0;
        addNodeByOptionIndex(palIdx);
    });

    m_groupBtn = toolbar->emplaceChild<guik::Button>("Group", guik::ButtonVariant::Secondary, &m_app);
    m_groupBtn->setLeadingIcon("node_group");
    m_groupBtn->onClick.connect([this]() { groupSelectedNodes(); });

    m_layoutBtn = toolbar->emplaceChild<guik::Button>("Layout", guik::ButtonVariant::Outline, &m_app);
    m_layoutBtn->setLeadingIcon("auto_layout");
    m_layoutBtn->onClick.connect([this]() { autoLayoutScope(); });

    m_fitBtn = toolbar->emplaceChild<guik::Button>("Fit", guik::ButtonVariant::Outline, &m_app);
    m_fitBtn->setLeadingIcon("fit_view");
    m_fitBtn->onClick.connect([this]() { if (m_canvas) m_canvas->fitToContent(); });

    m_delBtn = toolbar->emplaceChild<guik::Button>("", guik::ButtonVariant::Ghost, &m_app);
    m_delBtn->setIconOnly("trash", ds::tr("UiDesigner", "Delete"));
    m_delBtn->onClick.connect([this]() {
        if (m_canvas) deleteSelected(m_canvas->selectedNodeId(), m_canvas->selectedEdgeId());
    });

    auto* spacer = toolbar->emplaceChild<guik::Widget>(&m_app);
    spacer->style().flex_grow = 1.0f;

    m_dagBadge = toolbar->emplaceChild<guik::Label>("DAG VALID", &m_app);

    m_canvas = m_root->emplaceChild<guik::NodeGraphCanvas>(&m_app);
    m_canvas->style().flex_grow = 1.0f;

    m_contextMenu = m_root->emplaceChild<guik::ContextualMenu>(&m_app);
    m_contextMenu->setZLayer(600);

    m_canvas->onNodeSelected.connect([this](uint64_t fastId) {
        if (m_syncing) return;
        if (fastId == kVirtualSubInputFastId || fastId == kVirtualSubOutputFastId) {
            if (!m_currentSubgraphId.isNull()) m_selection.selectNode(m_currentSubgraphId, -1);
            return;
        }
        const auto it = m_fastToUuid.find(fastId);
        if (it != m_fastToUuid.end()) {
            m_selection.selectNode(it->second, -1);
        } else if (fastId == 0) {
            m_selection.clearAll();
        }
    });

    m_canvas->onEdgeSelected.connect([this](uint64_t edgeId) {
        if (m_syncing) return;
        const auto it = m_edgeIdToConn.find(edgeId);
        if (it != m_edgeIdToConn.end()) {
            m_selection.selectConnection(it->second);
        }
    });

    m_canvas->onNodeDoubleClicked.connect([this](uint64_t fastId) {
        if (fastId == kVirtualSubInputFastId || fastId == kVirtualSubOutputFastId) return;
        const auto it = m_fastToUuid.find(fastId);
        if (it == m_fastToUuid.end()) return;
        auto* pm = m_ctrl.getProjectManager();
        Node* node = pm ? pm->getNode(it->second) : nullptr;
        if (!node) return;
        if (node->type == "Subgraph") {
            enterSubgraph(node->id);
        } else if (isFxType(node->type) && m_onEditEffectRequested) {
            m_onEditEffectRequested(node->id);
        }
    });

    m_canvas->onNodeMoveCommitted.connect([this](uint64_t fastId, guik::Vec2F oldPos, guik::Vec2F newPos) {
        if (m_syncing) return;
        if (fastId == kVirtualSubInputFastId || fastId == kVirtualSubOutputFastId) return;
        const auto it = m_fastToUuid.find(fastId);
        if (it == m_fastToUuid.end()) return;
        auto* pm = m_ctrl.getProjectManager();
        pm->getUndoStack()->push(std::make_unique<MoveNodeCommand>(
            pm, it->second,
            Point2D{static_cast<double>(oldPos.x), static_cast<double>(oldPos.y)},
            Point2D{static_cast<double>(newPos.x), static_cast<double>(newPos.y)}));
    });

    m_canvas->onConnectionRequested.connect([this](uint64_t srcFast, std::string srcPort,
                                                   uint64_t dstFast, std::string dstPort) {
        const auto sIt = m_fastToUuid.find(srcFast);
        const auto dIt = m_fastToUuid.find(dstFast);
        if (sIt == m_fastToUuid.end() || dIt == m_fastToUuid.end()) return;
        Connection c{sIt->second, std::move(srcPort), dIt->second, std::move(dstPort), {}};
        auto* pm = m_ctrl.getProjectManager();
        if (pm->canConnect(c)) {
            pm->getUndoStack()->push(std::make_unique<AddConnectionCommand>(pm, c));
        }
    });

    m_canvas->onDeleteRequested.connect([this](uint64_t nodeFastId, uint64_t edgeId) {
        deleteSelected(nodeFastId, edgeId);
    });

    m_canvas->onContextMenuRequested.connect([this](uint64_t hitFastId, guik::Vec2F worldPos) {
        openContextMenuAt(hitFastId, worldPos);
    });

    auto* pm = m_ctrl.getProjectManager();
    m_connections.push_back(ds::connectScoped(pm->onProjectLoaded, [this]() {
        m_currentSubgraphId = {};
        scheduleRefresh();
    }));
    m_connections.push_back(ds::connectScoped(pm->onNodeAdded, [this](const ds::Uuid&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onNodeRemoved, [this](const ds::Uuid& id) {
        if (m_currentSubgraphId == id) m_currentSubgraphId = {};
        scheduleRefresh();
    }));
    m_connections.push_back(ds::connectScoped(pm->onNodeModified, [this](const ds::Uuid&, const std::string&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onConnectionAdded, [this](const Connection&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onConnectionRemoved, [this](const Connection&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onConnectionModified, [this](const Connection&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(m_selection.onSelectionChanged, [this]() { scheduleRefresh(); }));

    refresh();
}

NodeMapWorkspaceView::~NodeMapWorkspaceView() {
    if (m_alive) m_alive->store(false, std::memory_order_release);
}

void NodeMapWorkspaceView::enterSubgraph(const ds::Uuid& subgraphId) {
    auto* pm = m_ctrl.getProjectManager();
    Node* n = pm ? pm->getNode(subgraphId) : nullptr;
    if (!n || n->type != "Subgraph") return;
    m_currentSubgraphId = subgraphId;
    m_selection.selectNode(subgraphId, -1);
    refresh();
    if (m_canvas) m_canvas->fitToContent();
}

void NodeMapWorkspaceView::exitToRoot() {
    if (m_currentSubgraphId.isNull()) return;
    m_currentSubgraphId = {};
    refresh();
    if (m_canvas) m_canvas->fitToContent();
}

void NodeMapWorkspaceView::refreshLocalization() {
    if (m_delBtn) m_delBtn->setTooltipText(ds::tr("UiDesigner", "Delete"));
}

void NodeMapWorkspaceView::scheduleRefresh() {
    if (m_refreshScheduled) return;
    m_refreshScheduled = true;
    auto alive = m_alive;
    m_app.post([this, alive]() {
        if (!alive->load(std::memory_order_acquire)) return;
        m_refreshScheduled = false;
        refresh();
    });
}

void NodeMapWorkspaceView::rebuildAddPaletteOptions() {
    if (!m_addCombo) return;
    const size_t cat = m_catCombo ? m_catCombo->selectedIndex() : 0;
    m_filteredPaletteIndices.clear();
    std::vector<std::string> labels;
    for (size_t i = 0; i < kNodePalette.size(); ++i) {
        const auto& item = kNodePalette[i];
        bool match = (cat == 0);
        if (cat == 1) {
            match = (item.type == "SampleGroup" || item.type == "Bus" || item.type == "AuxOutput" || item.type == "TagRule");
        } else if (cat == 2) {
            match = isFxType(item.type);
        } else if (cat == 3) {
            match = (item.type == "Lfo" || item.type == "EnvelopeMod" || item.type == "MidiMod" ||
                     item.type == "Macro" || item.type == "NoteSequence");
        } else if (cat == 4) {
            match = (item.type == "Subgraph");
        }
        if (match) {
            m_filteredPaletteIndices.push_back(i);
            labels.push_back(item.label);
        }
    }
    m_addCombo->setOptions(labels);
    if (!labels.empty()) m_addCombo->setSelectedIndex(0, false);
}

void NodeMapWorkspaceView::addNodeByOptionIndex(size_t idx, guik::Vec2F worldPos, bool usePos) {
    if (idx >= kNodePalette.size()) return;
    const auto& item = kNodePalette[idx];
    addNodeByType(item.type, item.subKind, worldPos, usePos);
}

void NodeMapWorkspaceView::addNodeByType(const std::string& typeName, const std::string& subKind,
                                         guik::Vec2F worldPos, bool usePos) {
    std::unique_ptr<Node> node = NodeFactory::createByType(typeName);
    if (!node) return;

    auto* pm = m_ctrl.getProjectManager();
    const size_t count = pm->getAllNodes().size();
    node->parentGroupId = m_currentSubgraphId;

    if (typeName == "Subgraph") {
        auto* sg = static_cast<SubgraphNode*>(node.get());
        sg->kind = subgraphKindFromString(subKind.empty() ? "Generic" : subKind);
        sg->name = subgraphKindToString(sg->kind) + " " + std::to_string(count + 1);
        sg->accentTag = ds::toUpperAscii(subgraphKindToString(sg->kind));
    } else if (typeName == "AuxOutput") {
        auto* aux = static_cast<AuxOutputNode*>(node.get());
        int nextIdx = 1;
        for (const auto& [nid, nptr] : pm->getAllNodes()) {
            (void)nid;
            if (nptr && nptr->type == "AuxOutput") ++nextIdx;
        }
        aux->outputIndex = std::clamp(nextIdx, 1, 8);
        aux->name = "Aux Out " + std::to_string(aux->outputIndex);
    } else {
        node->name = typeName + " " + std::to_string(count + 1);
    }

    const ds::Uuid id = node->id;
    const Point2D pos = usePos
        ? Point2D{static_cast<double>(worldPos.x), static_cast<double>(worldPos.y)}
        : Point2D{160.0 + static_cast<double>((count % 4) * 230), 80.0 + static_cast<double>((count / 4) * 145)};

    pm->getUndoStack()->push(std::make_unique<AddNodeCommand>(pm, std::move(node), pos));
    m_selection.selectNode(id, -1);
}

void NodeMapWorkspaceView::groupSelectedNodes() {
    if (!m_canvas) return;
    auto* pm = m_ctrl.getProjectManager();
    const auto fastIds = m_canvas->selectedNodeIds();
    std::vector<ds::Uuid> targetIds;
    double sumX = 0.0, sumY = 0.0;

    for (uint64_t fid : fastIds) {
        if (fid == kVirtualSubInputFastId || fid == kVirtualSubOutputFastId) continue;
        const auto it = m_fastToUuid.find(fid);
        if (it == m_fastToUuid.end()) continue;
        Node* n = pm->getNode(it->second);
        if (!n || !n->deletable || n->parentGroupId != m_currentSubgraphId) continue;
        const Point2D p = pm->getNodePosition(n->id);
        sumX += p.x;
        sumY += p.y;
        targetIds.push_back(n->id);
    }
    if (targetIds.empty()) {
        if (m_dagBadge) {
            m_dagBadge->setText("Select >= 1 node to Group");
            m_dagBadge->setColor(m_app.tokens().color.status.warning);
        }
        return;
    }

    auto sub = std::make_unique<SubgraphNode>();
    sub->name = "Group Subgraph";
    sub->kind = SubgraphKind::Generic;
    sub->parentGroupId = m_currentSubgraphId;
    const ds::Uuid subId = sub->id;
    const Point2D centerPos{sumX / static_cast<double>(targetIds.size()),
                            sumY / static_cast<double>(targetIds.size())};

    pm->getUndoStack()->push(std::make_unique<AddNodeCommand>(pm, std::move(sub), centerPos));
    for (const ds::Uuid& cid : targetIds) {
        Node* cn = pm->getNode(cid);
        if (!cn) continue;
        pm->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
            pm, cid, "parentGroupId", cn->parentGroupId.toString(false), subId.toString(false)));
    }
    m_selection.selectNode(subId, -1);
}

std::pair<double, double> NodeMapWorkspaceView::estimateNodeBoxSize(const Node& n) {
    size_t inCnt = 0;
    size_t outCnt = 0;
    for (const auto& port : n.getPorts()) {
        if (n.type == "Subgraph" && SubgraphNode::isInnerBoundaryPort(port.name)) continue;
        if (port.direction == PortDefinition::Output) ++outCnt;
        else ++inCnt;
    }
    const size_t maxPorts = std::max<size_t>(1, std::max(inCnt, outCnt));
    const double w = 220.0;
    const double h = 78.0 + static_cast<double>(maxPorts) * 22.0;
    return {w, h};
}

std::unordered_map<ds::Uuid, Point2D> NodeMapWorkspaceView::computeAutoLayoutPositions(
    const ProjectManager* pm, const ds::Uuid& subgraphScopeId) {
    std::unordered_map<ds::Uuid, Point2D> result;
    if (!pm) return result;

    std::vector<ds::Uuid> scopeNodes;
    std::unordered_set<ds::Uuid> scopeSet;
    for (const auto& [id, node] : pm->getAllNodes()) {
        if (node && node->parentGroupId == subgraphScopeId) {
            scopeNodes.push_back(id);
            scopeSet.insert(id);
        }
    }
    if (scopeNodes.empty()) return result;

    // Sort deterministically first
    std::sort(scopeNodes.begin(), scopeNodes.end(), [&](const ds::Uuid& a, const ds::Uuid& b) {
        const Node* na = pm->getNode(a);
        const Node* nb = pm->getNode(b);
        const uint32_t ca = na ? categoryIndexForNode(*na) : 99;
        const uint32_t cb = nb ? categoryIndexForNode(*nb) : 99;
        if (ca != cb) return ca < cb;
        const std::string sA = na ? na->name : "";
        const std::string sB = nb ? nb->name : "";
        if (sA != sB) return sA < sB;
        return a.toString() < b.toString();
    });

    std::unordered_map<ds::Uuid, int> inDeg;
    std::unordered_map<ds::Uuid, std::vector<ds::Uuid>> adj;
    for (const auto& id : scopeNodes) inDeg[id] = 0;
    for (const auto& c : pm->getAllConnections()) {
        if (scopeSet.contains(c.sourceId) && scopeSet.contains(c.targetId) && c.sourceId != c.targetId) {
            adj[c.sourceId].push_back(c.targetId);
            inDeg[c.targetId]++;
        }
    }

    auto minSemanticCol = [&](const Node* n) -> int {
        if (!n) return 0;
        if (n->type == "Lfo" || n->type == "EnvelopeMod" || n->type == "MidiMod" ||
            n->type == "Macro" || n->type == "TagRule" || n->type == "NoteSequence") return 0;
        if (n->type == "SampleGroup") return 0;
        if (n->type == "Bus") return 2;
        if (n->type == "MasterOutput" || n->type == "AuxOutput") return 3;
        return 1;
    };

    std::unordered_map<ds::Uuid, int> depth;
    std::unordered_set<ds::Uuid> visited;
    std::queue<ds::Uuid> q;
    for (const auto& id : scopeNodes) {
        depth[id] = minSemanticCol(pm->getNode(id));
        if (inDeg[id] == 0) {
            q.push(id);
            visited.insert(id);
        }
    }

    while (!q.empty()) {
        const ds::Uuid u = q.front();
        q.pop();
        for (const ds::Uuid& v : adj[u]) {
            depth[v] = std::max(depth[v], depth[u] + 1);
            if (--inDeg[v] == 0 && !visited.contains(v)) {
                visited.insert(v);
                q.push(v);
            }
        }
    }

    // Handle cycles or unvisited disconnected nodes safely so none collide at column 0
    for (const auto& id : scopeNodes) {
        if (!visited.contains(id)) {
            depth[id] = std::max(depth[id], minSemanticCol(pm->getNode(id)));
            for (const ds::Uuid& v : adj[id]) {
                depth[v] = std::max(depth[v], depth[id] + 1);
            }
        }
    }

    int maxCol = 0;
    for (const auto& id : scopeNodes) maxCol = std::max(maxCol, depth[id]);
    for (const auto& id : scopeNodes) {
        const Node* n = pm->getNode(id);
        if (n && (n->type == "MasterOutput" || n->type == "AuxOutput")) {
            depth[id] = std::max(depth[id], maxCol);
        }
    }

    std::unordered_map<int, std::vector<ds::Uuid>> cols;
    int highestCol = 0;
    for (const auto& id : scopeNodes) {
        cols[depth[id]].push_back(id);
        highestCol = std::max(highestCol, depth[id]);
    }

    constexpr double kGapX = 80.0;
    constexpr double kGapY = 44.0;
    double curX = 80.0;
    for (int colIdx = 0; colIdx <= highestCol; ++colIdx) {
        auto it = cols.find(colIdx);
        if (it == cols.end() || it->second.empty()) continue;
        auto& list = it->second;
        std::sort(list.begin(), list.end(), [&](const ds::Uuid& a, const ds::Uuid& b) {
            const Node* na = pm->getNode(a);
            const Node* nb = pm->getNode(b);
            const uint32_t ca = na ? categoryIndexForNode(*na) : 99;
            const uint32_t cb = nb ? categoryIndexForNode(*nb) : 99;
            if (ca != cb) return ca < cb;
            const std::string sA = na ? na->name : "";
            const std::string sB = nb ? nb->name : "";
            if (sA != sB) return sA < sB;
            return a.toString() < b.toString();
        });

        double maxW = 220.0;
        double curY = 80.0;
        for (const ds::Uuid& id : list) {
            const Node* n = pm->getNode(id);
            const auto [nw, nh] = n ? estimateNodeBoxSize(*n) : std::pair<double, double>{220.0, 120.0};
            maxW = std::max(maxW, nw);
            result[id] = {curX, curY};
            curY += nh + kGapY;
        }
        curX += maxW + kGapX;
    }
    return result;
}

void NodeMapWorkspaceView::autoLayoutScope() {
    auto* pm = m_ctrl.getProjectManager();
    if (!pm) return;

    const auto positions = computeAutoLayoutPositions(pm, m_currentSubgraphId);
    if (positions.empty()) return;

    auto* undo = pm->getUndoStack();
    undo->beginMacro("Auto-Layout Graph");
    for (const auto& [id, newP] : positions) {
        const Point2D oldP = pm->getNodePosition(id);
        if (std::abs(oldP.x - newP.x) > 1.0 || std::abs(oldP.y - newP.y) > 1.0) {
            undo->push(std::make_unique<MoveNodeCommand>(pm, id, oldP, newP));
        }
    }
    undo->endMacro();
    refresh();
    if (m_canvas) m_canvas->fitToContent();
}

void NodeMapWorkspaceView::deleteSelected(uint64_t nodeFastId, uint64_t edgeId) {
    auto* pm = m_ctrl.getProjectManager();
    if (edgeId != 0) {
        if (const auto it = m_edgeIdToConn.find(edgeId); it != m_edgeIdToConn.end()) {
            pm->getUndoStack()->push(std::make_unique<RemoveConnectionCommand>(pm, it->second));
            m_selection.clearAll();
            return;
        }
    }
    if (nodeFastId != 0 && nodeFastId != kVirtualSubInputFastId && nodeFastId != kVirtualSubOutputFastId) {
        if (const auto it = m_fastToUuid.find(nodeFastId); it != m_fastToUuid.end()) {
            const Node* n = pm->getNode(it->second);
            if (!n || !n->deletable) return;
            pm->getUndoStack()->push(std::make_unique<RemoveNodeCommand>(pm, it->second));
            m_selection.clearAll();
        }
    }
}

void NodeMapWorkspaceView::openContextMenuAt(uint64_t hitFastId, guik::Vec2F worldPos) {
    if (!m_contextMenu || !m_canvas) return;
    auto* pm = m_ctrl.getProjectManager();
    std::vector<guik::MenuItem> items;

    if (hitFastId != 0 && hitFastId != kVirtualSubInputFastId && hitFastId != kVirtualSubOutputFastId) {
        if (const auto it = m_fastToUuid.find(hitFastId); it != m_fastToUuid.end()) {
            const ds::Uuid nid = it->second;
            Node* n = pm->getNode(nid);
            if (n) {
                if (n->type == "Subgraph") {
                    items.push_back({"enter_sub", "Enter Subgraph", "", "node_group", true, false, false, {},
                                     [this, nid]() { enterSubgraph(nid); }});
                } else if (isFxType(n->type) && m_onEditEffectRequested) {
                    items.push_back({"edit_fx", "Edit Effect Parameters", "", "sliders", true, false, false, {},
                                     [this, nid]() { m_onEditEffectRequested(nid); }});
                }
                const bool prevBypass = n->bypassed;
                items.push_back({"toggle_bypass", prevBypass ? "Enable Node" : "Bypass Node", "", "bypass", true, prevBypass, false, {},
                                 [pm, nid, prevBypass]() {
                                     pm->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                                         pm, nid, "bypassed", prevBypass, !prevBypass));
                                 }});
                if (n->deletable) {
                    items.push_back({"del_node", "Delete Node", "Del", "trash", true, false, false, {},
                                     [this, hitFastId]() { deleteSelected(hitFastId, 0); }});
                }
            }
        }
    } else {
        auto addQuick = [&](const std::string& id, const std::string& label, const std::string& icon,
                            const std::string& type, const std::string& kind = {}) {
            items.push_back({id, label, "", icon, true, false, false, {},
                             [this, type, kind, worldPos]() { addNodeByType(type, kind, worldPos, true); }});
        };
        addQuick("add_group", "Add Sample / Synth Group", "node_sample", "SampleGroup");
        addQuick("add_bus", "Add Bus", "node_bus", "Bus");
        addQuick("add_comp", "Add Compressor (DS 1.43.3)", "node_fx", "Compressor");
        addQuick("add_eq", "Add Equalizer", "node_eq", "Equalizer");
        addQuick("add_rev", "Add Reverb", "node_fx", "Reverb");
        addQuick("add_lfo", "Add LFO Modulator", "node_lfo", "Lfo");
        addQuick("add_sub_synth", "Add Synth Rack Subgraph", "node_group", "Subgraph", "SynthRack");
        addQuick("add_sub_eq", "Add Multi-Band EQ Subgraph", "node_eq", "Subgraph", "MultiBandEq");
    }

    if (!items.empty()) {
        m_contextMenu->setItems(std::move(items));
        m_contextMenu->openAt(m_canvas->worldToScreen(worldPos), 230.0f);
    }
}

void NodeMapWorkspaceView::refresh() {
    if (!m_canvas) return;
    auto* pm = m_ctrl.getProjectManager();
    if (!pm) return;

    m_syncing = true;
    m_fastToUuid.clear();
    m_edgeIdToConn.clear();

    const Node* subNode = !m_currentSubgraphId.isNull() ? pm->getNode(m_currentSubgraphId) : nullptr;
    if (!subNode || subNode->type != "Subgraph") {
        m_currentSubgraphId = {};
        subNode = nullptr;
    }

    if (m_crumbSepLabel) m_crumbSepLabel->setVisible(subNode != nullptr);
    if (m_subCrumbBtn) {
        m_subCrumbBtn->setVisible(subNode != nullptr);
        if (subNode) m_subCrumbBtn->setLabel(subNode->name.empty() ? "Subgraph" : subNode->name);
    }

    const CompiledGraph compiled = GraphCompiler::compile(pm);
    if (m_dagBadge) {
        m_dagBadge->setText(compiled.dagValid ? "DAG VALID" : "DAG CYCLE!");
        m_dagBadge->setColor(compiled.dagValid
                                 ? m_app.tokens().color.status.success
                                 : m_app.tokens().color.status.danger);
    }

    std::vector<guik::GraphNodeDesc> nodes;
    std::unordered_set<ds::Uuid> visibleScopeIds;

    // Virtual boundary nodes when inside a SubgraphNode
    if (subNode) {
        m_fastToUuid[kVirtualSubInputFastId] = subNode->id;
        m_fastToUuid[kVirtualSubOutputFastId] = subNode->id;

        guik::GraphNodeDesc inBoundary;
        inBoundary.id = kVirtualSubInputFastId;
        inBoundary.title = "Subgraph Input";
        inBoundary.subtitle = "Boundary In";
        inBoundary.icon_name = "node_group";
        inBoundary.category_index = 4;
        inBoundary.deletable = false;
        inBoundary.pos = {40.0f, 180.0f};
        inBoundary.outputs = {
            {SubgraphNode::kInnerAudioInPort, "Audio In", true, guik::GraphPortKind::Audio, false},
            {SubgraphNode::kInnerMidiInPort, "MIDI In", true, guik::GraphPortKind::Midi, false},
            {SubgraphNode::kInnerModInPort, "Mod In", true, guik::GraphPortKind::Modulation, false}
        };
        nodes.push_back(std::move(inBoundary));

        guik::GraphNodeDesc outBoundary;
        outBoundary.id = kVirtualSubOutputFastId;
        outBoundary.title = "Subgraph Output";
        outBoundary.subtitle = "Boundary Out";
        outBoundary.icon_name = "node_master";
        outBoundary.category_index = 1;
        outBoundary.deletable = false;
        outBoundary.pos = {760.0f, 180.0f};
        outBoundary.inputs = {
            {SubgraphNode::kInnerAudioOutPort, "Audio Out", false, guik::GraphPortKind::Audio, true}
        };
        nodes.push_back(std::move(outBoundary));
    }

    for (const auto& [id, node] : pm->getAllNodes()) {
        if (!node || node->parentGroupId != m_currentSubgraphId) continue;
        visibleScopeIds.insert(id);

        const uint64_t fastId = id.fastId();
        m_fastToUuid[fastId] = id;

        guik::GraphNodeDesc desc;
        desc.id = fastId;
        desc.title = node->name.empty() ? node->type : node->name;
        desc.subtitle = node->type;
        desc.icon_name = iconForNode(*node);
        desc.summary = summarizeNode(*node, pm);
        desc.category_index = categoryIndexForNode(*node);
        const Point2D p = pm->getNodePosition(id);
        desc.pos = {static_cast<float>(p.x), static_cast<float>(p.y)};
        const auto [nw, nh] = estimateNodeBoxSize(*node);
        desc.size = {static_cast<float>(nw), static_cast<float>(nh)};
        desc.selected = (m_selection.selectedNodeId() == id);
        desc.bypassed = node->bypassed;
        desc.muted = node->muted;
        desc.soloed = node->soloed;
        desc.deletable = node->deletable;

        if (node->type == "Subgraph") {
            desc.is_group_node = true;
            uint32_t cnt = 0;
            for (const auto& [cid, cn] : pm->getAllNodes()) {
                (void)cid;
                if (cn && cn->parentGroupId == id) ++cnt;
            }
            desc.child_count = cnt;
        }

        for (const auto& port : node->getPorts()) {
            if (node->type == "Subgraph" && SubgraphNode::isInnerBoundaryPort(port.name)) {
                continue; // Inner boundary ports belong inside the subgraph scope only
            }
            guik::GraphPortDesc pd{
                port.name,
                formatPortLabel(port.name),
                port.direction == PortDefinition::Output,
                toGuikPortKind(port.type),
                port.allowMultiInput
            };
            if (pd.is_output) desc.outputs.push_back(std::move(pd));
            else desc.inputs.push_back(std::move(pd));
        }
        nodes.push_back(std::move(desc));
    }

    std::vector<guik::GraphEdgeDesc> edges;
    uint64_t edgeSeq = 1;
    const auto& selConn = m_selection.selectedConnection();
    for (const auto& c : pm->getAllConnections()) {
        uint64_t srcFast = 0;
        uint64_t dstFast = 0;

        if (subNode) {
            const bool srcFromBoundary = (c.sourceId == subNode->id && SubgraphNode::isInnerBoundaryPort(c.sourcePort));
            const bool dstToBoundary   = (c.targetId == subNode->id && SubgraphNode::isInnerBoundaryPort(c.targetPort));
            if (srcFromBoundary && visibleScopeIds.contains(c.targetId)) {
                srcFast = kVirtualSubInputFastId;
                dstFast = c.targetId.fastId();
            } else if (dstToBoundary && visibleScopeIds.contains(c.sourceId)) {
                srcFast = c.sourceId.fastId();
                dstFast = kVirtualSubOutputFastId;
            } else if (visibleScopeIds.contains(c.sourceId) && visibleScopeIds.contains(c.targetId)) {
                srcFast = c.sourceId.fastId();
                dstFast = c.targetId.fastId();
            } else {
                continue;
            }
        } else {
            if (!visibleScopeIds.contains(c.sourceId) || !visibleScopeIds.contains(c.targetId)) continue;
            if (SubgraphNode::isInnerBoundaryPort(c.sourcePort) || SubgraphNode::isInnerBoundaryPort(c.targetPort)) continue;
            srcFast = c.sourceId.fastId();
            dstFast = c.targetId.fastId();
        }

        guik::GraphEdgeDesc ed;
        ed.id = edgeSeq++;
        ed.src_node = srcFast;
        ed.src_port = c.sourcePort;
        ed.dst_node = dstFast;
        ed.dst_port = c.targetPort;
        ed.selected = selConn.has_value() && (*selConn == c);
        ed.label = formatEdgeLabel(pm, c);

        ed.kind = guik::GraphPortKind::Audio;
        if (const Node* srcNode = pm->getNode(c.sourceId)) {
            for (const auto& sp : srcNode->getPorts()) {
                if (sp.name == c.sourcePort) {
                    ed.kind = toGuikPortKind(sp.type);
                    break;
                }
            }
        }

        m_edgeIdToConn[ed.id] = c;
        edges.push_back(std::move(ed));
    }

    m_canvas->setNodes(std::move(nodes));
    m_canvas->setEdges(std::move(edges));
    m_syncing = false;
}

} // namespace ds::ui
