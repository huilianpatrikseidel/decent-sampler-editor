#include <string>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <guik/guik.hpp>
#include <guik/render/offscreen_renderer.hpp>
#include <nlohmann/json.hpp>

#include "commands/RemoveNodeCommand.h"
#include "common/FxFaceplate.h"
#include "core/ApplicationController.h"
#include "core/GraphCompiler.h"
#include "core/LivePreviewEngine.h"
#include "core/MixerTopology.h"
#include "core/ProjectManager.h"
#include "core/ProjectSerializer.h"
#include "importers/DsPresetImporter.h"
#include "transpilers/DecentSamplerTranspiler.h"
#include "ui/MainWindow.h"
#include "ui/SelectionState.h"
#include "ui/views/CodeWorkspaceView.h"
#include "ui/views/DialogsView.h"
#include "ui/views/LibraryWorkspaceView.h"
#include "ui/views/NodeMapWorkspaceView.h"
#include "ui/views/SamplingWorkspaceView.h"
#include "ui/views/UiDesignerWorkspaceView.h"

TEST_CASE("MasterOutputNode is auto-created in new projects and cannot be deleted", "[nodemap][core]") {
    ProjectManager pm;
    pm.createNewProject("Master Guard Test");

    const ds::Uuid masterId = pm.getMasterNodeId();
    REQUIRE_FALSE(masterId.isNull());

    const Node* master = pm.getNode(masterId);
    REQUIRE(master != nullptr);
    REQUIRE(master->type == "MasterOutput");
    REQUIRE_FALSE(master->deletable);

    // Attempting to remove MasterOutputNode directly or via command must refuse cleanly
    REQUIRE(pm.removeNode(masterId) == nullptr);
    REQUIRE(pm.getNode(masterId) != nullptr);
}

TEST_CASE("GraphCompiler compiles Group -> FX -> Bus -> MasterFX + Parallel Sends and Subgraphs", "[nodemap][compiler][transpiler]") {
    ProjectManager pm;
    pm.clearProject();

    const ds::Uuid masterId = pm.ensureMasterNode();

    auto sg = std::make_unique<SampleGroup>();
    sg->name = "Piano";
    sg->customTags = "piano,acoustic";
    const ds::Uuid sgId = sg->id;
    (void)sgId;
    pm.addNode(std::move(sg));

    // Subgraph: MultiBandEq containing 2 Equalizer / Filter nodes
    auto eqSub = std::make_unique<SubgraphNode>();
    eqSub->name = "Tone EQ Rack";
    eqSub->kind = SubgraphKind::MultiBandEq;
    const ds::Uuid eqSubId = eqSub->id;
    pm.addNode(std::move(eqSub));

    auto innerFilter = std::make_unique<FilterNode>();
    innerFilter->name = "Warmth LP";
    innerFilter->cutoff = 2400.0;
    innerFilter->parentGroupId = eqSubId;
    const ds::Uuid innerFilterId = innerFilter->id;
    pm.addNode(std::move(innerFilter));

    auto bus = std::make_unique<BusNode>();
    bus->name = "Room Bus";
    bus->volume = -6.0; // Linear ~= 0.5012
    const ds::Uuid busId = bus->id;
    pm.addNode(std::move(bus));

    auto aux = std::make_unique<AuxOutputNode>();
    aux->name = "Aux 2";
    aux->outputIndex = 2;
    const ds::Uuid auxId = aux->id;
    pm.addNode(std::move(aux));

    auto comp = std::make_unique<CompressorNode>();
    comp->name = "Bus Compressor";
    comp->threshold = -14.0;
    comp->ratio = 4.0;
    const ds::Uuid compId = comp->id;
    pm.addNode(std::move(comp));

    // Root + internal subgraph wiring:
    // sg -> eqSub -> bus (and parallel send -> aux), bus -> comp -> master
    REQUIRE(pm.canConnect({sgId, "audio_out", eqSubId, "audio_in"}));
    pm.addConnection({sgId, "audio_out", eqSubId, "audio_in", {}});

    // Inner boundary connections
    REQUIRE(pm.canConnect({eqSubId, SubgraphNode::kInnerAudioInPort, innerFilterId, "audio_in"}));
    pm.addConnection({eqSubId, SubgraphNode::kInnerAudioInPort, innerFilterId, "audio_in", {}});
    REQUIRE(pm.canConnect({innerFilterId, "audio_out", eqSubId, SubgraphNode::kInnerAudioOutPort}));
    pm.addConnection({innerFilterId, "audio_out", eqSubId, SubgraphNode::kInnerAudioOutPort, {}});

    Connection busSend{eqSubId, "audio_out", busId, "audio_in", {}};
    busSend.params.sendGain = 0.85;
    pm.addConnection(busSend);

    Connection auxSend{eqSubId, "audio_out", auxId, "audio_in", {}};
    auxSend.params.sendGain = 0.4;
    pm.addConnection(auxSend);

    pm.addConnection({busId, "audio_out", compId, "audio_in", {}});
    pm.addConnection({compId, "audio_out", masterId, "audio_in", {}});

    // Add LFO modulator wired to Warmth LP filter cutoff
    auto lfo = std::make_unique<LfoNode>();
    lfo->name = "Mod LFO";
    lfo->frequency = 2.5;
    lfo->parentGroupId = eqSubId;
    const ds::Uuid lfoId = lfo->id;
    pm.addNode(std::move(lfo));
    Connection modConn{lfoId, "mod_out", innerFilterId, "mod_in", {}};
    modConn.params.targetParam = "FREQUENCY";
    modConn.params.modAmount = 0.6;
    REQUIRE(pm.canConnect(modConn));
    pm.addConnection(modConn);

    // Tag rule for root <tags> placement check
    auto tagRule = std::make_unique<TagRuleNode>();
    tagRule->tagName = "piano";
    tagRule->polyphony = 16;
    pm.addNode(std::move(tagRule));

    const CompiledGraph compiled = GraphCompiler::compile(&pm);
    REQUIRE(compiled.dagValid);
    REQUIRE(compiled.usesCompressor);
    REQUIRE(compiled.usesBuses);
    REQUIRE(compiled.groups.size() == 1);
    REQUIRE(compiled.groups[0].insertEffects.size() == 1);
    REQUIRE(compiled.groups[0].insertEffects[0]->id == innerFilterId);
    REQUIRE(compiled.groups[0].sends.size() == 2);
    REQUIRE(compiled.buses.size() == 1);
    REQUIRE(compiled.buses[0].busVolumeLinear == Catch::Approx(0.501187).margin(0.01));
    REQUIRE(compiled.buses[0].insertEffects.size() == 1);
    REQUIRE(compiled.buses[0].insertEffects[0]->id == compId);

    DecentSamplerTranspiler transpiler;
    const std::string xml = transpiler.generate(&pm, false);

    // DS 1.43.3 compressor + dynamic minVersion
    REQUIRE(xml.find("minVersion=\"1.43.3\"") != std::string::npos);
    REQUIRE(xml.find("type=\"compressor\"") != std::string::npos);
    REQUIRE(xml.find("threshold=\"-14\"") != std::string::npos);

    // Linear <bus busVolume="..."> (NO dB suffix)
    REQUIRE(xml.find("<buses>") != std::string::npos);
    REQUIRE(xml.find("busVolume=\"0.5012\"") != std::string::npos);
    REQUIRE(xml.find("busVolume=\"-6dB\"") == std::string::npos);

    // Multi-send output targets
    REQUIRE(xml.find("output1Target=\"BUS_1\"") != std::string::npos);
    REQUIRE(xml.find("output2Target=\"AUX_STEREO_OUTPUT_2\"") != std::string::npos);

    // <tags> MUST live directly under <DecentSampler>, BEFORE <groups>, NOT nested inside <groups>
    const size_t tagsPos = xml.find("<tags>");
    const size_t groupsPos = xml.find("<groups");
    REQUIRE(tagsPos != std::string::npos);
    REQUIRE(groupsPos != std::string::npos);
    REQUIRE(tagsPos < groupsPos);
}

TEST_CASE("ProjectManager::canConnect enforces DAG acyclicity and Subgraph scope boundaries", "[nodemap][validation]") {
    ProjectManager pm;
    pm.clearProject();

    auto a = std::make_unique<DelayNode>();
    a->name = "A";
    const ds::Uuid aId = a->id;
    pm.addNode(std::move(a));

    auto b = std::make_unique<ReverbNode>();
    b->name = "B";
    const ds::Uuid bId = b->id;
    pm.addNode(std::move(b));

    REQUIRE(pm.canConnect({aId, "audio_out", bId, "audio_in"}));
    pm.addConnection({aId, "audio_out", bId, "audio_in", {}});

    // Cycle B -> A must be rejected
    REQUIRE_FALSE(pm.canConnect({bId, "audio_out", aId, "audio_in"}));

    // Cross-scope connection between root node and subgraph child without boundary port must be rejected
    auto sub = std::make_unique<SubgraphNode>();
    const ds::Uuid subId = sub->id;
    pm.addNode(std::move(sub));

    auto child = std::make_unique<FilterNode>();
    child->parentGroupId = subId;
    const ds::Uuid childId = child->id;
    pm.addNode(std::move(child));

    REQUIRE_FALSE(pm.canConnect({aId, "audio_out", childId, "audio_in"}));
    REQUIRE(pm.canConnect({subId, SubgraphNode::kInnerAudioInPort, childId, "audio_in"}));

    // Deleting a Subgraph recursively cleans up child nodes
    pm.removeNode(subId);
    REQUIRE(pm.getNode(subId) == nullptr);
    REQUIRE(pm.getNode(childId) == nullptr);
}

TEST_CASE("Legacy v1 project without MasterOutputNode auto-migrates connections to v2 graph", "[nodemap][serializer]") {
    auto bus = std::make_unique<BusNode>();
    bus->name = "Legacy Bus";
    const ds::Uuid busId = bus->id;

    auto fx = std::make_unique<GainNode>();
    fx->name = "Legacy Insert";
    const ds::Uuid fxId = fx->id;

    auto sg = std::make_unique<SampleGroup>();
    sg->name = "Legacy Group";
    sg->insertEffects = {fxId};
    sg->outputBusId = busId;
    const ds::Uuid sgId = sg->id;
    (void)sgId;

    nlohmann::json v1Json = {
        {"version", "1.0.0"},
        {"projectName", "Legacy Migration"},
        {"audio", {{"masterEffects", nlohmann::json::array()}}},
        {"ui", {{"canvasWidth", 812}, {"canvasHeight", 375}, {"components", nlohmann::json::array()}}},
        {"graph", {
            {"nodes", nlohmann::json::array({sg->toJson(), fx->toJson(), bus->toJson()})},
            {"connections", nlohmann::json::array()}
        }}
    };

    ProjectManager pm;
    REQUIRE(ProjectSerializer::loadProject(&pm, v1Json.dump()));

    const ds::Uuid masterId = pm.getMasterNodeId();
    REQUIRE_FALSE(masterId.isNull());
    REQUIRE(pm.getAllConnections().size() >= 3); // sg->fx, fx->bus, bus->master

    const CompiledGraph compiled = GraphCompiler::compile(&pm);
    REQUIRE(compiled.hasAudioGraphConnections);
    REQUIRE(compiled.groups.size() == 1);
    REQUIRE(compiled.groups[0].insertEffects.size() == 1);
    REQUIRE(compiled.groups[0].insertEffects[0]->id == fxId);
    REQUIRE(compiled.groups[0].primaryBusId == busId);
}

TEST_CASE("FxFaceplateSchema provides complete parameter descriptors for all 12 knob FX", "[fx][ui]") {
    const std::vector<std::string> types = {
        "Compressor", "Delay", "Reverb", "Filter", "Chorus", "Gain",
        "Phaser", "PitchShifter", "WaveFolder", "WaveShaper", "StereoSimulator", "BitCrusher"
    };
    for (const auto& t : types) {
        const auto schema = ds::ui_shared::fxFaceplateSchemaForType(t);
        INFO("FX type schema check: " << t);
        REQUIRE_FALSE(schema.empty());
        for (const auto& k : schema) {
            CHECK_FALSE(k.propName.empty());
            CHECK_FALSE(k.label.empty());
            CHECK(k.maxVal > k.minVal);
        }
    }
    const auto comp = ds::ui_shared::fxFaceplateSchemaForType("Compressor");
    REQUIRE(comp.size() == 6);
    CHECK(comp[0].propName == "threshold");
    CHECK(comp[1].propName == "ratio");
}

TEST_CASE("Headless SamplingWorkspaceView toggles cleanly between Zone Editor and 3-column Synth Workspace", "[synth][ui]") {
    guik::ApplicationContext app({
        .initial_theme = guik::ThemePreset::DarkStudio,
        .accent_color = guik::Color::fromHex("#FF6600"),
        .locale = "en-US",
        .headless = true,
    });
    auto renderer = std::make_unique<guik::OffscreenSdfRenderer>();
    renderer->initialize();
    app.setRenderer(std::move(renderer));

    ApplicationController ctrl(nullptr);
    auto* pm = ctrl.getProjectManager();
    pm->createNewProject("Synth Switch Test");

    // Grab initial SampleGroup and also add an Oscillator Synth group
    ds::Uuid sampleGroupId;
    for (const auto& [nid, nptr] : pm->getAllNodes()) {
        if (nptr && nptr->type == "SampleGroup") {
            sampleGroupId = nid;
            break;
        }
    }
    REQUIRE_FALSE(sampleGroupId.isNull());

    auto synth = std::make_unique<SampleGroup>();
    synth->name = "Lead Synth";
    synth->isOscillator = true;
    synth->oscParams.waveform = "harmonic";
    const ds::Uuid synthId = synth->id;
    pm->addNode(std::move(synth));

    guik::Container root(&app);
    root.setBoundsDirect({0.0f, 0.0f, 1100.0f, 700.0f});
    ds::ui::SelectionState selection;
    ds::ui::SamplingWorkspaceView view(app, &root, ctrl, selection, nullptr);

    // 1. Sample mode -> Zone editor visible
    selection.selectNode(sampleGroupId, -1);
    app.pumpOnce(16.0f);
    view.refresh();
    REQUIRE(view.keyZoneEditor()->visible());

    // 2. Synth mode -> Zone editor hidden, 3-column synth workspace visible & renders cleanly
    selection.selectNode(synthId, -1);
    app.pumpOnce(16.0f);
    view.refresh();
    REQUIRE_FALSE(view.keyZoneEditor()->visible());

    root.computeLayout(1100.0f, 700.0f);
    root.syncBoundsFromYoga({0.0f, 0.0f});
    guik::DrawList dl;
    root.renderTree(dl, app.tokens());
    CHECK(!dl.commands().empty());
}

TEST_CASE("EffectEditorDialogView opens cleanly for Compressor, Equalizer, and Reverb", "[fx][dialog][ui]") {
    guik::ApplicationContext app({
        .initial_theme = guik::ThemePreset::DarkStudio,
        .accent_color = guik::Color::fromHex("#FF6600"),
        .locale = "en-US",
        .headless = true,
    });
    auto renderer = std::make_unique<guik::OffscreenSdfRenderer>();
    renderer->initialize();
    app.setRenderer(std::move(renderer));

    ApplicationController ctrl(nullptr);
    auto* pm = ctrl.getProjectManager();
    pm->createNewProject("FX Dialog Test");

    auto comp = std::make_unique<CompressorNode>();
    comp->name = "Main Comp";
    const ds::Uuid compId = comp->id;
    pm->addNode(std::move(comp));

    auto eq = std::make_unique<EqualizerNode>();
    eq->name = "Para EQ";
    const ds::Uuid eqId = eq->id;
    pm->addNode(std::move(eq));

    auto rev = std::make_unique<ReverbNode>();
    rev->name = "Hall";
    const ds::Uuid revId = rev->id;
    pm->addNode(std::move(rev));

    guik::Container overlayHost(&app);
    overlayHost.setBoundsDirect({0.0f, 0.0f, 1100.0f, 700.0f});
    ds::ui::EffectEditorDialogView dlg(app, &overlayHost, ctrl, nullptr);

    for (const ds::Uuid& id : {compId, eqId, revId}) {
        dlg.openForNode(id);
        overlayHost.computeLayout(1100.0f, 700.0f);
        overlayHost.syncBoundsFromYoga({0.0f, 0.0f});
        guik::DrawList dl;
        overlayHost.renderTree(dl, app.tokens());
        CHECK(!dl.commands().empty());
        dlg.close();
    }
}

TEST_CASE("DsPresetImporter parses groups, linear busVolume, DS 1.43.3 compressor, modulators, and multi-bindings", "[importer][xml]") {
    const std::string xml = R"xml(<?xml version="1.0" encoding="UTF-8"?>
<DecentSampler minVersion="1.43.3">
  <ui width="900" height="420">
    <tab name="main">
      <labeled-knob x="40" y="60" width="64" height="68" label="Tone" value="0.5">
        <binding type="effect" level="instrument" position="0" parameter="threshold" translation="linear" translationOutputMin="-30" translationOutputMax="0" />
        <binding type="amp" level="group" groupIndex="0" parameter="ENV_RELEASE" translation="linear" translationOutputMin="0.05" translationOutputMax="2.5" />
      </labeled-knob>
    </tab>
  </ui>
  <tags>
    <tag name="piano" polyphony="16" />
  </tags>
  <buses>
    <bus busName="Warm Bus" busVolume="0.5" output1Target="MAIN_OUTPUT" />
  </buses>
  <effects>
    <effect type="compressor" threshold="-18" ratio="4.5" attack="5" release="120" inputGain="1.5" outputGain="2.0" autoBypass="false" />
  </effects>
  <groups volume="-2.0dB">
    <group name="Grand Layer" output1Target="BUS_1" output1Volume="1.0" tags="piano">
      <sample path="Samples/C3.wav" loNote="48" hiNote="72" rootNote="60" />
    </group>
  </groups>
  <modulators>
    <lfo name="Vibrato" shape="sine" frequency="4.5" modAmount="0.25" scope="global" />
  </modulators>
</DecentSampler>)xml";

    ProjectManager pm;
    const DsImportResult res = DsPresetImporter::importDsPresetXml(&pm, xml, {}, "Imported Grand");
    REQUIRE(res.success);
    CHECK(res.projectName == "Imported Grand");
    CHECK(res.groupCount == 1);
    CHECK(res.zoneCount == 1);
    CHECK(res.busCount == 1);
    CHECK(res.effectCount == 1);
    CHECK(res.uiControlCount == 1);
    CHECK(res.modulatorCount == 1);
    CHECK(pm.getUiState()->getWidth() == 900);
    CHECK(pm.getUiState()->getHeight() == 420);

    REQUIRE(pm.getAllUiComponents().size() == 1);
    const auto* knob = static_cast<const UiKnob*>(pm.getAllUiComponents().begin()->second.get());
    REQUIRE(knob->bindings.size() == 2);
    CHECK(knob->bindings[0].type == "effect");
    CHECK(knob->bindings[0].parameter == "threshold");
    CHECK(knob->bindings[1].type == "amp");
    CHECK(knob->bindings[1].level == "group");
    CHECK(knob->bindings[1].parameter == "ENV_RELEASE");

    const CompiledGraph compiled = GraphCompiler::compile(&pm);
    REQUIRE(compiled.usesBuses);
    REQUIRE(compiled.usesCompressor);
    REQUIRE(compiled.buses.size() == 1);
    CHECK(compiled.buses[0].busVolumeLinear == Catch::Approx(0.5).margin(0.01));

    // Round-trip via DecentSamplerTranspiler preserves both <binding> tags and compressor minVersion
    DecentSamplerTranspiler transpiler;
    const std::string outXml = transpiler.generate(&pm, false);
    CHECK(outXml.find("minVersion=\"1.43.3\"") != std::string::npos);
    CHECK(outXml.find("parameter=\"threshold\"") != std::string::npos);
    CHECK(outXml.find("parameter=\"ENV_RELEASE\"") != std::string::npos);
    CHECK(outXml.find("type=\"compressor\"") != std::string::npos);
}

TEST_CASE("Headless UiDesignerWorkspaceView & DsNativeCanvas support element insertion, modes, and background PNG", "[uidesigner][ui]") {
    guik::ApplicationContext app({
        .initial_theme = guik::ThemePreset::DarkStudio,
        .accent_color = guik::Color::fromHex("#FF6600"),
        .locale = "en-US",
        .headless = true,
    });
    auto renderer = std::make_unique<guik::OffscreenSdfRenderer>();
    renderer->initialize();
    app.setRenderer(std::move(renderer));

    ApplicationController ctrl(nullptr);
    auto* pm = ctrl.getProjectManager();
    pm->createNewProject("DS Native Canvas Test");

    guik::Container root(&app);
    root.setBoundsDirect({0.0f, 0.0f, 1100.0f, 700.0f});
    ds::ui::SelectionState selection;
    ds::ui::UiDesignerWorkspaceView designer(app, &root, ctrl, selection);

    designer.addComponentByType("UiKnob");
    designer.addComponentByType("UiSlider");
    designer.addComponentByType("UiButton");
    designer.addComponentByType("UiXYPad");
    REQUIRE(pm->getAllUiComponents().size() == 4);
    REQUIRE(designer.canvas() != nullptr);

    // Edit Mode render
    designer.canvas()->setLiveMode(false);
    root.computeLayout(1100.0f, 700.0f);
    root.syncBoundsFromYoga({0.0f, 0.0f});
    guik::DrawList dlEdit;
    root.renderTree(dlEdit, app.tokens());
    CHECK(!dlEdit.commands().empty());

    // Live Preview render
    designer.canvas()->setLiveMode(true);
    guik::DrawList dlLive;
    root.renderTree(dlLive, app.tokens());
    CHECK(!dlLive.commands().empty());

    // Static background rasterization produces valid PNG header
    const auto png = ds::ui::UiDesignerWorkspaceView::renderProjectBackgroundPng(pm, app.tokens());
    REQUIRE(png.size() > 8);
    CHECK(png[0] == 0x89);
    CHECK(png[1] == 0x50);
    CHECK(png[2] == 0x4E);
    CHECK(png[3] == 0x47);
}

TEST_CASE("Headless LibraryWorkspaceView builds card gallery and selects records cleanly", "[library][ui]") {
    guik::ApplicationContext app({
        .initial_theme = guik::ThemePreset::DarkStudio,
        .accent_color = guik::Color::fromHex("#FF6600"),
        .locale = "en-US",
        .headless = true,
    });
    auto renderer = std::make_unique<guik::OffscreenSdfRenderer>();
    renderer->initialize();
    app.setRenderer(std::move(renderer));

    ApplicationController ctrl(nullptr);
    ctrl.getDatabaseManager()->initialize();
    ctrl.getProjectManager()->createNewProject("Gallery Seed");
    const std::string payload = ProjectSerializer::saveProject(ctrl.getProjectManager());
    ctrl.getDatabaseManager()->addProject("Gallery Seed", {}, payload);

    guik::Container root(&app);
    root.setBoundsDirect({0.0f, 0.0f, 1100.0f, 700.0f});
    ds::ui::LibraryWorkspaceView libView(app, &root, ctrl, []() {}, nullptr, nullptr);

    root.computeLayout(1100.0f, 700.0f);
    root.syncBoundsFromYoga({0.0f, 0.0f});
    guik::DrawList dl;
    root.renderTree(dl, app.tokens());
    CHECK(!dl.commands().empty());
}

TEST_CASE("DsPresetImporter preserves relative paths, LFO bindings, bgColor, and avoids bogus names/GUID tags", "[importer][transpiler][bug05][bug14][bug19][bug22][bug33]") {
    ProjectManager pm;
    pm.createNewProject("Init");

    const std::string xml = R"XML(<?xml version="1.0" encoding="UTF-8"?>
<DecentSampler minVersion="1.0.0">
  <ui bgImage="Images/bg.png" bgColor="#FF112233" width="812" height="375">
    <tab name="main">
      <control x="20" y="30" width="60" height="60" style="rotary_knob" customSkinImage="Images/knob.png" customSkinNumFrames="32" customSkinImageOrientation="horizontal">
        <binding type="amp" level="group" position="0" parameter="ENV_ATTACK" translation="linear" translationOutputMin="0.01" translationOutputMax="2.0" />
      </control>
    </tab>
  </ui>
  <groups>
    <group name="Piano" volume="0.0dB" ampVelTrack="0.75" seqLength="2">
      <sample path="Samples/C4.wav" loNote="48" hiNote="72" rootNote="60" loVel="1" hiVel="127" />
    </group>
  </groups>
  <modulators>
    <lfo shape="triangle" frequency="3.5" modAmount="0.4">
      <binding type="amp" level="group" groupIndex="0" parameter="AMP_PITCH" modBehavior="add" />
    </lfo>
  </modulators>
</DecentSampler>)XML";

    const auto res = DsPresetImporter::importDsPresetXml(&pm, xml, "E:/SampleLibs/PianoLib", "Imported Piano");
    REQUIRE(res.success);

    // BUG-05: Base dir stored separately, asset paths kept strictly relative
    CHECK(pm.getProjectBaseDir() == "E:/SampleLibs/PianoLib");
    CHECK(pm.getUiState()->getBgImage() == "Images/bg.png");
    CHECK(pm.getUiState()->getBgColorHex() == "#FF112233");
    CHECK(pm.resolveAssetPath("Images/bg.png").find("PianoLib") != std::string::npos);

    // BUG-19: Preset 0 name synced to imported preset
    REQUIRE(pm.getPresetManager() != nullptr);
    CHECK(pm.getPresetManager()->getPresetName(0) == "Imported Piano");

    // BUG-14: Empty label on customSkinImage control does not become fake "Control"
    REQUIRE(pm.getAllUiComponents().size() == 1);
    const UiComponent* uiComp = pm.getAllUiComponents().begin()->second.get();
    CHECK(uiComp->name.empty());
    REQUIRE(uiComp->type == "UiKnob");
    const auto* knob = static_cast<const UiKnob*>(uiComp);
    CHECK(knob->filmstripPath == "Images/knob.png");
    CHECK(knob->frameCount == 32);
    CHECK(knob->filmstripHorizontal == true);

    // BUG-22: <lfo><binding> imported into SampleGroup::routings
    const SampleGroup* importedGroup = nullptr;
    for (const auto& [id, node] : pm.getAllNodes()) {
        if (node && node->type == "SampleGroup") {
            importedGroup = static_cast<const SampleGroup*>(node.get());
            break;
        }
    }
    REQUIRE(importedGroup != nullptr);
    REQUIRE(importedGroup->zones.size() == 1);
    CHECK(importedGroup->zones[0].samplePath == "Samples/C4.wav");
    CHECK(importedGroup->zones[0].samplePath.find("PianoLib") == std::string::npos);
    CHECK(!importedGroup->routings.empty());

    // BUG-05 & BUG-33: Re-transpiling keeps relative paths & omits GUID from <group tags="...">
    DecentSamplerTranspiler tr;
    const std::string outXml = tr.generate(&pm, false);
    CHECK(outXml.find("Samples/C4.wav") != std::string::npos);
    CHECK(outXml.find("Images/bg.png") != std::string::npos);
    CHECK(outXml.find("PianoLib") == std::string::npos);
    CHECK(outXml.find(importedGroup->id.toString(false)) == std::string::npos);
}

TEST_CASE("NodeMapWorkspaceView Auto-Layout produces strictly non-overlapping node boxes", "[nodemap][bug07]") {
    ProjectManager pm;
    pm.createNewProject("Layout Test");

    auto g1 = std::make_unique<SampleGroup>(); g1->name = "G1";
    auto g2 = std::make_unique<SampleGroup>(); g2->name = "G2";
    auto lfo = std::make_unique<LfoNode>(); lfo->name = "LFO 1";
    auto tag = std::make_unique<TagRuleNode>(); tag->name = "Tag 1";
    auto rev = std::make_unique<ReverbNode>(); rev->name = "Verb";
    auto bus = std::make_unique<BusNode>(); bus->name = "Bus 1";

    const ds::Uuid g1Id = g1->id, g2Id = g2->id, lfoId = lfo->id, revId = rev->id, busId = bus->id;
    const ds::Uuid masterId = pm.getMasterNodeId();
    pm.addNode(std::move(g1));
    pm.addNode(std::move(g2));
    pm.addNode(std::move(lfo));
    pm.addNode(std::move(tag));
    pm.addNode(std::move(rev));
    pm.addNode(std::move(bus));

    pm.addConnection({g1Id, "audio_out", revId, "audio_in", {}});
    pm.addConnection({revId, "audio_out", busId, "audio_in", {}});
    pm.addConnection({g2Id, "audio_out", busId, "audio_in", {}});
    pm.addConnection({busId, "audio_out", masterId, "audio_in", {}});
    pm.addConnection({lfoId, "mod_out", g1Id, "mod_in", {}});

    const auto layout = ds::ui::NodeMapWorkspaceView::computeAutoLayoutPositions(&pm, {});
    REQUIRE(layout.size() == pm.getAllNodes().size());

    struct Box { double x, y, w, h; };
    std::vector<Box> boxes;
    for (const auto& [id, pt] : layout) {
        const Node* n = pm.getNode(id);
        REQUIRE(n != nullptr);
        const auto [w, h] = ds::ui::NodeMapWorkspaceView::estimateNodeBoxSize(*n);
        boxes.push_back({pt.x, pt.y, w, h});
    }

    for (size_t i = 0; i < boxes.size(); ++i) {
        for (size_t j = i + 1; j < boxes.size(); ++j) {
            const bool sepX = (boxes[i].x + boxes[i].w + 20.0 <= boxes[j].x) ||
                              (boxes[j].x + boxes[j].w + 20.0 <= boxes[i].x);
            const bool sepY = (boxes[i].y + boxes[i].h + 20.0 <= boxes[j].y) ||
                              (boxes[j].y + boxes[j].h + 20.0 <= boxes[i].y);
            CHECK((sepX || sepY));
        }
    }
}

TEST_CASE("CodeWorkspaceView switches cleanly between DS XML and SFZ output", "[code][ui][bug06]") {
    guik::ApplicationContext app({
        .initial_theme = guik::ThemePreset::DarkStudio,
        .accent_color = guik::Color::fromHex("#FF6600"),
        .locale = "en-US",
        .headless = true,
    });
    ApplicationController ctrl(nullptr);
    ctrl.getProjectManager()->createNewProject("Code Switch Test");
    auto sg = std::make_unique<SampleGroup>();
    sg->name = "Strings";
    Zone z;
    z.samplePath = "Samples/Strings_C4.wav";
    z.rootNote = 60; z.loNote = 48; z.hiNote = 72;
    sg->zones.push_back(z);
    ctrl.getProjectManager()->addNode(std::move(sg));

    guik::Container root(&app);
    ds::ui::CodeWorkspaceView codeView(app, &root, ctrl, []() {}, []() {}, []() {});
    REQUIRE(codeView.codeEditor() != nullptr);
    CHECK_FALSE(codeView.showingSfz());
    CHECK(codeView.codeEditor()->sourceCode().find("<DecentSampler") != std::string::npos);

    codeView.setShowSfz(true);
    CHECK(codeView.showingSfz());
    CHECK(codeView.codeEditor()->sourceCode().find("<region>") != std::string::npos);
    CHECK(codeView.codeEditor()->sourceCode().find("Strings_C4.wav") != std::string::npos);
}

TEST_CASE("MainWindow workspace switches keep bottom dock workspace-scoped and exit expand mode", "[dock][ui][bug02]") {
    guik::ApplicationContext app({
        .initial_theme = guik::ThemePreset::DarkStudio,
        .accent_color = guik::Color::fromHex("#FF6600"),
        .locale = "en-US",
        .headless = true,
    });
    ApplicationController ctrl(nullptr);
    ctrl.getProjectManager()->createNewProject("Dock Scope Test");

    ds::ui::MainWindow win(app, ctrl, true);
    win.setActiveWorkspace("sampling");
    REQUIRE(win.dockLayout() != nullptr);
    CHECK(win.dockLayout()->isBottomVisible());

    // Switch to expandable Mixer tab, expand it, then switch to Node Map
    win.dockLayout()->setActiveBottomTab("mixer");
    CHECK(win.dockLayout()->isBottomExpandable());
    win.dockLayout()->setFocusMode(true);
    CHECK(win.dockLayout()->isFocusMode());

    win.setActiveWorkspace("nodemap");
    CHECK_FALSE(win.dockLayout()->isFocusMode());
    CHECK_FALSE(win.dockLayout()->isBottomVisible());

    // Switch back to Sampling: bottom dock restores automatically
    win.setActiveWorkspace("sampling");
    CHECK(win.dockLayout()->isBottomVisible());
}

TEST_CASE("MixerTopology produces deterministic channel order across compiles", "[mixer][bug34]") {
    ProjectManager pm;
    pm.createNewProject("Deterministic Mixer");

    auto gA = std::make_unique<SampleGroup>(); gA->name = "Kick"; gA->orderIndex = 10;
    auto gB = std::make_unique<SampleGroup>(); gB->name = "Snare"; gB->orderIndex = 20;
    auto b1 = std::make_unique<BusNode>(); b1->name = "Drums Bus"; b1->orderIndex = 5;
    pm.addNode(std::move(gB));
    pm.addNode(std::move(gA));
    pm.addNode(std::move(b1));

    const MixerTopology t1 = MixerTopology::build(&pm, 16);
    const MixerTopology t2 = MixerTopology::build(&pm, 16);
    REQUIRE(t1.order == t2.order);
    REQUIRE(t1.channelCount() == 4);
}

TEST_CASE("LivePreviewEngine DS translation, snapping, formatting, and cycle protection", "[livepreview][ds]") {
    UiBinding lin;
    lin.translation = "linear";
    lin.translationOutputMin = 20.0;
    lin.translationOutputMax = 200.0;
    CHECK(LivePreviewEngine::evaluateTranslation(lin, 0.5, 0.0, 1.0) == Catch::Approx(110.0));
    lin.translationReverse = true;
    CHECK(LivePreviewEngine::evaluateTranslation(lin, 0.25, 0.0, 1.0) == Catch::Approx(155.0));

    UiBinding direct;
    direct.translation = "none";
    CHECK(LivePreviewEngine::evaluateTranslation(direct, 3.75, 0.0, 10.0) == Catch::Approx(3.75));

    UiBinding tbl;
    tbl.translation = "table";
    tbl.translationTable = "0,80;0.5,1800;1,18000";
    CHECK(LivePreviewEngine::evaluateTranslation(tbl, 0.25, 0.0, 1.0) == Catch::Approx(940.0));
    CHECK(LivePreviewEngine::evaluateTranslation(tbl, 0.75, 0.0, 1.0) == Catch::Approx(9900.0));

    UiBinding fxv;
    fxv.translation = "fixed_value";
    fxv.translationValue = "false";
    CHECK(LivePreviewEngine::evaluateTranslation(fxv, 0.0, 0.0, 1.0) == Catch::Approx(0.0));

    UiKnob k;
    k.minValue = -12.0;
    k.maxValue = 12.0;
    k.snapMode = "whole_numbers";
    k.defeatSnapWithShift = true;
    CHECK(LivePreviewEngine::applyControlSnap(3.6, k, false) == Catch::Approx(4.0));
    CHECK(LivePreviewEngine::applyControlSnap(3.6, k, true) == Catch::Approx(3.6));

    k.minValue = 0.0;
    k.maxValue = 1.0;
    k.snapMode = "stop_points";
    k.snapStopPoints = "0, 0.25, 0.5, 0.75, 1";
    CHECK(LivePreviewEngine::applyControlSnap(0.28, k, false) == Catch::Approx(0.25));

    k.valueType = "percent";
    CHECK(LivePreviewEngine::formatControlValue(0.45, k) == "45%");
    k.valueType = "integer";
    CHECK(LivePreviewEngine::formatControlValue(4.2, k) == "4");

    // Cycle guard: K1 <-> K2 control->VALUE circular bindings must terminate safely
    ApplicationController ctrl(nullptr);
    auto* pm = ctrl.getProjectManager();
    pm->createNewProject("Cycle Guard");
    auto k1 = std::make_unique<UiKnob>();
    k1->tags = "k1";
    k1->bindings.push_back(UiBinding{.type = "control", .level = "ui", .controlTags = "k2",
                                     .parameter = "VALUE", .translation = "none"});
    auto k2 = std::make_unique<UiKnob>();
    k2->tags = "k2";
    k2->bindings.push_back(UiBinding{.type = "control", .level = "ui", .controlTags = "k1",
                                     .parameter = "VALUE", .translation = "none"});
    const ds::Uuid k1Id = k1->id;
    pm->addUiComponent(std::move(k1));
    pm->addUiComponent(std::move(k2));

    auto* live = ctrl.livePreviewEngine();
    REQUIRE(live != nullptr);
    live->enter();
    live->setControlValue(k1Id, 0.8);
    CHECK(live->controlValue(*static_cast<UiControlBase*>(pm->getUiComponent(k1Id))) == Catch::Approx(0.8));
    live->exit();
}

TEST_CASE("DS_UI_Showcase round-trip import/export, LivePreview isolation, and player PNG render", "[livepreview][ds][ui]") {
    const std::string fixturePath =
        std::string(DSE_SOURCE_DIR) + "/tests/fixtures/ds_ui_showcase/DS_UI_Showcase.dspreset";
    std::string xml;
    REQUIRE(ds::readFileText(fixturePath, xml));

    ApplicationController ctrl(nullptr);
    auto* pm = ctrl.getProjectManager();
    REQUIRE(DsPresetImporter::importDsPresetXml(
                pm, xml, ds::parentDirOf(fixturePath), "DS_UI_Showcase").success);

    CHECK(pm->getUiState()->getWidth() == 812);
    CHECK(pm->getUiState()->getHeight() == 375);
    CHECK(pm->getUiState()->getBgMode() == BgMode::TopLeft);
    CHECK(pm->getUiState()->getBgColorHex() == "#FF181A1D");
    REQUIRE(pm->getAudioState()->getKeyboardColors().size() == 3);

    const UiKnob* cutoffKnob = nullptr;
    const UiButton* textBtn = nullptr;
    const UiMenu* modeMenu = nullptr;
    const UiLabel* statusLbl = nullptr;
    const UiLabel* badgeLbl = nullptr;
    const UiXYPad* xyPad = nullptr;
    for (const auto& [id, ptr] : pm->getAllUiComponents()) {
        (void)id;
        if (!ptr) continue;
        if (ptr->type == "UiKnob" && ptr->name == "Cutoff") cutoffKnob = static_cast<const UiKnob*>(ptr.get());
        if (ptr->type == "UiButton" && ptr->tags == "btn_text") textBtn = static_cast<const UiButton*>(ptr.get());
        if (ptr->type == "UiMenu") modeMenu = static_cast<const UiMenu*>(ptr.get());
        if (ptr->type == "UiLabel" && ptr->tags == "status_lbl") statusLbl = static_cast<const UiLabel*>(ptr.get());
        if (ptr->type == "UiLabel" && ptr->tags == "layer_badge") badgeLbl = static_cast<const UiLabel*>(ptr.get());
        if (ptr->type == "UiXYPad") xyPad = static_cast<const UiXYPad*>(ptr.get());
    }
    REQUIRE(cutoffKnob != nullptr);
    REQUIRE(textBtn != nullptr);
    REQUIRE(modeMenu != nullptr);
    REQUIRE(statusLbl != nullptr);
    REQUIRE(badgeLbl != nullptr);
    REQUIRE(xyPad != nullptr);

    // Transpile back to XML -> single <tab name="main">, modern attributes preserved
    DecentSamplerTranspiler transpiler;
    const std::string exported = transpiler.generate(pm, false);
    CHECK(exported.find("<tab name=\"main\">") != std::string::npos);
    CHECK(exported.find("bgMode=\"top_left\"") != std::string::npos);
    CHECK(exported.find("ping_pong_loop") != std::string::npos);
    CHECK(exported.find("vertical_up") != std::string::npos);

    // LivePreviewEngine: enter -> triggerOnLoad fires Menu option 1 -> status_lbl becomes "Mode: Saw Lead"
    pm->setDirty(false);
    auto* live = ctrl.livePreviewEngine();
    live->enter();
    CHECK(live->isActive());
    CHECK_FALSE(live->isDirtyFromProject());
    CHECK_FALSE(pm->isDirty());
    CHECK(live->uiLabelText(*statusLbl) == "Mode: Saw Lead");
    CHECK_FALSE(live->isUiVisible(*badgeLbl));

    // Render initial triggerOnLoad player PNG (before interactive mutations)
    const guik::ThemeManager themeMgr;
    if (const char* outDir = std::getenv("DSE_SAVE_PREVIEW_DIR")) {
        const auto initPng = ds::ui::DsNativeCanvas::renderFullPlayerPng(pm, themeMgr.current(), live);
        ds::writeFileBytes(ds::joinPath(outDir, "preview_showcase.png"), initPng.data(), initPng.size());
    }

    // Toggle text button -> Layer B visible, preview dirty, ProjectManager STILL clean!
    live->triggerButton(textBtn->id);
    CHECK(live->isDirtyFromProject());
    CHECK_FALSE(pm->isDirty());
    CHECK(live->isUiVisible(*badgeLbl));
    CHECK(live->buttonStateIndex(*textBtn) == 1);

    // Trigger Menu option 3 ("Dual Layer") -> updates status_lbl & btn_text
    live->selectMenuOption(modeMenu->id, 2);
    CHECK(live->uiLabelText(*statusLbl) == "Mode: Muted Saw");

    // Adjust Cutoff knob + XY pad + Pitch/Mod wheel
    live->setControlValue(cutoffKnob->id, 12000.0);
    CHECK(live->controlValue(*cutoffKnob) == Catch::Approx(12000.0));
    live->setXyPadValue(xyPad->id, 0.85, 0.25);
    live->setPitchBend(0.5);
    live->setModWheel(0.75);

    // Render interactive state player PNG (including top bar, rotated text, keyboard, XY pad, oscilloscope)
    const auto playerPng = ds::ui::DsNativeCanvas::renderFullPlayerPng(pm, themeMgr.current(), live);
    REQUIRE(playerPng.size() > 256);
    CHECK(playerPng[0] == 0x89);
    CHECK(playerPng[1] == 'P');
    CHECK(playerPng[2] == 'N');
    CHECK(playerPng[3] == 'G');

    // Exiting Live Preview restores pristine ProjectManager defaults & audio state
    live->exit();
    CHECK_FALSE(live->isActive());
    CHECK_FALSE(pm->isDirty());
    CHECK(cutoffKnob->currentValue == Catch::Approx(4400.0));
    CHECK(textBtn->stateIndex == 0);
    CHECK(live->uiLabelText(*statusLbl) == "Status: Default");

    // Re-enter -> adjust -> applyToProject commits via UndoStack
    live->enter();
    live->setControlValue(cutoffKnob->id, 9500.0);
    live->applyToProject();
    CHECK(cutoffKnob->currentValue == Catch::Approx(9500.0));
    CHECK_FALSE(live->isDirtyFromProject());
    pm->getUndoStack()->undo();
    CHECK(cutoffKnob->currentValue == Catch::Approx(4400.0));
    live->exit();
}

TEST_CASE("DsNativeCanvas Live Mode interaction: menu popup, oscilloscope, and piano keys", "[livepreview][uidesigner][ui]") {
    guik::ApplicationContext app({
        .initial_theme = guik::ThemePreset::DarkStudio,
        .accent_color = guik::Color::fromHex("#E07A38"),
        .locale = "en-US",
        .headless = true,
    });
    const std::string fixturePath =
        std::string(DSE_SOURCE_DIR) + "/tests/fixtures/ds_ui_showcase/DS_UI_Showcase.dspreset";
    std::string xml;
    REQUIRE(ds::readFileText(fixturePath, xml));

    ApplicationController ctrl(nullptr);
    REQUIRE(DsPresetImporter::importDsPresetXml(ctrl.getProjectManager(), xml, ds::parentDirOf(fixturePath)).success);

    ds::ui::SelectionState selection;
    guik::Container root(&app);
    root.style().width = 960.0f;
    root.style().height = 540.0f;
    ds::ui::UiDesignerWorkspaceView designer(app, &root, ctrl, selection);
    root.computeLayout(960.0f, 540.0f);
    root.syncBoundsFromYoga();

    // Feed oscilloscope frame into AudioEngine mailbox
    if (auto mb = ctrl.getAudioEngine()->scopeMailbox()) {
        auto& frame = mb->writeBuffer();
        frame.sample_count = 64;
        for (uint32_t i = 0; i < 64; ++i) {
            frame.left[i] = std::sin(static_cast<float>(i) * 0.25f) * 0.8f;
            frame.right[i] = frame.left[i];
        }
        mb->publish();
    }

    auto* live = ctrl.livePreviewEngine();
    live->enter();
    designer.canvas()->setLiveMode(true);

    // Open menu dropdown on canvas and render via EventRouter
    const UiMenu* menu = nullptr;
    for (const auto& [id, c] : ctrl.getProjectManager()->getAllUiComponents()) {
        (void)id;
        if (c && c->type == "UiMenu") menu = static_cast<const UiMenu*>(c.get());
    }
    REQUIRE(menu != nullptr);
    const auto cb = designer.canvas()->bounds();
    guik::FocusManager fm;
    guik::EventRouter router(fm);
    guik::PointerEvent downEv;
    downEv.kind = guik::PointerEventKind::Down;
    downEv.button = guik::PointerButton::Left;
    downEv.pos = {cb.x + cb.w * 0.5f, cb.y + cb.h * 0.1f};
    router.dispatchPointer(&root, downEv);
    guik::PointerEvent upEv = downEv;
    upEv.kind = guik::PointerEventKind::Up;
    router.dispatchPointer(&root, upEv);

    guik::DrawList dl;
    designer.canvas()->renderTree(dl, app.tokens());
    CHECK(dl.size() > 100);
    live->exit();
}

TEST_CASE("Real Pianobook libraries preserve edge cases (negative y, omitted height, 6-char hex, alpha)", "[ds][importer][roundtrip]") {
    const std::string base = std::string(DSE_SOURCE_DIR) + "/../../_decentsampler-examples/";
    const std::string organPath = base + "The One Pipe Organ/The One Pipe Organ.dspreset";
    const std::string bandolaPath = base + "Bandola_Andina_Colombiana/Bandola Realista.dspreset";

    if (ds::fileExists(organPath)) {
        std::string xml;
        REQUIRE(ds::readFileText(organPath, xml));
        ApplicationController organCtrl(nullptr);
        auto* pm = organCtrl.getProjectManager();
        REQUIRE(DsPresetImporter::importDsPresetXml(pm, xml, ds::parentDirOf(organPath), "The One Pipe Organ").success);
        CHECK(pm->getUiState()->getBgMode() == BgMode::TopLeft);
        bool foundNegY = false;
        for (const auto& [id, c] : pm->getAllUiComponents()) {
            (void)id;
            if (c && c->y < 0.0 && c->width == 105.0 && c->height == 105.0) {
                foundNegY = true;
                CHECK(static_cast<const UiControlBase*>(c.get())->trackBackgroundColorHex == "#808080CC");
            }
        }
        CHECK(foundNegY);
        if (const char* outDir = std::getenv("DSE_SAVE_PREVIEW_DIR")) {
            organCtrl.livePreviewEngine()->enter();
            const guik::ThemeManager tm;
            const auto png = ds::ui::DsNativeCanvas::renderFullPlayerPng(pm, tm.current(), organCtrl.livePreviewEngine());
            ds::writeFileBytes(ds::joinPath(outDir, "preview_organ.png"), png.data(), png.size());
            organCtrl.livePreviewEngine()->exit();
        }
    }

    if (ds::fileExists(bandolaPath)) {
        std::string xml;
        REQUIRE(ds::readFileText(bandolaPath, xml));
        ApplicationController bandolaCtrl(nullptr);
        auto* pm = bandolaCtrl.getProjectManager();
        REQUIRE(DsPresetImporter::importDsPresetXml(pm, xml, ds::parentDirOf(bandolaPath), "Bandola Realista").success);
        bool foundModBinding = false;
        for (const auto& [id, c] : pm->getAllUiComponents()) {
            (void)id;
            if (!c) continue;
            for (const auto& b : c->bindings) {
                if (b.type == "modulator" && b.parameter == "FREQUENCY") {
                    foundModBinding = true;
                    CHECK(b.translation == "none");
                }
            }
        }
        CHECK(foundModBinding);
        if (const char* outDir = std::getenv("DSE_SAVE_PREVIEW_DIR")) {
            bandolaCtrl.livePreviewEngine()->enter();
            const guik::ThemeManager tm;
            const auto png = ds::ui::DsNativeCanvas::renderFullPlayerPng(pm, tm.current(), bandolaCtrl.livePreviewEngine());
            ds::writeFileBytes(ds::joinPath(outDir, "preview_bandola.png"), png.data(), png.size());
            bandolaCtrl.livePreviewEngine()->exit();
        }
    }

    const std::string fmPath = base + "FM-470/FM-470.dspreset";
    if (ds::fileExists(fmPath)) {
        std::string xml;
        REQUIRE(ds::readFileText(fmPath, xml));
        ApplicationController fmCtrl(nullptr);
        auto* pm = fmCtrl.getProjectManager();
        REQUIRE(DsPresetImporter::importDsPresetXml(pm, xml, ds::parentDirOf(fmPath), "FM-470").success);
        if (const char* outDir = std::getenv("DSE_SAVE_PREVIEW_DIR")) {
            fmCtrl.livePreviewEngine()->enter();
            const guik::ThemeManager tm;
            const auto png = ds::ui::DsNativeCanvas::renderFullPlayerPng(pm, tm.current(), fmCtrl.livePreviewEngine());
            ds::writeFileBytes(ds::joinPath(outDir, "preview_fm470.png"), png.data(), png.size());
            fmCtrl.livePreviewEngine()->exit();
        }
    }
}

TEST_CASE("DsNativeCanvas enforces strict 1:1 100% scale, Fit/Reset, and pan/scroll on custom sizes", "[uidesigner][ui][zoom]") {
    guik::ApplicationContext app({
        .initial_theme = guik::ThemePreset::DarkStudio,
        .accent_color = guik::Color::fromHex("#E07A38"),
        .locale = "en-US",
        .headless = true,
    });
    ApplicationController ctrl(nullptr);
    auto* pm = ctrl.getProjectManager();
    pm->createNewProject("Strict 1to1 Test");
    REQUIRE(pm->getUiState()->getWidth() == 812);
    REQUIRE(pm->getUiState()->getHeight() == 375);

    auto btn = std::make_unique<UiButton>();
    btn->setFrame(0.0, 0.0, 60.0, 40.0);
    btn->states = {UiControlState{.name = "Off"}, UiControlState{.name = "On"}};
    const ds::Uuid btnId = btn->id;
    pm->addUiComponent(std::move(btn));

    ds::ui::SelectionState selection;
    guik::Container root(&app);
    root.style().width = 1280.0f;
    root.style().height = 720.0f;
    ds::ui::UiDesignerWorkspaceView designer(app, &root, ctrl, selection);
    root.computeLayout(1280.0f, 720.0f);
    root.syncBoundsFromYoga();

    auto* canvas = designer.canvas();
    REQUIRE(canvas != nullptr);
    REQUIRE(canvas->zoom() == Catch::Approx(1.0f));

    // At 100% in a large viewport (1280x720), button at logical (0,0,60,40) sits at exact 1:1 (no fitScale inflation)
    auto* live = ctrl.livePreviewEngine();
    live->enter();
    canvas->setLiveMode(true);
    const auto cb = canvas->bounds();
    const guik::Vec2F hit1to1{cb.center().x - 812.0f * 0.5f + 15.0f,
                              cb.center().y - 375.0f * 0.5f + 50.0f + 20.0f};
    guik::FocusManager fm;
    guik::EventRouter router(fm);
    guik::PointerEvent down{};
    down.kind = guik::PointerEventKind::Down;
    down.button = guik::PointerButton::Left;
    down.pos = hit1to1;
    router.dispatchPointer(&root, down);
    guik::PointerEvent up{};
    up.kind = guik::PointerEventKind::Up;
    up.button = guik::PointerButton::Left;
    up.pos = hit1to1;
    router.dispatchPointer(&root, up);
    const auto* liveBtn = static_cast<const UiButton*>(pm->getUiComponent(btnId));
    CHECK(live->buttonStateIndex(*liveBtn) == 1);

    // Fit enlarges 812x375 cleanly inside 1280x720, and resetView returns strict 100% centered
    canvas->fitToViewport();
    CHECK(canvas->zoom() > 1.25f);
    canvas->resetView();
    CHECK(canvas->zoom() == Catch::Approx(1.0f));
    CHECK(canvas->pan().x == Catch::Approx(0.0f));
    CHECK(canvas->pan().y == Catch::Approx(0.0f));

    // Oversized custom canvas keeps 1:1 at 100%, supports wheel scroll + Ctrl+wheel zoom + middle-drag pan + Fit shrink
    pm->getUiState()->setWidth(1600);
    pm->getUiState()->setHeight(900);
    canvas->setLiveMode(false);
    live->exit();
    CHECK(canvas->zoom() == Catch::Approx(1.0f));

    guik::WheelEvent scrollY{};
    scrollY.pos = cb.center();
    scrollY.scroll_delta = {0.0f, -2.0f};
    router.dispatchWheel(&root, scrollY);
    CHECK(canvas->pan().y < -10.0f);

    guik::WheelEvent scrollX{};
    scrollX.pos = cb.center();
    scrollX.mods = guik::KeyMod::Shift;
    scrollX.scroll_delta = {0.0f, -2.0f};
    router.dispatchWheel(&root, scrollX);
    CHECK(canvas->pan().x < -10.0f);

    guik::WheelEvent ctrlZoom{};
    ctrlZoom.pos = cb.center();
    ctrlZoom.mods = guik::KeyMod::Ctrl;
    ctrlZoom.scroll_delta = {0.0f, -2.0f};
    router.dispatchWheel(&root, ctrlZoom);
    CHECK(canvas->zoom() < 1.0f);

    // Middle-mouse drag pans smoothly and resetView centers back at 1:1
    canvas->resetView();
    guik::PointerEvent midDown{};
    midDown.kind = guik::PointerEventKind::Down;
    midDown.button = guik::PointerButton::Middle;
    midDown.pos = cb.center();
    router.dispatchPointer(&root, midDown);
    guik::PointerEvent midMove{};
    midMove.kind = guik::PointerEventKind::Move;
    midMove.pos = {cb.center().x + 60.0f, cb.center().y + 40.0f};
    router.dispatchPointer(&root, midMove);
    guik::PointerEvent midUp{};
    midUp.kind = guik::PointerEventKind::Up;
    midUp.button = guik::PointerButton::Middle;
    midUp.pos = midMove.pos;
    router.dispatchPointer(&root, midUp);
    CHECK(canvas->pan().x == Catch::Approx(60.0f));
    CHECK(canvas->pan().y == Catch::Approx(40.0f));

    canvas->fitToViewport();
    CHECK(canvas->zoom() < 0.8f);
    CHECK(canvas->pan().x == Catch::Approx(0.0f));
    CHECK(canvas->pan().y == Catch::Approx(0.0f));
}
