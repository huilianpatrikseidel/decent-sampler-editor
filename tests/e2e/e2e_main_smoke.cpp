#include <catch2/catch_test_macros.hpp>

#include "e2e_harness.h"

TEST_CASE("E2E harness smoke test: headless UI, synthetic fixtures, PNG & XML helpers", "[e2e][harness]") {
    ds_e2e::TempDir tmp;

    // 1. Synthetic WAV & PNG creation + PNG validation
    const std::string wavPath = tmp.filePath("samples/sine_440.wav");
    ds_e2e::WavSpec wavSpec;
    wavSpec.sampleRate = 44100;
    wavSpec.channels = 2;
    wavSpec.frames = 1024;
    wavSpec.format = ds_e2e::WavFormat::Pcm16;
    wavSpec.mode = ds_e2e::WavSignalMode::Sine;
    REQUIRE(ds_e2e::writePcmWav(wavPath, wavSpec));

    const std::string pngPath = tmp.filePath("images/panel.png");
    REQUIRE(ds_e2e::writePngFile(pngPath, 32, 32, 255, 102, 0, 255));
    const auto pngRes = ds_e2e::PngValidator::validateFile(pngPath);
    CHECK(pngRes.valid);
    CHECK(pngRes.width == 32);
    CHECK(pngRes.height == 32);
    CHECK(pngRes.allCrcsValid);

    // 2. Order-preserving XML validation
    const std::string xml =
        R"(<?xml version="1.0" encoding="UTF-8"?>)"
        R"(<DecentSampler minVersion="1.12.0"><effects><effect type="gain" levelUnit="decibels" level="-6.0"/></effects></DecentSampler>)";
    std::string xmlErr;
    auto doc = ds_e2e::XmlHelper::parse(xml, &xmlErr);
    REQUIRE(doc.has_value());
    const auto* fx = doc->findFirst("effect");
    REQUIRE(fx != nullptr);
    CHECK(fx->attrPrecedes("levelUnit", "level"));
    CHECK(ds_e2e::XmlHelper::validateBundleHasNoAbsolutePaths(*doc));

    // 3. Headless UI harness + WCAG 2.1 AA+ token audit with #FF6600 accent
    ds_e2e::HeadlessUiHarness ui;
    auto* win = ui.createWindow("e2e smoke", {640, 360});
    REQUIRE(win != nullptr);
    const auto stats = ui.render(*win);
    CHECK(stats.sdf_primitives > 0);
    ds_e2e::HeadlessUiHarness::requireWcagCompliant(ui.app().tokens());
}
