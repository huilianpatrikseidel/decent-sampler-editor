#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <guik/guik.hpp>

#include "common/UiDispatcher.h"

namespace ds_e2e {

// ---------------------------------------------------------------------------
// Filesystem & AppData Test Isolation
// ---------------------------------------------------------------------------
struct TempDir {
    std::string path; // UTF-8 forward-slash normalized

    TempDir();
    ~TempDir();

    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
    TempDir(TempDir&&) = delete;
    TempDir& operator=(TempDir&&) = delete;

    [[nodiscard]] std::string filePath(std::string_view rel) const;
    [[nodiscard]] std::string ensureSubdir(std::string_view rel) const;
};

class AppDataOverrideGuard {
public:
    explicit AppDataOverrideGuard(bool reloadSettings = true);
    explicit AppDataOverrideGuard(const std::string& customDir, bool reloadSettings = true);
    ~AppDataOverrideGuard();

    AppDataOverrideGuard(const AppDataOverrideGuard&) = delete;
    AppDataOverrideGuard& operator=(const AppDataOverrideGuard&) = delete;
    AppDataOverrideGuard(AppDataOverrideGuard&&) = delete;
    AppDataOverrideGuard& operator=(AppDataOverrideGuard&&) = delete;

    [[nodiscard]] const std::string& rootDir() const noexcept { return m_root; }
    [[nodiscard]] std::string librariesDbPath() const;   // <rootDir>/Databases/Libraries/libraries.db
    [[nodiscard]] std::string projectsPoolDir() const;   // <rootDir>/Databases/Libraries/Projects
    [[nodiscard]] std::string settingsJsonPath() const;  // <rootDir>/settings.json

private:
    void install(const std::string& dir, bool reloadSettings);

    std::unique_ptr<TempDir> m_ownedTemp;
    std::string m_root;
    std::string m_prevOverride;
    std::optional<std::string> m_prevEnvAppData;
    bool m_reloadSettings{true};
};

// ---------------------------------------------------------------------------
// Synthetic Audio, Binary & Image Fixtures
// ---------------------------------------------------------------------------
enum class WavFormat : uint8_t {
    Pcm8 = 0,        // formatTag=1, unsigned 8-bit biased +128
    Pcm16,           // formatTag=1, signed LE 16-bit
    Pcm24,           // formatTag=1, signed LE 24-bit (3 bytes/sample)
    Pcm32,           // formatTag=1, signed LE 32-bit int (rejected by FlacEncoder)
    Float32,         // formatTag=3 (IEEE float), LE 32-bit float (rejected by FlacEncoder)
    ExtensiblePcm16  // formatTag=0xFFFE, 40-byte fmt chunk with KSDATAFORMAT_SUBTYPE_PCM
};

enum class WavSignalMode : uint8_t {
    Silence = 0,       // all zeros (FLAC CONSTANT subframe; YIN unpitched failure)
    Sine,              // deterministic sine at freqHz (YIN pitch & loop SAD tests)
    Impulse,           // 1.0 at impulseOffset, 0.0 elsewhere (Convolution IR)
    Square,            // hard square wave at freqHz
    Saw,               // rising sawtooth at freqHz
    Noise,             // deterministic LCG noise (FLAC VERBATIM subframe)
    MixedFlacCoverage, // 25% silence + 25% 220 Hz sine + 50% LCG noise; stereo R = L/2 + 7
    LinearRamp         // linear -1..+1 ramp across frames
};

struct WavSpec {
    int sampleRate = 44100;
    int channels = 1;
    int frames = 4096;
    WavFormat format = WavFormat::Pcm16;
    WavSignalMode mode = WavSignalMode::Sine;
    double freqHz = 440.0;
    double amplitude = 0.8;
    int impulseOffset = 0;
    uint32_t seed = 12345u;
};

bool writePcmWav(const std::string& path, const WavSpec& spec,
                 std::vector<int32_t>* outRightAlignedIntSamples = nullptr);

bool writeFileBytes(const std::string& path, std::span<const uint8_t> bytes);
bool writeTextFile(const std::string& path, std::string_view text);
[[nodiscard]] std::optional<std::vector<uint8_t>> readFileBytes(const std::string& path);
[[nodiscard]] std::optional<std::string> readTextFile(const std::string& path);

bool writePngFile(const std::string& path, int width = 64, int height = 64,
                  uint8_t r = 255, uint8_t g = 102, uint8_t b = 0, uint8_t a = 255);
bool writePngRgba(const std::string& path, int width, int height,
                  std::span<const uint8_t> rgbaPixels);
bool writeFilmstripPng(const std::string& path, int frameW, int frameH,
                       int numFrames, bool vertical = true);

// ---------------------------------------------------------------------------
// Legacy SQLite libraries.db & JSON v2.0.0 Builders
// ---------------------------------------------------------------------------
struct LegacyDbProjectRow {
    std::string name;
    std::string createdAt;     // empty => SQLite CURRENT_TIMESTAMP; else 'YYYY-MM-DD HH:MM:SS'
    std::string modifiedAt;    // empty => SQLite CURRENT_TIMESTAMP; else 'YYYY-MM-DD HH:MM:SS'
    std::string thumbnailPath; // SQL NULL when nullThumbnail == true
    bool nullThumbnail = false;
    std::string projectData;
};

bool createLegacyLibrariesDb(const std::string& dbPath,
                             const std::vector<LegacyDbProjectRow>& rows,
                             std::vector<int>* outInsertedIds = nullptr,
                             std::string* outError = nullptr);

struct LegacyProjectSpec {
    std::string projectName = "Legacy Test Project";
    int activePresetIndex = 0;
    std::vector<std::string> presetNames = {"Default"};
    bool omitOptionalNewFields = false;
    bool includeAll12FxNodes = false;
    bool includeSynthContainer = false;
    bool includeBuses = false;
    bool includeModulatorsAndMacros = false;
    bool includeNoteSequences = false;
    bool includeAllUiComponents = false;
    std::string samplePath = "Samples/tone.wav";
    std::string irPath;
    std::string wavetablePath;
    std::string filmstripPath;
    std::string buttonOnPath;
    std::string buttonOffPath;
    std::string uiImagePath;
};

struct LegacyProjectResult {
    std::string jsonText;
    std::vector<std::string> groupIdsBraced;
    std::vector<std::string> busIdsUnbraced;
    std::vector<std::string> effectIdsBraced;
    std::vector<std::string> lfoIdsUnbraced;
    std::vector<std::string> macroIdsUnbraced;
    std::vector<std::string> uiComponentIdsBraced;
    std::string synthContainerIdUnbraced;
};

[[nodiscard]] LegacyProjectResult buildLegacyProjectJsonV2(const LegacyProjectSpec& spec);

// ---------------------------------------------------------------------------
// Headless UI, Offscreen Rendering & WCAG 2.1 AA+ Harness
// ---------------------------------------------------------------------------
struct HeadlessUiConfig {
    guik::ThemePreset initialTheme = guik::ThemePreset::DarkStudio;
    guik::Color accentColor = guik::Color::fromRgba8(255, 102, 0, 255); // #FF6600
    std::string locale = "en-US";
    size_t taskPoolWorkers = 0;
};

struct WcagCheckResult {
    bool passed = true;
    std::vector<guik::WcagAuditFailure> failures;
};

class HeadlessUiHarness {
public:
    explicit HeadlessUiHarness(const HeadlessUiConfig& cfg = {});
    ~HeadlessUiHarness();

    HeadlessUiHarness(const HeadlessUiHarness&) = delete;
    HeadlessUiHarness& operator=(const HeadlessUiHarness&) = delete;

    [[nodiscard]] guik::ApplicationContext& app() noexcept { return app_; }
    [[nodiscard]] guik::OffscreenSdfRenderer& renderer() noexcept { return *offscreen_; }
    [[nodiscard]] ds::ManualUiDispatcher& dispatcher() noexcept { return dispatcher_; }

    guik::Window* createWindow(std::string title, guik::Vec2I size = {1280, 800});
    guik::SplashWindow* createSplash(const guik::SplashWindowDesc& desc);
    guik::DialogWindow* createDialog(const guik::DialogWindowDesc& desc);

    void pumpFrames(int count = 1, float dtMs = 16.0f);
    void settleAnimations(int maxFrames = 60, float dtMs = 16.0f);

    template <typename Pred>
    bool pumpUntil(Pred&& pred, int timeoutMs = 10000, float dtMs = 16.0f) {
        const auto deadline =
            std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
        for (;;) {
            pumpFrames(1, dtMs);
            if (pred()) {
                return true;
            }
            if (std::chrono::steady_clock::now() >= deadline) {
                return false;
            }
        }
    }

    guik::FrameStats render(guik::Window& win);
    [[nodiscard]] std::vector<uint8_t> copyPixels(const guik::Window& win,
                                                  int32_t& outW, int32_t& outH) const;
    bool savePng(const guik::Window& win, std::string_view path) const;
    [[nodiscard]] static double pixelDiff(std::span<const uint8_t> a,
                                          std::span<const uint8_t> b) noexcept;
    [[nodiscard]] guik::Color samplePixel(const guik::Window& win,
                                          int32_t x, int32_t y) const;
    [[nodiscard]] size_t countPixelsMatching(const guik::Window& win,
                                             guik::RectF logicalRegion,
                                             const std::function<bool(guik::Color)>& pred) const;

    bool click(guik::Window& win, guik::Vec2F logicalPos,
               guik::PointerButton btn = guik::PointerButton::Left,
               uint8_t clickCount = 1, guik::KeyMod mods = guik::KeyMod::None);
    bool clickWidget(guik::Window& win, const guik::Widget& w,
                     guik::PointerButton btn = guik::PointerButton::Left);
    bool movePointer(guik::Window& win, guik::Vec2F logicalPos, guik::Vec2F delta = {},
                     guik::KeyMod mods = guik::KeyMod::None);
    bool wheel(guik::Window& win, guik::Vec2F logicalPos, guik::Vec2F scrollDelta,
               guik::KeyMod mods = guik::KeyMod::None);
    bool pressKey(guik::Window& win, uint32_t sdlScancode,
                  guik::KeyMod mods = guik::KeyMod::None, uint32_t sdlKeycode = 0);
    bool typeText(guik::Window& win, std::string utf8);
    bool dropFiles(guik::Window& win, guik::Vec2F logicalPos,
                   std::vector<std::string> paths);

    void switchTheme(guik::ThemePreset preset, bool animate = true);
    [[nodiscard]] static WcagCheckResult auditWcag(const guik::ThemeTokens& t);
    static void requireWcagCompliant(const guik::ThemeTokens& t);

private:
    guik::ApplicationContext app_;
    guik::OffscreenSdfRenderer* offscreen_ = nullptr; // owned by app_
    ds::ManualUiDispatcher dispatcher_;
};

// ---------------------------------------------------------------------------
// decentsampler-examples Fixture & Bundled VST3 Resolution
// ---------------------------------------------------------------------------
enum class ExampleFixture : uint8_t {
    TheOnePipeOrgan = 0,
    BandolaSwarm,
    BandolaRealista,
    Fm470,
    FrancisBaconBabyGrand
};

[[nodiscard]] std::optional<std::string> resolveExamplesDir();
[[nodiscard]] std::optional<std::string> resolveExamplePreset(ExampleFixture fixture);
[[nodiscard]] std::optional<std::string> resolveBundledVst3Dir();

// ---------------------------------------------------------------------------
// Opaque-Box ZIP, PNG & Order-Preserving XML Validators
// ---------------------------------------------------------------------------
struct ZipEntryInfo {
    std::string filename;
    uint64_t uncompressedSize = 0;
    uint64_t compressedSize = 0;
    uint16_t method = 0;
    uint32_t crc32 = 0;
    bool isDirectory = false;
};

class ZipInspector {
public:
    ZipInspector();
    ~ZipInspector();

    ZipInspector(const ZipInspector&) = delete;
    ZipInspector& operator=(const ZipInspector&) = delete;

    bool openFile(const std::string& zipPath);
    bool openMemory(std::span<const uint8_t> bytes);
    void close();

    [[nodiscard]] bool isOpen() const noexcept { return m_open; }
    [[nodiscard]] bool validateArchive() const;
    [[nodiscard]] std::vector<ZipEntryInfo> entries() const;
    [[nodiscard]] bool contains(std::string_view entryName) const;
    [[nodiscard]] std::vector<std::string> findBySuffix(std::string_view suffix) const;
    [[nodiscard]] std::optional<std::vector<uint8_t>> readEntryBytes(std::string_view entryName) const;
    [[nodiscard]] std::optional<std::string> readEntryText(std::string_view entryName) const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
    bool m_open = false;
};

struct PngValidationResult {
    bool valid = false;
    uint32_t width = 0;
    uint32_t height = 0;
    uint8_t bitDepth = 0;
    uint8_t colorType = 0;
    bool hasIdat = false;
    bool hasIend = false;
    bool allCrcsValid = false;
    std::string error;
};

class PngValidator {
public:
    [[nodiscard]] static PngValidationResult validateFile(const std::string& path);
    [[nodiscard]] static PngValidationResult validateMemory(std::span<const uint8_t> bytes);
};

struct XmlElement {
    std::string tag;
    // Preserves EXACT declaration order in serialized XML (critical for Edge Case 2)
    std::vector<std::pair<std::string, std::string>> attributes;
    std::string text;
    std::vector<XmlElement> children;

    [[nodiscard]] bool hasAttr(std::string_view name) const;
    [[nodiscard]] std::optional<std::string_view> attr(std::string_view name) const;
    [[nodiscard]] std::optional<size_t> attrIndex(std::string_view name) const;
    [[nodiscard]] bool attrPrecedes(std::string_view firstAttr, std::string_view secondAttr) const;
    [[nodiscard]] std::vector<const XmlElement*> findAll(std::string_view tagName) const;
    [[nodiscard]] const XmlElement* findFirst(std::string_view tagName) const;
};

class XmlHelper {
public:
    [[nodiscard]] static std::optional<XmlElement> parse(std::string_view xml,
                                                         std::string* outError = nullptr);
    [[nodiscard]] static bool containsAbsoluteMachinePath(std::string_view value);
    [[nodiscard]] static bool validateBundleHasNoAbsolutePaths(const XmlElement& root,
                                                               std::string* outOffendingPath = nullptr);
};

} // namespace ds_e2e
