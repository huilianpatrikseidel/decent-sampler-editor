# Decent Sampler Editor — Contributor & Architecture Guide

A pure **C++20 + Gauderio UI Kit (`guik`)** desktop IDE for authoring Decent Sampler and SFZ instruments: map samples, design instrument GUIs with a GPU SDF canvas, audition via a lock-free real-time audio engine + VST3 plugins, and export `.dspreset` / `.dslibrary` / `.sfz`. Zero Qt dependency.

**Read this file before searching the source.**

---

## Build, Test, and Deploy Staging

On Windows, use the portable LLVM-MinGW (`clang++` + `CMake` + `Ninja`) build script:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -RunTests -Install
```

Useful flags:
- `-Clean`: Removes `build/windows-clang-release` cleanly before reconfiguring (required when locale JSON files change so embedded localization headers regenerate).
- `-RunTests`: Executes all CTest targets (`DecentSamplerEditorTests`, `DecentSamplerEditorTests_UI_WCAG`, `DecentSamplerE2E_Tier1`..`Tier4`, `DecentSamplerE2E_All`).
- `-Install`: Stages a clean self-contained bundle into `Deploy/` (`DecentSamplerEditor.exe`, runtime DLLs, and `VST3/*.vst3`).

On Linux, build out-of-tree (recommended `~/.cache/decent-sampler-editor/linux-clang-release` if the checkout lives on exFAT without symlinks) with PipeWire, JACK, ALSA, X11, and Wayland dev packages (`alsa-lib-devel`, `pipewire-devel`, `pipewire-jack-audio-connection-kit-devel`, `libX11-devel`, `mesa-libGL-devel`, `wayland-devel`):

```bash
cmake -S . -B ~/.cache/decent-sampler-editor/linux-clang-release -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release
cmake --build ~/.cache/decent-sampler-editor/linux-clang-release --parallel
ctest --test-dir ~/.cache/decent-sampler-editor/linux-clang-release --output-on-failure
```

Cached third-party sources in `build/_deps/*-src` or `~/.local/guik-deps/*-src` (`vst3sdk-src`, `rtmidi-src`, `concurrentqueue-src`, `miniz-src`) and `guik` dependencies (`SDL3`, `Yoga`, `FreeType`, `HarfBuzz`, `nlohmann_json`, `Catch2`) are reused automatically by `CMakeLists.txt` when present.

---

## 5-Layer Architecture

| Layer / Target | Output Binary | Owns |
|---|---|---|
| **Layer 0** `dsCommon` | static lib | `ds::Uuid`, `ds::Signal<Args...>`, `ds::UndoStack` / `ds::UndoCommand`, `ds::I18n` (`assets/locales/*.json`), `ds::PlatformPaths`, UTF-8 helpers (`src/common/`) |
| **Layer 1** `MiniaudioLib`, `FFTConvolverLib`, `Vst3HostLib` | DLLs | Audio decoding/I/O, partitioned convolution, VST3 plugin hosting (`src/audio/Vst3Host.*`, `src/thirdparty/`) |
| **Layer 2** `AudioEngineLib` | `dsAudioEngine.dll` | Real-time lock-free audio engine (`AudioEngine`), voice DSP, ADSR/LFO/ModMatrix, MIDI (`RtMidi`), `PlaybackSequencer` (`src/audio/`) |
| **Layer 3** `CoreLib` | `dsCore.dll` | Data model (`SampleGroup`, `BusNode`, `FxNodes`, `UiComponents`), `ProjectManager`, JSON `ProjectSerializer`, `DatabaseManager` (SQLite), `AudioGraphBuilder`, `VstPluginManager`, `ApplicationController`, `ds::UndoCommand` subclasses (`src/core/`, `src/commands/`) |
| **Layer 4** `TranspilersLib` | `dsTranspilers.dll` | `DecentSamplerTranspiler`, `SfzTranspiler`, `BundleExporter` (`.dspreset` XML vs `.dslibrary` ZIP), `FlacEncoder`, `ExportWorker` (`src/transpilers/`, `src/export/`) |
| **Layer 5** `AppUiLib`, `DecentSamplerEditor` | `dsAppUi.dll`, `.exe` | `MainWindow`, `SelectionState`, all workspace/panel views using Gauderio UI Kit (`guik::*`, `#FF6600` accent, 100% theme-token-driven) (`src/ui/`, `src/main.cpp`) |
| **Plugins** (`plugins/common`, `plugins/src/*`) | `VST3/*.vst3` | 13 bundled VST3 audio effect plugins (`Chorus`, `Compressor`, `Delay`, `Equalizer`, `Filter`, `Gain`, `Phaser`, `PitchShifter`, `Reverb`, `StereoSimulator`, `WaveFolder`, `WaveShaper`, `BitCrusher`) rendered with `guik` (`GuikVst3PlugView` / `GuikEqualizerView` via `EmbeddedPluginHostBridge`, `SMTG_ENABLE_VSTGUI_SUPPORT=OFF`, zero VSTGUI/`.uidesc`) |

---

## Key Invariants

### 1. Volume Is Stored in Decibels
`SampleGroup::volume`, `BusNode::volume`, and `Zone::volume` are **decibels** (`0.0` = unity). Parent and child gains compose by **addition**.
- Decent Sampler `.dspreset` XML requires explicit `dB` suffix when exporting decibels (e.g., `-6dB`, see `DsGroupBuilder::setVolumeDb`) and requires `levelUnit="decibels"` to precede `level="..."` on `<effect type="gain">`.
- DSP feeding `AudioEngine` converts via `DecibelUtils::dbToLinear` (`src/core/DecibelUtils.h`).

### 2. Real-Time Audio Callback Safety
No allocation, locks, or disk I/O inside `AudioEngine::processAudio` or downstream DSP methods.
- Parameter updates travel over lock-free atomics / queues (`AudioMessage`).
- Graph and `Vst3Host` retirement uses epoch tracking (`setMixGraphAsync` + `reclaimRetiredResources()` driven from `ApplicationController::tickUiMaintenance()`).

### 3. Deferred UI Rebuild Pattern (No UAF in Widget Callbacks)
**Never** call `clearChildren()` synchronously on a parent container from inside a child widget's callback (`onClick`, `onValueChanged`, `onSubmit`) — doing so destroys `this` while the widget's event handler is still on the call stack!
- Views that rebuild child trees (`PropertiesInspectorView`, `ExplorerPanelView`, `AssetsPanelView`, `MixerPanelView`, `ModulatorsPanelView`, `MacrosPanelView`, `SamplingWorkspaceView`, `SampleEditorPanelView`, `GroupSettingsPanelView`, `NodeMapWorkspaceView`, `UiDesignerWorkspaceView`, `CodeWorkspaceView`) MUST schedule structural rebuilds via `scheduleRefresh()` (`m_app.post(...)` guarded by a `std::shared_ptr<std::atomic<bool>> m_alive` token).

### 4. Zero Hardcoded Styling & WCAG 2.1 Compliance
- Zero hardcoded colors, font sizes, or `onRender` overrides in `src/ui/`. Every widget consumes `guik::ThemeTokens` (with `#FF6600` brand accent) and `guik::TextRole`.
- All themes (`DarkStudio`, `LightDaylight`, `HighContrast`) are audited in headless Catch2 tests (`[ui]`, `[e2e][tier3]`).

### 5. Explicit DLL Export Macros
On MinGW/Clang, `WINDOWS_EXPORT_ALL_SYMBOLS` stops auto-exporting once any symbol in a target uses `__declspec(dllexport)`. All public classes/functions in shared targets use their target export macro (`CORE_EXPORT`/`CORELIB_EXPORT`, `TRANSPILERSLIB_EXPORT`, `APPUILIB_EXPORT`, etc.), and forward declarations must match `class`/`struct` keywords for MSVC compatibility.

---

## Documentation

- Architecture overview: [docs/02-architecture/overview.md](docs/02-architecture/overview.md)
- Technical debt & trade-offs: [docs/04-planning/technical-debt.md](docs/04-planning/technical-debt.md)
- `.dspreset` format reference: [docs/03-decent-sampler-reference/](docs/03-decent-sampler-reference/)

*Last verified: 2026-11-29*
