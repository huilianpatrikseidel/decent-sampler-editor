#include <catch2/catch_test_macros.hpp>

#include <array>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__linux__)
#include <cstdlib>
#endif

#include "audio/Vst3Host.h"
#include "common/PlatformPaths.h"
#include "common/Utf8.h"
#include "e2e_harness.h"

TEST_CASE("Tier 4 E2E: bundled VST3 plugins load, open guik embedded UIs, resize, process audio, and unload cleanly", "[e2e][tier4][vst3]") {
    const auto vstDir = ds_e2e::resolveBundledVst3Dir();
    if (vstDir.has_value()) {
        static constexpr std::array<const char*, 13> kPlugins = {
            "Chorus", "Compressor", "Delay", "Equalizer", "Filter", "Gain",
            "Phaser", "PitchShifter", "Reverb", "StereoSimulator", "WaveFolder",
            "WaveShaper", "BitCrusher"
        };

#if defined(_WIN32)
        HWND hostHwnd = CreateWindowExW(
            0, L"STATIC", L"DseVst3TestHost", WS_POPUP,
            0, 0, 720, 480, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        REQUIRE(hostHwnd != nullptr);
#elif defined(__linux__)
        const bool hasX11Display = (std::getenv("DISPLAY") != nullptr && std::getenv("DISPLAY")[0] != '\0');
#endif

        int loadedCount = 0;
        for (const char* name : kPlugins) {
            const std::string bundlePath = ds::joinPath(*vstDir, std::string(name) + ".vst3");
            if (!ds::fileExists(bundlePath) && !ds::isDirectory(bundlePath)) {
                continue;
            }
            Vst3Host host;
            INFO("Testing bundled guik-powered VST3 plugin: " << bundlePath);
            REQUIRE(host.loadPlugin(bundlePath));

#if defined(_WIN32)
            int w = 0, h = 0;
            REQUIRE(host.preferredUISize(w, h));
            CHECK(w >= 280);
            CHECK(h >= 160);
            REQUIRE(host.openUI(hostHwnd));
            host.resizeUI(w + 40, h + 20);
            host.closeUI();
#elif defined(__linux__)
            int w = 0, h = 0;
            REQUIRE(host.preferredUISize(w, h));
            CHECK(w >= 280);
            CHECK(h >= 160);
            if (hasX11Display) {
                REQUIRE(host.openStandaloneUI(name));
                host.pumpUIEvents();
                host.resizeUI(w + 40, h + 20);
                host.pumpUIEvents();
                host.closeUI();
            }
#endif

            std::vector<float> inL(128, 0.0f), inR(128, 0.0f), outL(128, 0.0f), outR(128, 0.0f);
            float* ins[2] = {inL.data(), inR.data()};
            float* outs[2] = {outL.data(), outR.data()};
            host.processAudio(ins, 2, outs, 2, 128);
            host.unloadPlugin();
            ++loadedCount;
        }
#if defined(_WIN32) || defined(__linux__) || defined(__APPLE__)
        CHECK(loadedCount == 13);
#endif
#ifdef _WIN32
        DestroyWindow(hostHwnd);
#endif
    } else {
        SUCCEED("Bundled VST3 directory not present in this configuration");
    }

    if (const auto presetPath = ds_e2e::resolveExamplePreset(ds_e2e::ExampleFixture::TheOnePipeOrgan)) {
        const auto xmlText = ds_e2e::readTextFile(*presetPath);
        REQUIRE(xmlText.has_value());
        CHECK(ds_e2e::XmlHelper::parse(*xmlText).has_value());
    }
}
