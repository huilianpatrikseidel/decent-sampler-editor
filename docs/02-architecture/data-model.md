# Data model

Everything lives in `CoreLib`. `ProjectManager` owns the node graph, the UI component
tree, the preset snapshots, and the undo stack.

## Nodes

`Node` (`src/core/models/nodes/AudioNodeBase.h`) is the base for everything in the graph:
a UUID, a name, a position, and a `type` string used for dispatch. Note it is a
**`struct`** — forward declarations must say `struct`, or MSVC fails to link. Subtypes:

| Type | Purpose |
|---|---|
| `SampleGroup` | A playable sound group or synth oscillator: zones, envelopes, filter settings, voice tags, modulation routings, insert effects, and optional oscillator/synth parameters |
| `BusNode` | A submix channel: linear/dB volume, insert effects, and optional AUX output targeting (`MAIN_OUTPUT` or `AUX_STEREO_OUTPUT_1..8`) |
| `MasterOutputNode` | Non-deletable root instrument destination receiving post-bus and Master FX signal chains |
| `AuxOutputNode` | Named auxiliary stereo output node (`AUX_STEREO_OUTPUT_1..8`) for multi-out instruments |
| `SubgraphNode` | Reusable nested graph container (`Generic`, `SynthRack`, `MultiBandEq`, `FxRack`) with inner boundary ports validated by two-phase DAG traversal |
| Effect nodes | `Compressor` (DS 1.43.3), `Delay`, `Reverb`, `Filter`, `Chorus`, `Gain`, `Phaser`, `PitchShifter`, `WaveFolder`, `WaveShaper`, `StereoSimulator`, `BitCrusher`, `Equalizer` |
| Modulator & Routing nodes | `LfoNode`, `EnvelopeModNode`, `MidiModNode`, `MacroNode`, `TagRuleNode`, `NoteSequenceNode` |

A `Zone` is a mapped sample inside a group: path, key and velocity range, root note,
playback bounds (`sampleStart`, `sampleEnd`), loop points (`loopStart`, `loopEnd`, `loopCrossfade`, `loopEnabled`), round-robin position (`seqPosition`), keyswitch note (`keySwitchNote`), mic layer, volume/tuning offsets, and an optional local ADSR override (`useLocalAmpEnv`).

## Project States (`ProjectStates.h`)

Global state models companion to the node graph:

- **`AudioStateModel`:** Manages global volume/pan/tuning, global LFOs (`LFO`), master insert effects, MIDI CC bindings (`MidiBinding`), note sequences (`NoteSequence`), tag polyphony limits (`tagPolyphony`), keyboard color zones (`KeyboardColor`), and global macro definitions (`GlobalMacro`).
- **`UiStateModel` & `UiComponent` (`UiComponents.h`):** Manages instrument canvas dimensions (`width`, `height`), background artwork path (`bgImage`), background rendering mode (`BgMode`), viewport coordinates, and UI components (`UiKnob`, `UiSlider`, `UiButton`, `UiLabel`, `UiMenu`, `UiXYPad`, `UiKeyboard`, `UiImage`, `UiMultiFrameImage`, `UiShape`, `UiLine`, `UiOscilloscope`, `UiTab`), each supporting multi-target `<binding>` arrays (`std::vector<UiBinding> bindings`) rendered in `DsNativeCanvas`.

## Connections & Graph Compilation

`Connection` records a typed edge between node ports (`Audio`, `Midi`, `Control`) plus optional modulation/send parameters (`ModConnectionParams`). `ProjectManager::canConnect` validates direction, type compatibility, duplicates, and runs a two-phase `(Uuid, phase)` DFS to reject cycles across root and nested `SubgraphNode` boundaries — so the graph is always a DAG.

`GraphCompiler` (`src/core/GraphCompiler.{h,cpp}`) compiles node chains, multi-target sends, `SubgraphNode` expansions, modulators, and Master FX order once per transpilation/mixer sync while maintaining fallback compatibility for legacy v1 projects (`ProjectSerializer` auto-migrates v1 JSON on load).

## Channels

A "channel" in the mixer is a `SampleGroup` or a `BusNode`; the master channel is
represented by a null UUID. Each channel carries an `outputBusId` naming the bus it feeds,
null meaning master. `ProjectManager::canRouteToBus` validates an assignment and rejects
anything that would close a loop, because a cycle would stall the topological ordering the
renderer depends on. `ProjectManager` resolves a channel id to its effects list,
falling back to `AudioStateModel::getMasterEffects` for the null case.

## Undo & Commands

Every mutation goes through a `QUndoCommand` subclass in `src/commands`. Commands capture
the node's JSON before and after, so undo restores state rather than replaying inverse
operations. Subclasses exist for nodes (`AddNodeCommand`, `RemoveNodeCommand`, `MoveNodeCommand`, `ModifyPropertyCommand`), zones (`ModifyZonePropertyCommand`, `ZoneCommands`), UI components (`AddUiComponentCommand`, `RemoveUiComponentCommand`, `MoveUiComponentCommand`, `ModifyUiPropertyCommand`), canvas modifications, and graph connections.

## Serialisation & Database

- **Project Snapshots (`ProjectSerializer`):** Writes the full project as structured JSON. Each node and component implements `toJson` and `loadFromJson`. Presets are snapshots of the entire state held by `PresetManager`.
- **Database Storage (`DatabaseManager`):** Manages an SQLite database (`Databases/Libraries/libraries.db`) recording project IDs, names, creation/modification timestamps, thumbnail paths, and serialized project data payloads.

When adding a field, give `loadFromJson` a sensible default for projects saved before the
field existed — `obj["x"].toDouble()` silently yields `0.0` for a missing key, which is
correct for a decibel value and wrong for almost anything else.

## Continuous parameters

Values that change while audio runs do not travel as messages. `GlobalAudioState` holds a
fixed array of `NodeParamBlock` slots of atomics; `AudioGraphBuilder` allocates a slot per
group and stores its index on the render zone, so a voice can read its group's live volume
without touching the model.

---

*Last verified: 2026-08-19*
