#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "commands/ModifyPropertyCommand.h"
#include "commands/RemoveNodeCommand.h"
#include "core/DatabaseManager.h"
#include "core/ProjectManager.h"
#include "core/ProjectSerializer.h"
#include "e2e_harness.h"

TEST_CASE("Tier 1 E2E: legacy SQLite DB migration and full JSON v2.0.0 project round-trip", "[e2e][tier1]") {
    ds_e2e::AppDataOverrideGuard envGuard;

    ds_e2e::LegacyProjectSpec spec;
    spec.projectName = "Full Ecosystem Legacy";
    spec.presetNames = {"Main", "Warm"};
    spec.activePresetIndex = 0;
    spec.includeAll12FxNodes = true;
    spec.includeSynthContainer = true;
    spec.includeBuses = true;
    spec.includeModulatorsAndMacros = true;
    spec.includeNoteSequences = true;
    spec.includeAllUiComponents = true;

    const auto built = ds_e2e::buildLegacyProjectJsonV2(spec);
    REQUIRE_FALSE(built.jsonText.empty());
    REQUIRE(built.effectIdsBraced.size() == 12);
    REQUIRE(built.uiComponentIdsBraced.size() == 13);

    std::vector<int> insertedIds;
    std::string dbErr;
    REQUIRE(ds_e2e::createLegacyLibrariesDb(
        envGuard.librariesDbPath(),
        {
            {"Legacy Empty Thumb", "2026-01-01 10:00:00", "2026-01-02 12:00:00", "", true, built.jsonText},
            {"Minimal Project", "", "", "thumb.png", false, built.jsonText}
        },
        &insertedIds, &dbErr));
    REQUIRE(insertedIds.size() == 2);

    DatabaseManager db(envGuard.librariesDbPath());
    REQUIRE(db.initialize());
    const auto records = db.getProjects();
    REQUIRE(records.size() == 2);

    ProjectManager pm;
    REQUIRE(pm.loadProject(records[0].projectData, records[0].id));
    REQUIRE(pm.getCurrentProjectId() == records[0].id);
    REQUIRE(pm.getAllNodes().size() >= 14);
    REQUIRE(pm.getAllUiComponents().size() == 13);
    REQUIRE(pm.getPresetManager()->getPresetCount() == 2);
    REQUIRE(pm.getAudioState()->getGlobalLfos().size() == built.lfoIdsUnbraced.size());
    REQUIRE(pm.getAudioState()->getGlobalMacros().size() == built.macroIdsUnbraced.size());
    REQUIRE_FALSE(pm.getAudioState()->getNoteSequences().empty());

    // Round-trip save & reload
    const std::string savedJson = ProjectSerializer::saveProject(&pm);
    ProjectManager pmReloaded;
    REQUIRE(ProjectSerializer::loadProject(&pmReloaded, savedJson));
    REQUIRE(pmReloaded.getAllNodes().size() == pm.getAllNodes().size());
    REQUIRE(pmReloaded.getAllUiComponents().size() == pm.getAllUiComponents().size());

    // Creating a new project must reset currentProjectId to -1 and reset graph to Group 1 + MasterOutput
    pm.createNewProject("Brand New");
    REQUIRE(pm.getCurrentProjectId() == -1);
    REQUIRE(pm.getAllNodes().size() == 2);
    REQUIRE_FALSE(pm.getMasterNodeId().isNull());
    REQUIRE(pm.getAllUiComponents().empty());
}
