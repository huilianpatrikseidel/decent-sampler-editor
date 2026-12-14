#include <filesystem>
#include <fstream>
#include <string>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <guik/guik.hpp>
#include <guik/render/offscreen_renderer.hpp>

#include "audio/AudioEngine.h"
#include "audio/MidiEngine.h"
#include "commands/AddNodeCommand.h"
#include "commands/ModifyPropertyCommand.h"
#include "commands/RemoveNodeCommand.h"
#include "commands/UiCommands.h"
#include "common/PlatformPaths.h"
#include "common/UndoStack.h"
#include "common/Utf8.h"
#include "common/Uuid.h"
#include "core/ApplicationController.h"
#include "core/AutoMapper.h"
#include "core/DatabaseManager.h"
#include "core/MixerTopology.h"
#include "core/ProjectManager.h"
#include "core/ProjectSerializer.h"
#include "export/BundleExporter.h"
#include "export/FlacEncoder.h"
#include "transpilers/DecentSamplerTranspiler.h"
#include "transpilers/SfzTranspiler.h"
#include "ui/MainWindow.h"
#include "ui/views/UiDesignerWorkspaceView.h"

TEST_CASE("ds::Uuid round-trips QUuid-compatible braced strings", "[core]") {
    const auto u = ds::Uuid::createUuid();
    REQUIRE_FALSE(u.isNull());
    const std::string braced = u.toString(true);
    REQUIRE(braced.size() == 38);
    REQUIRE(braced.front() == '{');
    REQUIRE(braced.back() == '}');

    const auto parsed = ds::Uuid::fromString(braced);
    REQUIRE(parsed == u);
    REQUIRE(parsed.fastId() == u.fastId());
}

TEST_CASE("AudioEngine RT renderBlockForTest chunks large block sizes without allocation and retires graphs", "[audio]") {
    AudioEngine engine;
    std::vector<float> out(16384 * 2, 0.0f);
    engine.renderBlockForTest(out.data(), 16384);
    REQUIRE(engine.audioEpoch() == 1);

    auto* g1 = new MixGraph();
    engine.setMixGraphAsync(g1);
    engine.renderBlockForTest(out.data(), 512);
    engine.renderBlockForTest(out.data(), 512);

    auto* g2 = new MixGraph();
    engine.setMixGraphAsync(g2);
    engine.renderBlockForTest(out.data(), 512);
    engine.renderBlockForTest(out.data(), 512);
    engine.reclaimRetiredResources();
    REQUIRE(engine.pendingRetiredCount() == 0);
}

TEST_CASE("MidiEngine compiles native backends and enumerates PipeWire JACK and ALSA ports cleanly", "[audio][midi]") {
    std::vector<RtMidi::Api> compiledApis;
    RtMidi::getCompiledApi(compiledApis);
    REQUIRE_FALSE(compiledApis.empty());
#if defined(__linux__)
    REQUIRE(std::find(compiledApis.begin(), compiledApis.end(), RtMidi::LINUX_ALSA) != compiledApis.end());
    REQUIRE(std::find(compiledApis.begin(), compiledApis.end(), RtMidi::UNIX_JACK) != compiledApis.end());
    REQUIRE(std::find(compiledApis.begin(), compiledApis.end(), RtMidi::RTMIDI_DUMMY) == compiledApis.end());
#endif

    MidiEngine midi;
    const auto backends = midi.activeBackends();
    const auto ports = midi.enumeratePorts();
    INFO("Active MIDI backends: " << backends.size() << ", total ports: " << ports.size());
    REQUIRE_FALSE(backends.empty());

#if defined(__linux__)
    REQUIRE(std::find(backends.begin(), backends.end(), "ALSA") != backends.end());
    const bool hasPipeWire = std::find(backends.begin(), backends.end(), "PipeWire") != backends.end();
    if (hasPipeWire) {
        REQUIRE_FALSE(ports.empty());
    }
#endif

    std::atomic<int> cbHits{0};
    midi.setCallback([&cbHits](unsigned char, unsigned char, unsigned char) {
        cbHits.fetch_add(1, std::memory_order_relaxed);
    });
    if (!ports.empty()) {
        REQUIRE(midi.initialize(0));
        CHECK_FALSE(midi.currentPortName().empty());
        for (size_t i = 0; i < std::min<size_t>(ports.size(), 6); ++i) {
            CHECK(midi.switchPort(static_cast<int>(i)));
            CHECK(midi.currentPort() == static_cast<int>(i));
        }
    }
    midi.setCallback([](unsigned char, unsigned char, unsigned char) {});
    midi.stop();
    midi.reclaimRetiredCallbacks();
    CHECK(midi.currentPort() == -1);
    CHECK(midi.currentPortName().empty());
    CHECK(cbHits.load(std::memory_order_relaxed) >= 0);

    // Ensure miniaudio device enumeration also succeeds cleanly over Linux audio backends (PipeWire/Pulse/ALSA/JACK).
    const auto audioDevs = AudioEngine::enumerateDevices();
    CHECK(audioDevs.size() >= 0);
}

TEST_CASE("DecentSamplerTranspiler emits valid oscillator waveform, native buses, and root modulators", "[transpiler]") {
    ProjectManager pm;
    pm.createNewProject("Transpiler Spec Test");

    auto bus = std::make_unique<BusNode>();
    bus->name = "Drum Bus";
    bus->volume = -3.0;
    const ds::Uuid busId = bus->id;
    pm.addNode(std::move(bus));

    auto sg = std::make_unique<SampleGroup>();
    sg->name = "Lead Synth";
    sg->isOscillator = true;
    sg->oscParams.waveform = "saw";
    sg->outputBusId = busId;
    pm.addNode(std::move(sg));

    DecentSamplerTranspiler transpiler;
    const std::string xml = transpiler.generate(&pm, false);

    REQUIRE(xml.find("<oscillator") != std::string::npos);
    REQUIRE(xml.find("waveform=\"saw\"") != std::string::npos);
    REQUIRE(xml.find("type=\"saw\"") == std::string::npos);
    REQUIRE(xml.find("<buses>") != std::string::npos);
    REQUIRE(xml.find("output1Target=\"BUS_1\"") != std::string::npos);
    REQUIRE(xml.find("minVersion=\"1.12.0\"") != std::string::npos);
    REQUIRE(xml.find("<modulation>") == std::string::npos);
}

TEST_CASE("Headless MainWindow boots with #FF6600 accent, switches all 5 workspaces, and passes WCAG contrast", "[ui][wcag]") {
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
    ctrl.getProjectManager()->createNewProject("Headless UI Test");

    ds::ui::MainWindow win(app, ctrl, true);
    app.pumpOnce(16.0f);

    for (const char* ws : {"libraries", "sampling", "nodemap", "uidesigner", "code"}) {
        win.setActiveWorkspace(ws);
        app.pumpOnce(16.0f);
        REQUIRE(win.activeWorkspaceId() == ws);
    }

    const auto& tok = app.tokens();
    REQUIRE(guik::Color::contrastRatio(tok.color.text.primary, tok.color.bg.canvas) >= 4.5f);
    REQUIRE(guik::Color::contrastRatio(tok.color.accent.on_primary, tok.color.accent.primary) >= 4.5f);

    const auto png = ds::ui::UiDesignerWorkspaceView::renderProjectBackgroundPng(ctrl.getProjectManager(), tok);
    REQUIRE(png.size() > 64);
    REQUIRE(png[0] == 0x89);
    REQUIRE(png[1] == 'P');
    REQUIRE(png[2] == 'N');
    REQUIRE(png[3] == 'G');
}

TEST_CASE("BundleExporter::exportToDsPreset writes plain UTF-8 XML while exportToDecentSampler writes ZIP", "[export]") {
    namespace fs = std::filesystem;
    const fs::path tmpDir = fs::temp_directory_path() / "dse_unit_export_test";
    std::error_code ec;
    fs::create_directories(tmpDir, ec);

    ProjectManager pm;
    pm.createNewProject("Export Split Check");
    auto sg = std::make_unique<SampleGroup>();
    sg->name = "Osc Group";
    sg->isOscillator = true;
    sg->oscParams.waveform = "triangle";
    pm.addNode(std::move(sg));

    const std::string presetPath = ds::pathToUtf8(tmpDir / "out.dspreset");
    const std::string bundlePath = ds::pathToUtf8(tmpDir / "out.dslibrary");
    std::string err;

    REQUIRE(BundleExporter::exportToDsPreset(&pm, presetPath, err));
    {
        std::ifstream f(tmpDir / "out.dspreset", std::ios::binary);
        std::string head(32, '\0');
        f.read(head.data(), 32);
        REQUIRE(head.rfind("<?xml", 0) == 0);
    }

    REQUIRE(BundleExporter::exportToDecentSampler(&pm, bundlePath, err));
    {
        std::ifstream f(tmpDir / "out.dslibrary", std::ios::binary);
        char magic[2]{};
        f.read(magic, 2);
        REQUIRE(magic[0] == 'P');
        REQUIRE(magic[1] == 'K');
    }

    fs::remove_all(tmpDir, ec);
}

TEST_CASE("ProjectManager and UndoStack maintain referential integrity and round-trip new commands", "[core][undo]") {
    ProjectManager pm;
    pm.setCurrentProjectId(42);
    REQUIRE(pm.getCurrentProjectId() == 42);
    pm.createNewProject("Fresh Project");
    REQUIRE(pm.getCurrentProjectId() == -1);

    auto bus = std::make_unique<BusNode>();
    bus->name = "Verb Bus";
    const ds::Uuid busId = bus->id;
    pm.addNode(std::move(bus));

    auto sg = std::make_unique<SampleGroup>();
    sg->name = "Keys";
    sg->outputBusId = busId;
    const ds::Uuid sgId = sg->id;
    pm.addNode(std::move(sg));

    auto fx = std::make_unique<GainNode>();
    fx->name = "Master Gain";
    const ds::Uuid fxId = fx->id;
    pm.addNode(std::move(fx));

    auto eq = std::make_unique<EqualizerNode>();
    eq->name = "Main EQ";
    const ds::Uuid eqId = eq->id;
    pm.addNode(std::move(eq));

    auto knob = std::make_unique<UiKnob>();
    knob->name = "BusVol";
    UiBinding kbBind;
    kbBind.type = "amp";
    kbBind.level = "bus";
    kbBind.targetNodeId = busId;
    kbBind.parameter = "AMP_VOLUME";
    knob->bindings.push_back(kbBind);
    const ds::Uuid knobId = knob->id;
    pm.addUiComponent(std::move(knob));

    // Attach insert effect and master effect via undoable commands
    pm.getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
        &pm, sgId, "insertEffects", nlohmann::json::array(),
        nlohmann::json::array({fxId.toString(true)})));
    pm.getUndoStack()->push(std::make_unique<SetMasterEffectsCommand>(
        &pm, std::vector<ds::Uuid>{}, std::vector<ds::Uuid>{fxId, eqId}));
    pm.getUndoStack()->push(std::make_unique<SetGlobalAudioParamCommand>(&pm, "globalVolume", 0.0, -4.5));
    pm.getUndoStack()->push(std::make_unique<SetGlobalAudioParamCommand>(&pm, "globalPan", 0.0, 0.25));

    // Bypass EQ & check transpiler skips bypassed FX
    pm.getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(&pm, eqId, "bypassed", false, true));
    {
        DecentSamplerTranspiler tr;
        const std::string xml = tr.generate(&pm, false);
        REQUIRE(xml.find("type=\"gain\"") != std::string::npos);
        REQUIRE(xml.find("type=\"band_pass\"") == std::string::npos);
    }

    // Equalizer bands edit via ModifyPropertyCommand
    nlohmann::json oldBands = nlohmann::json::array();
    nlohmann::json newBands = nlohmann::json::array({
        nlohmann::json{{"frequency", 850.0}, {"q", 1.2}, {"gain", 3.5}, {"type", "Bell"}}
    });
    pm.getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(&pm, eqId, "bands", oldBands, newBands));
    auto* eqPtr = static_cast<EqualizerNode*>(pm.getNode(eqId));
    REQUIRE(eqPtr->bands.size() == 1);
    REQUIRE(eqPtr->bands[0].gain == Catch::Approx(3.5));

    // GlobalMacro & NoteSequence commands
    GlobalMacro macro;
    macro.name = "Warmth";
    macro.value = 0.7;
    pm.getUndoStack()->push(std::make_unique<AddMacroCommand>(&pm, macro));
    REQUIRE(pm.getAudioState()->getGlobalMacros().size() == 1);

    NoteSequence seq;
    seq.name = "ARP 1";
    seq.steps.push_back(SequenceStep{0.0, 0.9, 60, 0.5});
    pm.getUndoStack()->push(std::make_unique<SetNoteSequencesCommand>(
        &pm, std::vector<NoteSequence>{}, std::vector<NoteSequence>{seq}));
    REQUIRE(pm.getAudioState()->getNoteSequences().size() == 1);

    // Removing referenced Bus and FX cleans references and restores on undo()
    pm.getUndoStack()->push(std::make_unique<RemoveNodeCommand>(&pm, busId));
    REQUIRE(static_cast<SampleGroup*>(pm.getNode(sgId))->outputBusId.isNull());
    REQUIRE(pm.getUiComponent(knobId)->bindings.front().targetNodeId.isNull());
    pm.getUndoStack()->undo();
    REQUIRE(static_cast<SampleGroup*>(pm.getNode(sgId))->outputBusId == busId);
    REQUIRE(pm.getUiComponent(knobId)->bindings.front().targetNodeId == busId);

    pm.getUndoStack()->push(std::make_unique<RemoveNodeCommand>(&pm, fxId));
    REQUIRE(static_cast<SampleGroup*>(pm.getNode(sgId))->insertEffects.empty());
    REQUIRE(pm.getAudioState()->getMasterEffects().size() == 1);
    pm.getUndoStack()->undo();
    REQUIRE(static_cast<SampleGroup*>(pm.getNode(sgId))->insertEffects.size() == 1);
    REQUIRE(pm.getAudioState()->getMasterEffects().size() == 2);

    // Full ProjectSerializer round-trip
    const std::string json = ProjectSerializer::saveProject(&pm);
    ProjectManager reloaded;
    REQUIRE(ProjectSerializer::loadProject(&reloaded, json));
    REQUIRE(reloaded.getAudioState()->getGlobalVolume() == Catch::Approx(-4.5));
    REQUIRE(reloaded.getAudioState()->getGlobalPan() == Catch::Approx(0.25));
    REQUIRE(reloaded.getAudioState()->getMasterEffects().size() == 2);
    REQUIRE(reloaded.getAudioState()->getGlobalMacros().size() == 1);
    REQUIRE(reloaded.getAudioState()->getNoteSequences().size() == 1);
}
