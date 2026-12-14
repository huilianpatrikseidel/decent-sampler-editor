# Build and toolchain

CMake with `FetchContent` (`~/.local/guik-deps` cache reused automatically when present). **No vcpkg and zero Qt** — dependencies: Gauderio UI Kit (`guik`: SDL3, Yoga, FreeType, HarfBuzz, nlohmann_json), miniaudio, FFTConvolver, sqlite3, stb_image (vendored in `src/thirdparty`), RtMidi, miniz, concurrentqueue, and the Steinberg VST3 SDK (`SMTG_ENABLE_VSTGUI_SUPPORT=OFF`). On Linux, MIDI uses PipeWire (`libpipewire-0.3`), PipeWire-JACK/JACK, and ALSA (`alsa-lib`).

Commands are in [../../CONTRIBUTING.md](../../CONTRIBUTING.md).

## Target layout

Libraries plus executables (`DecentSamplerEditor` and 13 bundled `.vst3` plugins), listed in [../../CONTRIBUTING.md](../../CONTRIBUTING.md). Each shared library uses explicit `*_EXPORT` macros and `*_BUILD` compile definitions.

## Symbol export

Each shared library has an export header (`CoreLibExport.h`, `AudioEngineExport.h`, `Vst3HostExport.h`, `AppUiLibExport.h`, …) defining a `*_EXPORT` macro that expands to `__declspec(dllexport)` while building the library on Windows and `__declspec(dllimport)` elsewhere (`__attribute__((visibility("default")))` / default ELF visibility on POSIX).

Two rules, both learned from Windows build failures:

**On MinGW, auto-export is all-or-nothing.** The linker exports every symbol only while *no* symbol is explicitly exported. Adding `__declspec(dllexport)` to a single class in a library silently unexports everything else in it, producing a wall of undefined references from unrelated code. If one public class in a library needs an explicit macro, they all do.

**On MSVC, `WINDOWS_EXPORT_ALL_SYMBOLS` skips data symbols.** Prefer explicit `*_EXPORT` macros across shared library boundaries rather than relying on `WINDOWS_EXPORT_ALL_SYMBOLS`.

## MSVC vs GCC

**Class-key mangling.** MSVC encodes `struct` and `class` differently in mangled names;
GCC does not. A type defined as `struct Node` but forward-declared `class Node;` links on
MinGW and fails on MSVC with `LNK2019`. Forward declarations must match the definition.

**`dllexport` instantiates everything.** MSVC instantiates every member of a dllexported
class, including implicit copy operations. A class holding a container of move-only values
(`std::vector<std::unique_ptr<T>>`) then fails with `C2280`. Deleting the copy operations
fixes it — and is usually correct anyway. Plain `unique_ptr` or `atomic` members are safe,
because those already delete the copy implicitly.

**Missing transitive includes.** GCC pulls in `<cstring>` and defines `M_PI` more freely.
MSVC needs `<cstring>` for `memset`/`strncpy` explicitly, and `M_PI` guarded, since it is
not exposed from `<cmath>` without `_USE_MATH_DEFINES`.

## CI

`.github/workflows/build.yml`, matrix over Windows (`windows-latest`), Linux (`ubuntu-latest`), and macOS (`macos-latest`).

The workflow triggers on pushes and pull requests targeting `main` or `master` (pushing a feature branch without a PR does **not** start a run).

Current state and open failures: [../04-planning/backlog.md](../04-planning/backlog.md).

## Sanitizers

Opt-in ASan/UBSan through CMake options, off by default:

```bash
cmake -B build-asan -G Ninja -DCMAKE_BUILD_TYPE=Debug -DENABLE_ASAN=ON
cmake --build build-asan
ctest --test-dir build-asan --output-on-failure
```

Add `-DENABLE_UBSAN=ON` for UBSan. The configure step self-checks the toolchain and
aborts early with an actionable message if it cannot link a sanitized binary.

The most valuable target is `SamplerEditorTests`, which exercises the voice-lifecycle
paths (`adopt` / `releaseSource` / `prepareSampleSource` / `reinitialize`) the sanitizer
is meant to harden.

*Last verified: 2026-08-18*
