# Physical Drummer — CLAP + VST3 plugin

A drum and percussion instrument plugin built from the **Physical Drummer**
firmware engine (`apps/physical-drummer` in the FM Vibe Apps tree): the
same physical-modelling DSP — Karplus skins, modal bars and bells, cymbal
bank, body resonances and room — running as a regular AU-less **CLAP and
VST3 instrument** for Windows, macOS and Linux.

Everything authored for this project is **C11**. The plugin-format
plumbing (CLAP + VST3 entry points, parameter/state glue) comes from
[CPLUG](https://github.com/Tremus/CPLUG) (public domain, C99 wrappers
around the CLAP and Steinberg C APIs), so no C++ is needed anywhere in
the build. DISTRHo was considered, but its API is C++-only; CPLUG gives
the same "don't hand-write the formats" benefit while keeping the whole
codebase in C.

![Physical Drummer editor](docs/editor.png)

## The editor

- **16 pads** (4×4) for the current program — click to hear, keys
  `1234 QWER ASDF ZXCV` play them too, Space stops all notes.
- **GM instruments** list (General MIDI percussion 35–81): click one to
  put that instrument on the selected pad.
- **Drum Designer** per pad: instrument kind (kick, snare, membrane,
  metal/bar, shaker, guiro, whistle, cuica, …), freq/P1/P2/pan/level and
  the marching-ensemble amount, with kind-aware controls (modal preset
  picker for metal, membrane variant picker, cymbal type, …).
- **Geometry drum** editor (kind 16): shape, material, width/height/depth,
  wall, tension, damping, strike position, snare wires.
- **Physical cymbal** editor (kind 17): profile, alloy, diameter,
  thickness, bell, wash, strike.
- Voice/body/space controls (brightness, decay, hardness, metallic, body,
  tune, reverb, space, width, transpose), master level and octave.
- Program selector for the 17 factory programs (9 pad kits + Folk,
  7 pitched keyboard instruments, …).

Pads answer MIDI exactly like the firmware: GM notes 35–81 in pad
programs, notes 84–99 for the 16-pad layout, any note for the pitched
keyboard programs.

## Patches: `.pd` files, firmware compatible

Import and export use the **`.pd`** extension in two spellings, sniffs
automatically on import:

- **JSON `.pd`** — the format the firmware Editor downloads/uploads
  (`"format": "physical-drummer-preset"`, `formatVersion: 1`). Human
  readable; see [docs/FORMATS.md](docs/FORMATS.md).
- **Binary `.pd`** — the firmware's own `PDPatch` image (2060 bytes,
  FNV-1a checksum), byte-identical to what the device stores in
  `patches/user_NNN.pd`. Use *Export FW* for files destined for the
  device media folder; the Editor also accepts JSON `.pd` uploads by
  content, so either works there.

`pdtool` (built alongside) validates and converts patches from the
command line, and renders them to WAV:

```
pdtool factory "Rock Kit" rock.pd            # JSON factory patch
pdtool factory 0 rock-fw.pd --binary         # firmware binary
pdtool info designed-kit.pd
pdtool convert designed-kit.pd designed-kit-firmware.pd --binary
pdtool render rock.pd rock.wav
```

Example patches are in [`presets/`](presets/).

## Building

Requires CMake ≥ 3.16 and a C11 compiler. No downloads needed — CPLUG
and the firmware DSP are vendored in-tree.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```

Platform notes:

- **Windows** — Visual Studio 2022 generator (default) or clang/Ninja.
  Output: `build/dist/PhysicalDrummer.clap` and the
  `PhysicalDrummer.vst3` bundle.
- **macOS** — `cmake -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"` for a
  universal binary. Output: `Physical Drummer.clap` / `.vst3` bundles.
  Unsigned locally (see packaging notes).
- **Linux** — needs X11 development files (`libx11-dev libxrandr-dev
  libxinerama-dev libxcursor-dev libxi-dev libgl1-mesa-dev`, for the
  vendored Raylib/GLFW offscreen renderer). Output:
  `.clap` file and the `.vst3` bundle.

Options: `-DPD_BUILD_PLUGIN=OFF` (core + pdtool + tests only),
`-DPD_BUILD_TESTS=OFF`.

## Installable packages (GitHub Actions)

`.github/workflows/build.yml` builds and tests on all three OSes for
every push/PR and packages installers:

- **Windows**: `PhysicalDrummer-<version>-win64-setup.exe` (Inno Setup,
  installs to the system `Common Files\VST3` and `\CLAP` folders) plus a
  plain `.zip` of the bundles.
- **macOS**: `Physical-Drummer-<version>.pkg` (installs to
  `/Library/Audio/Plug-Ins/{VST3,CLAP}`) plus a `.zip`. The package is
  unsigned — Gatekeeper users may need to allow it, or sign/notarise
  with your own certificates before distribution.
- **Linux**: `physical-drummer_<version>_amd64.deb` and a `.tar.gz`.

Pushing a `v*` tag publishes all of them as a GitHub Release. To build
packages locally: `scripts/package.sh` (Linux/macOS) and
`scripts/package.ps1` (Windows, needs Inno Setup for the .exe; otherwise
produces the zip).

## Layout

| Path | What |
| --- | --- |
| `src/dsp/` | Vendored firmware DSP headers (see [src/dsp/VENDORED.md](src/dsp/VENDORED.md)) |
| `src/pd_patch.{c,h}` | `PDPatch` + JSON/binary `.pd` reading/writing |
| `src/pd_engine.{c,h}` | Engine instance wrapper + factory/GM tables |
| `src/pd_instance.{c,h}` | Plugin instance: parameters, patch apply/capture, processing |
| `src/pd_params.{c,h}` | Parameter table (mirrors the firmware's) |
| `src/pd_editor*.{c,h}` | Editor (Raylib offscreen rendering, software-rasterizer fallback; knobs, 3D pads) |
| `src/gui/gui_{win,macos,linux}.c` | Platform window backends (Win32 / Cocoa-via-runtime / X11) |
| `src/gui/pd_raylib.{c,h}` | Offscreen Raylib renderer (hidden window + RenderTexture readback) |
| `src/plugin.c` | CPLUG plugin-side API (parameters, process, state) |
| `third_party/cplug/` | CPLUG wrappers + CLAP/VST3 C API headers (vendored) |
| `third_party/raylib/` | Raylib 5.5 editor renderer (vendored, zlib license) |
| `tools/pdtool.c` | CLI patch utility |
| `tools/pd_shot.c` | Screenshot QA harness: renders one editor frame to PNG |
| `tests/` | Patch roundtrips, engine, CLAP + VST3 host smoke tests |

## Tests

`ctest` runs: patch format roundtrips (JSON/binary, tamper rejection,
factory patches for all 17 programs), engine rendering for every
program plus designer/GM/queue/timing checks, a minimal CLAP host
(load, process a GM kick, state save/load into a second instance), and a
minimal VST3 host (factory, component + controller creation, bus counts).

## Licensing

Apache-2.0 (see `LICENSE`), matching the firmware app the DSP came
from. CPLUG is public domain; its bundled VST3 C API carries the
Steinberg VST3 SDK license — both notices are in
`third_party/cplug/LICENSE` and `NOTICE`. Raylib is zlib-licensed
(`third_party/raylib/LICENSE`).
