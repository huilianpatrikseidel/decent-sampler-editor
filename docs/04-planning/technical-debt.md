# Technical Debt & Resolved Migration Notes

This document tracks deliberated compromises and items resolved during the C++20 / Gauderio UI Kit (`guik`) migration.

---

## Resolved During Gauderio UI Kit Migration

- **Master fader & pan persistence**: Resolved. `MixerPanelView` now dispatches master volume and pan changes through `SetGlobalAudioParamCommand` (`AudioStateModel::setGlobalVolume` / `setGlobalPan`), supporting Undo/Redo and JSON persistence.
- **VST3 host & mix-graph retirement**: Resolved. `AudioEngine::processAudio` tracks audio epochs via `setMixGraphAsync()` and reclaims retired resources on the UI thread via `AudioEngine::reclaimRetiredResources()` (called from `ApplicationController::tickUiMaintenance()`). `VstPluginManager` reuses existing `Vst3Host` instances across updates, retiring only removed hosts.
- **Audio callback chunking**: Resolved. `AudioEngine::processAudio` chunks oversized host buffers against pre-allocated scratch buffers instead of allocating on the audio callback thread.
- **Per-tier test reporting**: Resolved. Replaced single-target QtTest binary with Catch2 v3 + native CTest registrations (`DecentSamplerEditorTests`, `DecentSamplerEditorTests_UI_WCAG`, `DecentSamplerE2E_Tier1`..`Tier4`, `DecentSamplerE2E_All`).
- **Qt 6 & VSTGUI removal**: Resolved. All `Q_OBJECT`, `QTimer`, `QUndoCommand`, QtSql/QtWidgets/QtSvg code and runtime dependencies removed in favor of C++20 and `guik`. All 13 bundled VST3 plugins (`plugins/src/*`) also migrated from `VSTGUI` / `.uidesc` to `guik` (`GuikVst3PlugView`, `GuikEqualizerView`, `EmbeddedPluginHostBridge` on native Win32 child `HWND`, `SMTG_ENABLE_VSTGUI_SUPPORT=OFF`).

---

## Remaining Known Debt

### 1. Bundle export holds sample audio in memory during packaging
`BundleExporter::exportToDecentSampler` decodes/encodes each sample buffer in memory before adding it to the `miniz` archive. Multi-gigabyte libraries could peak RAM usage during export.
*Resolution:* Stream encoded chunks incrementally through `mz_zip_writer`.

### 2. SFZ export ignores pure synthesizer oscillator groups
`SfzTranspiler` targets sample-mapped `<region>` output; `SampleGroup::isOscillator` groups do not emit SFZ opcodes.
*Resolution:* Decide target SFZ player extensions and map `*sine`/`*saw`/`*square` generators if needed.

### 3. Bundled VST3 plugin portability & packaging
All 13 bundled VST3 FX plugins build cleanly on Windows (Win32 `HWND` + D3D11), Linux (X11/XWayland `X11EmbedWindowID` + OpenGL/GLX with `$ORIGIN` RPATH), and are prepared for macOS (`NSView` + Metal + `@loader_path` RPATH). Loading `.vst3` bundles from an external DAW outside `Deploy/` requires either adjacent `guik_*` / `SDL3` shared libraries on the system/loader path or linking a static `guik` variant into `SamplerPluginUi`. Platform installers/bundles are handled via CMake install rules and cross-platform packaging (e.g., Cerne Installer Kit).

*Last verified: 2026-11-29*
