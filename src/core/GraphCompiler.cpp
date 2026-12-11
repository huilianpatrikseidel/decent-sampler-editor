#include "GraphCompiler.h"

#include <algorithm>
#include <functional>
#include <unordered_set>

#include "DecibelUtils.h"
#include "ProjectManager.h"

namespace {

bool isFxNodeType(const std::string& t) {
    return t == "Delay" || t == "Reverb" || t == "Filter" || t == "Chorus" ||
           t == "Compressor" || t == "Gain" || t == "Phaser" || t == "PitchShifter" ||
           t == "WaveFolder" || t == "WaveShaper" || t == "StereoSimulator" ||
           t == "BitCrusher" || t == "Equalizer";
}

bool isAudioPortConnection(const ProjectManager* pm, const Connection& c) {
    const Node* src = pm->getNode(c.sourceId);
    const Node* tgt = pm->getNode(c.targetId);
    if (!src || !tgt) return false;
    bool srcOk = false, tgtOk = false;
    for (const auto& p : src->getPorts()) {
        if (p.name == c.sourcePort && p.direction == PortDefinition::Output && p.type == PortDefinition::Audio) {
            srcOk = true;
            break;
        }
    }
    for (const auto& p : tgt->getPorts()) {
        if (p.name == c.targetPort && p.direction == PortDefinition::Input && p.type == PortDefinition::Audio) {
            tgtOk = true;
            break;
        }
    }
    return srcOk && tgtOk;
}

bool isControlPortConnection(const ProjectManager* pm, const Connection& c) {
    const Node* src = pm->getNode(c.sourceId);
    const Node* tgt = pm->getNode(c.targetId);
    if (!src || !tgt) return false;
    bool srcOk = false, tgtOk = false;
    for (const auto& p : src->getPorts()) {
        if (p.name == c.sourcePort && p.direction == PortDefinition::Output && p.type == PortDefinition::Control) {
            srcOk = true;
            break;
        }
    }
    for (const auto& p : tgt->getPorts()) {
        if (p.name == c.targetPort && p.direction == PortDefinition::Input && p.type == PortDefinition::Control) {
            tgtOk = true;
            break;
        }
    }
    return srcOk && tgtOk;
}

bool hasAudioCycle(const ProjectManager* pm, const std::vector<Connection>& audioConns) {
    auto vertexKey = [](const ds::Uuid& id, int phase) {
        return id.toString(false) + ":" + std::to_string(phase);
    };
    auto srcPhaseOf = [&](const Connection& c) -> int {
        const Node* s = pm->getNode(c.sourceId);
        return (s && s->type == "Subgraph" && SubgraphNode::isInnerBoundaryPort(c.sourcePort)) ? 1 : 0;
    };
    auto dstPhaseOf = [&](const Connection& c) -> int {
        const Node* t = pm->getNode(c.targetId);
        return (t && t->type == "Subgraph" && !SubgraphNode::isInnerBoundaryPort(c.targetPort)) ? 1 : 0;
    };

    std::unordered_map<std::string, std::vector<std::string>> adj;
    for (const auto& c : audioConns) {
        adj[vertexKey(c.sourceId, srcPhaseOf(c))].push_back(vertexKey(c.targetId, dstPhaseOf(c)));
    }
    std::unordered_map<std::string, int> state; // 0=unvisited, 1=visiting, 2=done
    std::function<bool(const std::string&)> dfs = [&](const std::string& u) {
        state[u] = 1;
        if (const auto it = adj.find(u); it != adj.end()) {
            for (const std::string& v : it->second) {
                const int st = state[v];
                if (st == 1) return true;
                if (st == 0 && dfs(v)) return true;
            }
        }
        state[u] = 2;
        return false;
    };
    for (const auto& [u, _] : adj) {
        if (state[u] == 0 && dfs(u)) return true;
    }
    return false;
}

void appendUniqueNode(std::vector<const Node*>& list, const Node* node) {
    if (!node) return;
    if (std::find(list.begin(), list.end(), node) == list.end()) {
        list.push_back(node);
    }
}

void appendSendUnique(std::vector<CompiledSend>& sends, const CompiledSend& s) {
    for (const auto& existing : sends) {
        if (existing.targetId == s.targetId && existing.targetName == s.targetName) return;
    }
    sends.push_back(s);
}

} // namespace

CompiledGraph GraphCompiler::compile(const ProjectManager* pm) {
    CompiledGraph result;
    if (!pm) return result;

    std::vector<const SampleGroup*> sampleGroups;
    std::vector<const BusNode*> busNodes;

    for (const auto& [id, nodePtr] : pm->getAllNodes()) {
        (void)id;
        const Node* n = nodePtr.get();
        if (!n) continue;
        if (n->type == "MasterOutput" && !result.masterNode) {
            result.masterNode = static_cast<const MasterOutputNode*>(n);
            result.masterNodeId = n->id;
        } else if (n->type == "AuxOutput") {
            result.auxOutputs.push_back(static_cast<const AuxOutputNode*>(n));
        } else if (n->type == "SampleGroup") {
            const auto* sg = static_cast<const SampleGroup*>(n);
            sampleGroups.push_back(sg);
            if (sg->isOscillator) {
                const std::string& wf = sg->oscParams.waveform;
                if (wf == "wavetable" || wf == "harmonic" || wf == "fm6op") {
                    result.usesWavetableOrAdvancedOsc = true;
                }
            }
        } else if (n->type == "Bus") {
            busNodes.push_back(static_cast<const BusNode*>(n));
        } else if (n->type == "Lfo") {
            result.lfoNodes.push_back(static_cast<const LfoNode*>(n));
        } else if (n->type == "EnvelopeMod") {
            result.envelopeNodes.push_back(static_cast<const EnvelopeModNode*>(n));
        } else if (n->type == "MidiMod") {
            result.midiModNodes.push_back(static_cast<const MidiModNode*>(n));
        } else if (n->type == "Macro") {
            result.macroNodes.push_back(static_cast<const MacroNode*>(n));
        } else if (n->type == "TagRule") {
            result.tagRules.push_back(static_cast<const TagRuleNode*>(n));
        } else if (n->type == "NoteSequence") {
            result.sequenceNodes.push_back(static_cast<const NoteSequenceNode*>(n));
        }
    }

    auto sortByOrder = [](auto& vec) {
        std::sort(vec.begin(), vec.end(), [](const auto* a, const auto* b) {
            if (a->orderIndex != b->orderIndex) return a->orderIndex < b->orderIndex;
            if (a->name != b->name) return a->name < b->name;
            return a->id.toString() < b->id.toString();
        });
    };
    sortByOrder(sampleGroups);
    sortByOrder(busNodes);
    sortByOrder(result.auxOutputs);
    sortByOrder(result.lfoNodes);
    sortByOrder(result.envelopeNodes);
    sortByOrder(result.midiModNodes);
    sortByOrder(result.macroNodes);
    sortByOrder(result.tagRules);
    sortByOrder(result.sequenceNodes);

    if (busNodes.size() > 16) busNodes.resize(16);
    result.usesBuses = !busNodes.empty();
    for (size_t i = 0; i < busNodes.size(); ++i) {
        result.busSlotById.emplace(busNodes[i]->id, static_cast<int>(i) + 1);
    }

    std::vector<Connection> audioConns;
    std::unordered_map<ds::Uuid, std::vector<Connection>> outAudioEdges;
    std::unordered_map<ds::Uuid, int> inAudioDegree;

    for (const auto& c : pm->getAllConnections()) {
        if (isAudioPortConnection(pm, c)) {
            audioConns.push_back(c);
            outAudioEdges[c.sourceId].push_back(c);
            inAudioDegree[c.targetId]++;
        } else if (isControlPortConnection(pm, c)) {
            result.modulations.push_back({c.sourceId, c.targetId, c.params});
        }
    }

    result.hasAudioGraphConnections = !audioConns.empty();
    result.dagValid = !hasAudioCycle(pm, audioConns);
    if (!result.dagValid) return result;

    // Identify FX nodes that belong on the global Master chain:
    // 1) Listed explicitly in AudioStateModel::getMasterEffects()
    // 2) Merge-point FX nodes (audio in-degree >= 2) upstream of MasterOutput, plus FX nodes downstream of them.
    std::unordered_set<ds::Uuid> masterFxSet;
    const auto explicitMasterFx = pm->getAudioState()->getMasterEffects();
    for (const ds::Uuid& fxId : explicitMasterFx) {
        masterFxSet.insert(fxId);
    }

    // Also detect any FX chain fed by >=2 audio streams OR downstream of a merge FX node toward MasterOutput
    std::function<void(const ds::Uuid&)> markDownstreamFxAsMaster = [&](const ds::Uuid& id) {
        const Node* n = pm->getNode(id);
        if (!n || (!isFxNodeType(n->type) && n->type != "Subgraph")) return;
        if (isFxNodeType(n->type) && !masterFxSet.insert(id).second) return;
        if (const auto it = outAudioEdges.find(id); it != outAudioEdges.end()) {
            for (const auto& c : it->second) {
                if (c.targetPort != SubgraphNode::kInnerAudioOutPort) {
                    markDownstreamFxAsMaster(c.targetId);
                }
            }
        }
    };
    for (const auto& [nid, deg] : inAudioDegree) {
        if (deg >= 2) {
            const Node* n = pm->getNode(nid);
            if (n && isFxNodeType(n->type)) {
                markDownstreamFxAsMaster(nid);
            }
        }
    }

    // Helper: trace forward from a node along audio edges to collect per-channel inserts and send targets.
    auto traceChannelFrom = [&](const ds::Uuid& startId,
                                std::vector<const Node*>& insertsOut,
                                std::vector<CompiledSend>& sendsOut) {
        std::unordered_set<ds::Uuid> visitedNodes;

        std::function<void(const ds::Uuid&, bool, double)> dfs =
            [&](const ds::Uuid& curId, bool allowInnerStart, double gainMul) {
                const auto it = outAudioEdges.find(curId);
                if (it == outAudioEdges.end()) return;

                for (const Connection& c : it->second) {
                    // When inside a Subgraph, sub_audio_in starts from parentId; exclude outer edges unless exiting
                    if (allowInnerStart) {
                        if (c.sourcePort != SubgraphNode::kInnerAudioInPort) continue;
                    } else if (c.sourcePort == SubgraphNode::kInnerAudioInPort) {
                        continue;
                    }

                    const Node* tgt = pm->getNode(c.targetId);
                    if (!tgt) continue;
                    const double edgeGain = gainMul * std::max(0.0, c.params.sendGain);

                    // Exiting current subgraph through sub_audio_out -> continue outside from Subgraph:audio_out
                    if (tgt->type == "Subgraph" && c.targetPort == SubgraphNode::kInnerAudioOutPort) {
                        if (visitedNodes.insert(tgt->id).second) {
                            dfs(tgt->id, false, edgeGain);
                        }
                        continue;
                    }

                    // Entering a Subgraph via outer audio_in -> trace inside from sub_audio_in
                    if (tgt->type == "Subgraph" && c.targetPort == "audio_in") {
                        dfs(tgt->id, true, edgeGain);
                        continue;
                    }

                    if (tgt->type == "MasterOutput") {
                        appendSendUnique(sendsOut, {tgt->id, "MAIN_OUTPUT", edgeGain});
                        continue;
                    }

                    if (tgt->type == "AuxOutput") {
                        const auto* aux = static_cast<const AuxOutputNode*>(tgt);
                        appendSendUnique(sendsOut,
                                         {aux->id, "AUX_STEREO_OUTPUT_" + std::to_string(aux->outputIndex), edgeGain});
                        continue;
                    }

                    if (tgt->type == "Bus") {
                        if (const auto slotIt = result.busSlotById.find(tgt->id);
                            slotIt != result.busSlotById.end()) {
                            appendSendUnique(sendsOut,
                                             {tgt->id, "BUS_" + std::to_string(slotIt->second), edgeGain});
                        }
                        continue;
                    }

                    if (isFxNodeType(tgt->type)) {
                        if (masterFxSet.contains(tgt->id)) {
                            // Reached global master FX stage: treat as MAIN_OUTPUT send from channel perspective
                            const ds::Uuid mId = result.masterNodeId;
                            appendSendUnique(sendsOut, {mId, "MAIN_OUTPUT", edgeGain});
                            continue;
                        }
                        appendUniqueNode(insertsOut, tgt);
                        if (visitedNodes.insert(tgt->id).second) {
                            dfs(tgt->id, false, edgeGain);
                        }
                    }
                }
            };

        dfs(startId, false, 1.0);
    };

    // Build compiled groups
    for (const SampleGroup* sg : sampleGroups) {
        CompiledGroupRoute route;
        route.group = sg;

        const bool hasEdges = outAudioEdges.contains(sg->id);
        if (hasEdges) {
            traceChannelFrom(sg->id, route.insertEffects, route.sends);
        } else {
            // Hybrid fallback for un-cabled legacy groups (or synthParentId inheritance)
            for (const ds::Uuid& fxId : sg->insertEffects) {
                if (const Node* fx = pm->getNode(fxId)) appendUniqueNode(route.insertEffects, fx);
            }
            ds::Uuid busTarget = sg->outputBusId;
            if (busTarget.isNull() && !sg->synthParentId.isNull()) {
                if (const Node* pNode = pm->getNode(sg->synthParentId); pNode && pNode->type == "SampleGroup") {
                    busTarget = static_cast<const SampleGroup*>(pNode)->outputBusId;
                }
            }
            if (!busTarget.isNull()) {
                if (const auto slotIt = result.busSlotById.find(busTarget); slotIt != result.busSlotById.end()) {
                    route.sends.push_back({busTarget, "BUS_" + std::to_string(slotIt->second), 1.0});
                }
            }
        }

        for (const auto& s : route.sends) {
            if (result.busSlotById.contains(s.targetId)) {
                route.primaryBusId = s.targetId;
                break;
            }
        }
        if (route.primaryBusId.isNull() && !sg->outputBusId.isNull() && !hasEdges) {
            route.primaryBusId = sg->outputBusId;
        }

        for (const Node* fx : route.insertEffects) {
            if (fx && fx->type == "Compressor" && !fx->bypassed) result.usesCompressor = true;
        }
        result.groups.push_back(std::move(route));
    }

    // Build compiled buses
    for (size_t i = 0; i < busNodes.size(); ++i) {
        const BusNode* bus = busNodes[i];
        CompiledBusRoute route;
        route.bus = bus;
        route.slotIndex = static_cast<int>(i) + 1;
        route.busVolumeLinear = static_cast<double>(DecibelUtils::dbToLinear(bus->volume));

        const bool hasEdges = outAudioEdges.contains(bus->id);
        if (hasEdges) {
            traceChannelFrom(bus->id, route.insertEffects, route.sends);
        } else {
            for (const ds::Uuid& fxId : bus->insertEffects) {
                if (const Node* fx = pm->getNode(fxId)) appendUniqueNode(route.insertEffects, fx);
            }
            if (!bus->outputBusId.isNull()) {
                if (const auto slotIt = result.busSlotById.find(bus->outputBusId); slotIt != result.busSlotById.end()) {
                    route.sends.push_back({bus->outputBusId, "BUS_" + std::to_string(slotIt->second), 1.0});
                }
            } else if (!bus->auxOutputTarget.empty()) {
                route.sends.push_back({{}, bus->auxOutputTarget, 1.0});
            }
        }

        for (const auto& s : route.sends) {
            if (result.busSlotById.contains(s.targetId)) {
                route.primaryTargetBusId = s.targetId;
                break;
            }
        }

        for (const Node* fx : route.insertEffects) {
            if (fx && fx->type == "Compressor" && !fx->bypassed) result.usesCompressor = true;
        }
        result.buses.push_back(std::move(route));
    }

    // Build masterEffects: explicit AudioState list first, then any merge-point master FX discovered upstream of MasterOutput
    for (const ds::Uuid& fxId : explicitMasterFx) {
        if (const Node* fx = pm->getNode(fxId); fx && isFxNodeType(fx->type)) {
            appendUniqueNode(result.masterEffects, fx);
        }
    }
    // Topological walk for graph-discovered master FX nodes
    if (!masterFxSet.empty()) {
        std::vector<const Node*> discovered;
        std::unordered_set<ds::Uuid> vis;
        std::function<void(const ds::Uuid&)> topo = [&](const ds::Uuid& u) {
            if (!vis.insert(u).second) return;
            if (const auto it = outAudioEdges.find(u); it != outAudioEdges.end()) {
                for (const auto& c : it->second) {
                    if (masterFxSet.contains(c.targetId)) topo(c.targetId);
                }
            }
            if (const Node* n = pm->getNode(u); n && isFxNodeType(n->type)) {
                discovered.push_back(n);
            }
        };
        for (const ds::Uuid& fxId : masterFxSet) {
            topo(fxId);
        }
        std::reverse(discovered.begin(), discovered.end());
        for (const Node* n : discovered) {
            appendUniqueNode(result.masterEffects, n);
        }
    }

    for (const Node* fx : result.masterEffects) {
        if (fx && fx->type == "Compressor" && !fx->bypassed) result.usesCompressor = true;
    }

    return result;
}
