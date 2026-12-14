#include <catch2/catch_test_macros.hpp>

#include "commands/AddNodeCommand.h"
#include "commands/ModifyPropertyCommand.h"
#include "commands/RemoveNodeCommand.h"
#include "commands/UiCommands.h"
#include "common/I18n.h"
#include "core/ApplicationController.h"
#include "e2e_harness.h"
#include "transpilers/DecentSamplerTranspiler.h"
#include "ui/MainWindow.h"

TEST_CASE("Tier 3 E2E: Headless MainWindow workspaces, themes/WCAG, i18n, and UAF stress", "[e2e][tier3][ui][wcag]") {
    ds_e2e::AppDataOverrideGuard envGuard(false);
    ds_e2e::HeadlessUiHarness ui({
        .initialTheme = guik::ThemePreset::DarkStudio,
        .accentColor = guik::Color::fromRgba8(255, 102, 0, 255),
        .locale = "en-US",
        .taskPoolWorkers = 0,
    });

    ApplicationController ctrl(nullptr);
    ctrl.getProjectManager()->createNewProject("Headless E2E Instrument");

    ds::ui::MainWindow win(ui.app(), ctrl, true);
    ui.pumpFrames(2);

    // 1. Switch across all 5 workspaces and render pixels
    for (const char* ws : {"libraries", "sampling", "nodemap", "uidesigner", "code"}) {
        win.setActiveWorkspace(ws);
        ui.pumpFrames(1);
        const auto stats = ui.render(*win.window());
        CHECK(stats.sdf_primitives > 0);
        CHECK(win.activeWorkspaceId() == ws);
    }

    // 2. WCAG audit across all 3 theme presets with #FF6600 accent
    for (guik::ThemePreset preset :
         {guik::ThemePreset::DarkStudio, guik::ThemePreset::LightDaylight, guik::ThemePreset::HighContrastDark}) {
        ui.switchTheme(preset, false);
        ui.pumpFrames(1);
        ds_e2e::HeadlessUiHarness::requireWcagCompliant(ui.app().tokens());
    }
    ui.switchTheme(guik::ThemePreset::DarkStudio, false);

    // 3. Live runtime localization switch (en-US -> pt-BR -> en-US)
    ds::I18n::instance().setLanguage("pt-BR");
    win.refreshLocalizedChrome();
    ui.pumpFrames(2);
    CHECK(ds::tr("Workspace", "Sampling") == "Amostragem");
    ds::I18n::instance().setLanguage("en-US");
    win.refreshLocalizedChrome();
    ui.pumpFrames(2);
    CHECK(ds::tr("Workspace", "Sampling") == "Sampling");

    // 4. UAF regression test: mutate SampleGroup, FX, UI component, Macro, and NoteSequence while panels are live
    auto* pm = ctrl.getProjectManager();
    auto* undo = pm->getUndoStack();

    auto sg = std::make_unique<SampleGroup>();
    sg->name = "Lead";
    const ds::Uuid sgId = sg->id;
    undo->push(std::make_unique<AddNodeCommand>(pm, std::move(sg), Point2D{100.0, 100.0}));
    win.selection().selectNode(sgId);
    ui.pumpFrames(2);

    auto rev = std::make_unique<ReverbNode>();
    rev->name = "Hall Reverb";
    const ds::Uuid revId = rev->id;
    undo->push(std::make_unique<AddNodeCommand>(pm, std::move(rev), Point2D{320.0, 100.0}));
    undo->push(std::make_unique<SetMasterEffectsCommand>(
        pm, std::vector<ds::Uuid>{}, std::vector<ds::Uuid>{revId}));
    win.selection().selectNode(revId);
    ui.pumpFrames(2);

    undo->push(std::make_unique<ModifyPropertyCommand>(pm, sgId, "volume", 0.0, -5.0));
    undo->push(std::make_unique<ModifyPropertyCommand>(pm, revId, "size", 0.5, 0.85));
    ui.pumpFrames(2);

    auto knob = std::make_unique<UiKnob>();
    knob->name = "ReverbSize";
    UiBinding revBind;
    revBind.type = "effect";
    revBind.level = "instrument";
    revBind.position = 0;
    revBind.parameter = "FX_REVERB_WET_LEVEL";
    revBind.targetNodeId = revId;
    knob->bindings.push_back(revBind);
    const ds::Uuid knobId = knob->id;
    undo->push(std::make_unique<AddUiComponentCommand>(pm, std::move(knob)));
    win.selection().selectUiComponent(knobId);
    ui.pumpFrames(2);

    GlobalMacro macro;
    macro.name = "Space";
    macro.value = 0.6;
    undo->push(std::make_unique<AddMacroCommand>(pm, macro));
    ui.pumpFrames(2);

    NoteSequence seq;
    seq.name = "MainSeq";
    seq.steps.push_back(SequenceStep{0.0, 1.0, 60, 0.5});
    undo->push(std::make_unique<SetNoteSequencesCommand>(
        pm, std::vector<NoteSequence>{}, std::vector<NoteSequence>{seq}));
    ui.pumpFrames(2);

    DecentSamplerTranspiler tr;
    const std::string xml = tr.generate(pm, false);
    CHECK(xml.find("<noteSequences>") != std::string::npos);

    // Undo and redo rapidly while flushing deferred UI posts (must not dereference freed widgets)
    undo->push(std::make_unique<RemoveNodeCommand>(pm, revId));
    ui.pumpFrames(2);
    undo->undo();
    ui.pumpFrames(2);
    undo->redo();
    ui.pumpFrames(2);
    const auto stats = ui.render(*win.window());
    CHECK(stats.sdf_primitives > 0);
}
