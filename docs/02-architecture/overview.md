# Architecture Overview

A **C++20 + Gauderio UI Kit (`guik`)** desktop IDE split into 5 clean layers with a strict real-time boundary between the UI thread and the audio callback thread.

## Layers

```
               DecentSamplerEditor (executable, src/main.cpp)
                                     |
                        AppUiLib (dsAppUi.dll, src/ui)
      MainWindow, WorkspaceDockLayout, DesignerCanvas, NodeGraphCanvas,
      MixerStrip, KeyZoneEditor, WaveformDisplay, StepSequencer, Dialogs
                                     |
            +------------------------+------------------------+
            |                                                 |
    TranspilersLib (dsTranspilers.dll)               CoreLib (dsCore.dll)
    DecentSamplerTranspiler, SfzTranspiler,     ProjectManager, ProjectSerializer,
    BundleExporter, FlacEncoder, ExportWorker   DatabaseManager, ApplicationController,
                                                AudioGraphBuilder, VstPluginManager,
                                                ds::UndoCommand hierarchy
                                     |                        |
                                     |          AudioEngineLib (dsAudioEngine.dll)
                                     |          AudioEngine, VoiceProcessor,
                                     |          MIDI (RtMidi), PlaybackSequencer
                                     |                        |
                                     |          Vst3HostLib (Vst3Host.dll)
                                     |          VST3 plugin hosting + native OS UI
                                     |
    Vendored / Core: dsCommon (UUID, Signal, UndoStack, I18n, PlatformPaths),
                     Miniaudio, FFTConvolver, sqlite3, miniz

    Bundled VST3 Plugins (plugins/common + plugins/src/* -> VST3/*.vst3):
                     13 FX plugins rendered with Gauderio UI Kit (guik)
                     via GuikVst3PlugView / GuikEqualizerView + Win32 child-HWND
                     EmbeddedPluginHostBridge (headless = true, zero VSTGUI/.uidesc)
```

## Thread Boundary

- **UI / Main Thread**: Owns `ProjectManager`, `ds::UndoStack`, and all `guik::Widget` trees. Edits execute through `ds::UndoCommand` subclasses (`AddNodeCommand`, `RemoveNodeCommand`, `ModifyPropertyCommand`, `UiCommands`, etc.), update `AudioStateModel`/`UiStateModel`, rebuild immutable audio render graphs (`AudioGraphBuilder`), and emit `ds::Signal<>` notifications. Views defer DOM/widget tree rebuilds via `m_app.post(...)` + `m_alive` weak flags to prevent use-after-free inside widget callbacks.
- **Audio Callback Thread**: Runs lock-free in `AudioEngine::processAudio`, consuming `AudioMessage` events, reading `AtomicMeterData` / `GlobalAudioState` atomics, processing in bounded chunks, and publishing retired resources back for main-thread epoch reclamation (`AudioEngine::reclaimRetiredResources()`).
- **Worker Threads**: `guik::TaskPool` runs background waveform peak decoding (`SampleEditorPanelView`); `ExportWorker` runs `.dspreset` / `.dslibrary` / `.sfz` export with thread-safe `guik::ThemeTokens` snapshots for background rasterization.

## Data Flows

- **Editing**: Widget event -> `ds::UndoStack::push(...)` -> `ProjectManager` model update -> `ds::Signal` -> deferred `scheduleRefresh()` on views + `ApplicationController` audio graph rebuild.
- **Auditioning**: `ProjectManager` -> `AudioGraphBuilder` -> atomic `AudioEngine` / `VstPluginManager` host update -> lock-free audio thread.
- **Exporting**: `ProjectManager` -> `DecentSamplerTranspiler` / `SfzTranspiler` -> `BundleExporter` (`.dspreset` plain UTF-8 XML or `.dslibrary` ZIP with FLAC samples & offscreen-rasterized PNG background).

*Last verified: 2026-11-29*
