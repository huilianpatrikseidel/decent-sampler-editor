# Decent Sampler Editor

**Visual sampled instrument workstation for Decent Sampler and SFZ.**

[![License: LGPL v3](https://img.shields.io/badge/License-LGPL_v3-blue.svg)](LICENSE)
[![Standard: C++20](https://img.shields.io/badge/C%2B%2B-20-blue.svg)](CMakeLists.txt)
[![Platforms](https://img.shields.io/badge/Platforms-Windows%20%7C%20Linux%20%7C%20macOS-informational.svg)](#installation)

Decent Sampler Editor is a native **C++20** desktop IDE for authoring, auditioning, and exporting **Decent Sampler** (`.dspreset` / `.dslibrary`) and **SFZ** instruments. Built on **Gauderio UI Kit (`guik`)**, it combines sample mapping, a lock-free real-time audio/MIDI engine, 13 bundled VST3 effects, modulation routing, and a visual UI designer in a single application.

---

## Key Features

- **Sample Mapping & Group Authoring** — Organize sample groups, key ranges, velocity layers, and round-robin playback with waveform inspection.
- **Real-Time Audio & MIDI Engine** — Lock-free audio graph (`Miniaudio`, `FFTConvolver`, `RtMidi`) with ADSR envelopes, LFOs, modulation matrix, and built-in playback sequencer.
- **13 Bundled VST3 Effects** — `BitCrusher`, `Chorus`, `Compressor`, `Delay`, `Equalizer`, `Filter`, `Gain`, `Phaser`, `PitchShifter`, `Reverb`, `StereoSimulator`, `WaveFolder`, and `WaveShaper`, rendered natively with Gauderio UI Kit.
- **Visual UI Designer & Code Editor** — Design instrument panels visually or inspect/edit generated markup side-by-side.
- **Multi-Format Export** — Export `.dspreset` XML, self-contained `.dslibrary` bundles, and `.sfz` instruments.
- **Native UI & Auto-Updater** — Fractional HiDPI scaling, Dark / Light / System themes, English & Portuguese (`pt-BR`) localization, and built-in SHA-256 verified update checks.

---

## Installation

Pre-built packages are published on the [Releases](https://github.com/huilianpatrikseidel/decent-sampler-editor/releases) page:

- **Windows (x64):** Download and run `DecentSamplerEditor_Setup.exe` (includes bundled runtime libraries and VST3 plugins).
- **macOS (Universal `arm64` + `x86_64`):** Download `DecentSamplerEditor-<version>-macos-universal.dmg` and drag `Decent Sampler Editor.app` to Applications.
- **Linux (Flatpak):** Build or install via the manifest in [`packaging/flatpak/`](packaging/flatpak/io.github.huilianpatrikseidel.DecentSamplerEditor.yml).

---

## Building from Source

### Prerequisites

- **C++20 compiler** (LLVM-MinGW Clang, MSVC, AppleClang, or Linux Clang/GCC)
- **CMake 3.24+** and **Ninja**
- Sibling checkout of [`gauderio-ui-kit`](https://github.com/huilianpatrikseidel/gauderio-ui-kit) (or pass `-DDSE_GUIK_DIR=<path>`)

### Windows (PowerShell)

```powershell
# Configure, build, run tests, and stage Deploy/
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -RunTests -Install
```

### Linux

```bash
cmake -S . -B build/release -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/release --parallel
ctest --test-dir build/release --output-on-failure
```

---

## Documentation & Contributing

- **Contributor & Architecture Guide:** [CONTRIBUTING.md](CONTRIBUTING.md)
- **Full Documentation Index:** [docs/README.md](docs/README.md)
- **Changelog:** [CHANGELOG.md](CHANGELOG.md)

---

## License

Copyright © 2026 **Huilian Patrik Seidel**.
Licensed under the **GNU Lesser General Public License v3.0 (LGPL-3.0)** — see [LICENSE](LICENSE).
