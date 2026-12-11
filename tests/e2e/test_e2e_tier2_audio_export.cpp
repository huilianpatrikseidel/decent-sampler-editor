#include <catch2/catch_test_macros.hpp>

#include <guik/guik.hpp>
#include <guik/render/offscreen_renderer.hpp>

#include "audio/AudioEngine.h"
#include "core/ProjectManager.h"
#include "e2e_harness.h"
#include "export/BundleExporter.h"
#include "export/FlacEncoder.h"
#include "ui/views/UiDesignerWorkspaceView.h"

TEST_CASE("Tier 2 E2E: FlacEncoder, .dspreset XML, .dslibrary ZIP bundle, SFZ, and RT AudioEngine", "[e2e][tier2]") {
    ds_e2e::TempDir tmp;

    // 1. Synthetic WAV fixtures & FlacEncoder checks
    const std::string wav16Path = tmp.filePath("samples/piano_c4.wav");
    ds_e2e::WavSpec spec16;
    spec16.sampleRate = 44100;
    spec16.channels = 2;
    spec16.frames = 4096;
    spec16.format = ds_e2e::WavFormat::Pcm16;
    spec16.mode = ds_e2e::WavSignalMode::MixedFlacCoverage;
    REQUIRE(ds_e2e::writePcmWav(wav16Path, spec16));
    REQUIRE(FlacEncoder::canEncode(wav16Path));

    std::vector<uint8_t> flacBytes;
    REQUIRE(FlacEncoder::encodeFile(wav16Path, flacBytes));
    REQUIRE(flacBytes.size() > 32);
    REQUIRE(flacBytes[0] == 'f');
    REQUIRE(flacBytes[1] == 'L');
    REQUIRE(flacBytes[2] == 'a');
    REQUIRE(flacBytes[3] == 'C');

    // Reject 32-bit float WAVs gracefully
    const std::string wavFloatPath = tmp.filePath("samples/bad_f32.wav");
    ds_e2e::WavSpec specF32 = spec16;
    specF32.format = ds_e2e::WavFormat::Float32;
    REQUIRE(ds_e2e::writePcmWav(wavFloatPath, specF32));
    REQUIRE_FALSE(FlacEncoder::canEncode(wavFloatPath));

    // 2. Build project with SampleGroup + Oscillator + Bus + Gain FX + UI Background Label
    ProjectManager pm;
    pm.createNewProject("Tier2 Studio Instrument");

    auto bus = std::make_unique<BusNode>();
    bus->name = "Strings Bus";
    const ds::Uuid busId = bus->id;
    pm.addNode(std::move(bus));

    auto sg = std::make_unique<SampleGroup>();
    sg->name = "Piano Layer";
    sg->volume = -6.0;
    sg->outputBusId = busId;
    Zone z;
    z.samplePath = wav16Path;
    z.rootNote = 60;
    z.loNote = 48;
    z.hiNote = 72;
    sg->zones.push_back(z);
    pm.addNode(std::move(sg));

    auto osc = std::make_unique<SampleGroup>();
    osc->name = "Sub Osc";
    osc->isOscillator = true;
    osc->oscParams.waveform = "square";
    pm.addNode(std::move(osc));

    auto gainFx = std::make_unique<GainNode>();
    gainFx->name = "Trim";
    gainFx->level = -3.0;
    const ds::Uuid gainId = gainFx->id;
    pm.addNode(std::move(gainFx));
    pm.getAudioState()->setMasterEffects({gainId});

    auto lbl = std::make_unique<UiLabel>();
    lbl->name = "TitleLabel";
    lbl->text = "Tier 2";
    pm.addUiComponent(std::move(lbl));

    // Rasterize background using guik::OffscreenSdfRenderer
    guik::ApplicationContext app({
        .initial_theme = guik::ThemePreset::DarkStudio,
        .accent_color = guik::Color::fromHex("#FF6600"),
        .headless = true,
    });
    const guik::ThemeTokens theme = app.tokens();
    BundleExporter::setRasterizer([&theme](const ProjectManager* proj) {
        return ds::ui::UiDesignerWorkspaceView::renderProjectBackgroundPng(proj, theme);
    });

    // 3. Export plain XML .dspreset
    const std::string presetOut = tmp.filePath("export/instrument.dspreset");
    std::string err;
    REQUIRE(BundleExporter::exportToDsPreset(&pm, presetOut, err));
    const auto presetXml = ds_e2e::readTextFile(presetOut);
    REQUIRE(presetXml.has_value());
    auto xmlDoc = ds_e2e::XmlHelper::parse(*presetXml);
    REQUIRE(xmlDoc.has_value());
    const auto* oscEl = xmlDoc->findFirst("oscillator");
    REQUIRE(oscEl != nullptr);
    CHECK(oscEl->attr("waveform") == std::optional<std::string_view>("square"));
    const auto* fxEl = xmlDoc->findFirst("effect");
    REQUIRE(fxEl != nullptr);
    CHECK(fxEl->attrPrecedes("levelUnit", "level"));

    // 4. Export .dslibrary ZIP bundle and inspect contents
    const std::string bundleOut = tmp.filePath("export/instrument.dslibrary");
    REQUIRE(BundleExporter::exportToDecentSampler(&pm, bundleOut, err));

    ds_e2e::ZipInspector zip;
    REQUIRE(zip.openFile(bundleOut));
    REQUIRE(zip.validateArchive());
    const auto xmlEntries = zip.findBySuffix(".dspreset");
    REQUIRE_FALSE(xmlEntries.empty());
    const auto innerXmlText = zip.readEntryText(xmlEntries.front());
    REQUIRE(innerXmlText.has_value());
    auto innerDoc = ds_e2e::XmlHelper::parse(*innerXmlText);
    REQUIRE(innerDoc.has_value());
    std::string offendingPath;
    CHECK(ds_e2e::XmlHelper::validateBundleHasNoAbsolutePaths(*innerDoc, &offendingPath));

    const auto pngEntries = zip.findBySuffix(".png");
    if (!pngEntries.empty()) {
        const auto pngBytes = zip.readEntryBytes(pngEntries.front());
        REQUIRE(pngBytes.has_value());
        CHECK(ds_e2e::PngValidator::validateMemory(*pngBytes).valid);
    }
    zip.close();
    BundleExporter::setRasterizer({});

    // 5. Export SFZ
    const std::string sfzOut = tmp.filePath("export/instrument.sfz");
    REQUIRE(BundleExporter::exportToSfz(&pm, sfzOut, err));
    const auto sfzText = ds_e2e::readTextFile(sfzOut);
    REQUIRE(sfzText.has_value());
    CHECK(sfzText->find("<region>") != std::string::npos);

    // 6. AudioEngine RT render & resource reclamation
    AudioEngine engine;
    std::vector<float> buf(4096 * 2, 0.0f);
    engine.renderBlockForTest(buf.data(), 4096);
    engine.reclaimRetiredResources();
    REQUIRE(engine.pendingRetiredCount() == 0);
}
