<p align="center">
  <img src="docs/assets/bridger-logo.png" alt="Bridger" width="520">
</p>

<p align="center">
  <b>Convert Minecraft builds between Java and Bedrock — and look at them in 3D first.</b><br>
  Schematics, structures and whole worlds. Native, fast, and it never loses data silently.
</p>

<p align="center">
  <a href="https://github.com/MEMOxiiii/bridger/releases/latest"><img alt="Release" src="https://img.shields.io/github/v/release/MEMOxiiii/bridger"></a>
  <a href="https://github.com/MEMOxiiii/bridger/actions/workflows/ci.yml"><img alt="CI" src="https://github.com/MEMOxiiii/bridger/actions/workflows/ci.yml/badge.svg"></a>
  <img alt="Platform" src="https://img.shields.io/badge/platform-Windows%20x64-2457ff">
  <img alt="Minecraft" src="https://img.shields.io/badge/Java%2026.4%20%E2%87%84%20Bedrock%2026.70-6cf0c6">
  <a href="LICENSE"><img alt="License" src="https://img.shields.io/badge/license-MPL--2.0-lightgrey"></a>
</p>

<p align="center">
  <img src="docs/assets/screenshots/file.png" alt="Bridger's file page: the opened schematic on the left, the conversion options on the right" width="860">
</p>

## Why Bridger

Moving builds between Minecraft Java Edition and Bedrock Edition is painful. Existing tools are slow on large
inputs, lose data silently (block orientations, waterlogging, chest contents), and handle the most common request
badly: **taking a Java schematic and getting a working Bedrock world** (`.schem` → `.mcworld`).

- **Both directions.** Java schematics and worlds to Bedrock, and Bedrock structures and worlds back to Java.
- **Nothing lost silently.** Anything that cannot be converted exactly is counted in a report, and the desktop app
  shows you where it is in 3D.
- **Your files are safe.** Inputs are never modified; outputs are validated before they replace anything.
- **Fast, and measured.** Native C++20; every speed claim has a benchmark behind it
  ([docs/performance.md](docs/performance.md)).

## Download

Get `bridger-<version>-windows-x64.zip` from the [latest release](https://github.com/MEMOxiiii/bridger/releases/latest)
and unzip it anywhere. No installer; the Visual C++ runtime is included.

- **`bridger-gui.exe`** — the desktop app. Needs the Microsoft Edge WebView2 Runtime (part of Windows 11 and current
  Windows 10). The 3D preview needs a GPU with Vulkan 1.3; without one the app still opens and converts files.
- **`bridger.exe`** — the command line, for scripts and batch jobs.

**Linux:** `bridger-<version>-linux-x64.tar.gz` holds `bridger-gui` (the desktop app) and `bridger`. Needs glibc 2.38
or newer plus GTK 4.14 and WebKitGTK 6.0 from your distribution (Ubuntu 24.04: `sudo apt install libgtk-4-1
libwebkitgtk-6.0-4`; Fedora: `gtk4 webkitgtk6.0`). The 3D preview needs Vulkan 1.3 (Mesa or your GPU vendor's driver).

**macOS (Apple Silicon, 13.3 or newer):** `bridger-<version>-macos-arm64.tar.gz` holds `Bridger.app` (with MoltenVK
inside for the 3D preview) and `bridger`. Neither is signed by Apple: the first time, right-click `Bridger.app` →
Open, or run `xattr -dr com.apple.quarantine Bridger.app bridger`.

## Desktop app

<p align="center">
  <img src="docs/assets/screenshots/home.png" alt="Home screen" width="420">
  <img src="docs/assets/screenshots/done.png" alt="A finished conversion with its report" width="420">
</p>

1. **Open** — drop a file or world anywhere on the window, or choose one.
2. **Check** — the file page shows what is in it and anything that could not be read exactly.
3. **Preview (optional)** — open the 3D view: orbit, pan, zoom; **fly** like a player (double-click or F, then
   WASD, Space/Shift, Ctrl to sprint, Esc to stop); a top-down **map** (M); a **slice** to look inside. Worlds
   stream in around you. **Back to convert** returns to the same file.
4. **Convert** — pick the format, a name, where to put it (a new world, or a copy of one of your worlds at a
   position) and where to save. Progress can be cancelled; nothing is written then. The report links every
   approximation to its blocks in 3D.

The 3D preview uses the textures of your own Minecraft Java 26.4 installation (`.minecraft/versions/26.4/26.4.jar`
in the launcher's folder: `%APPDATA%` on Windows, your home folder on Linux, `~/Library/Application Support/minecraft`
on macOS; or a client jar you choose in Settings) plus any resource packs you
add. Without Minecraft Java, the app offers to download that file (about 40 MB) from Mojang's official servers, only
when you ask, verified against Mojang's published hash. Converting works without any of it.

## Command line

```text
bridger formats                                   # formats and their support status
bridger info <file or world folder>               # describe any supported structure file or world
bridger convert <input> <output> [options]        # any supported pair
    --report report.json   --fallback air|marker   --format <name>   --threads N   --overwrite
    --into-world <existing.mcworld>   --place-at x,y,z   --air keep|replace   --clear-entities
    --entities decorations|all|none   --no-player
    --clip | --shift-to-fit
bridger render <file or world> out.png [--size WxH --map --slice Y --pack p.zip]   # 3D screenshot
```

```text
bridger convert castle.schem castle.mcworld --report castle-report.json
bridger convert castle.litematic castle.mcstructure
bridger convert "C:\saves\My Java World" my-world.mcworld
bridger convert tower.nbt out.mcworld --into-world survival.mcworld --place-at 120,64,-40
bridger convert house.mcstructure house.schem
bridger convert my-bedrock-world.mcworld "C:\saves\Converted World"     # no extension: a Java world folder
```

The output format comes from the file extension. A structure converted to a new world stands on a superflat world
centred on x = 0, z = 0. A Java world keeps its seed, spawn and biomes. `--into-world` never modifies the existing
world: it writes a new one in which only the chunks the structure touches differ. Defaults are chosen for safety:
air in the structure keeps existing blocks, and a structure that exceeds the build height is an error unless you
pass `--clip` or `--shift-to-fit` ([docs/safety.md](docs/safety.md)).

## Supported formats

| Format | Edition | Read | Write |
|---|---|---|---|
| `.schem` (Sponge v1–v3; writes v3) | Java | ✓ | ✓ |
| `.schematic` (MCEdit legacy) | Java | ✓ | — |
| `.litematic` | Java | ✓ | ✓ |
| Structure `.nbt` | Java | ✓ | ✓ |
| Java world (all three dimensions; reads Beta 1.3 – 26.4, writes 1.18 – 26.4) | Java | ✓ | ✓ |
| `.mcstructure` | Bedrock | ✓ | ✓ |
| `.mcworld` or world folder (all three dimensions; reads Pocket Edition 0.9 – 26.70, writes 1.18.30 – 26.70) | Bedrock | ✓ | ✓ |
| `.mcworld` (place into a copy of an existing world) | Bedrock | — | ✓ |

✓ means golden tests, a fuzz target, a benchmark and a recorded in-game check all pass. The pinned versions are
**Java Edition 26.4** and **Bedrock Edition 26.70** ([docs/versions.md](docs/versions.md)); the last recorded in-game check
was on 26.3 and 26.52 ([docs/testing.md](docs/testing.md)).

- **Reads** worlds and structures saved by older versions and upgrades their blocks and biomes: Java worlds back to
  Beta 1.3 (McRegion, numeric ids, every palette layout) and Bedrock worlds back to Pocket Edition 0.9
  ([anvil.md](docs/formats/anvil.md#old-worlds), [bedrock-world.md](docs/formats/bedrock-world.md#old-worlds-reading)).
  The convert page shows which version saved the file.
- **Writes** for any Java release from 1.18 to 26.4 and any Bedrock version from 1.18.30 to 26.70
  (`--target-version`, or the "Game version" list in the app); what an older version cannot hold is reported
  ([target versions](docs/versions.md#target-versions-what-a-conversion-writes)). Every target is checked
  against its exact block data.
- **Updates itself** (desktop app): once a day it looks for a new release on GitHub, asks before downloading, and
  installs it only after checking its SHA-256 ([docs/app/updates.md](docs/app/updates.md); Settings turns it off).
- **Converts within an edition** too: a `.mcworld` to an older or newer `.mcworld`, a Java world to a Java world for
  another release, a `.schem` for 1.18.2, ... Blocks the older version does not have stay as Bedrock's "unknown"
  block (and come back in a newer version) or become the closest Java block, and are reported.

## Performance

Measured on an Intel i7-13620H laptop (`msvc-release`); the full table, machine details and how to reproduce are in
[docs/performance.md](docs/performance.md).

| Operation | Result |
|---|---|
| Reading a gzip `.schem` into memory (256 × 128 × 256) | 155 M blocks/s (54.7 ms) |
| Translating Java → Bedrock (8.4 M blocks) | 34.4 ms |
| A real 405 × 140 × 405 WorldEdit schematic → `.mcworld` (incl. validation) | 2.7 s |
| A synthetic 4096-chunk Java world → `.mcworld` (16 threads, incl. validation) | 9.2 s |
| 3D preview: a real Java world at render distance 20 (1257 chunks, 7.6 M quads; RTX 4060 Laptop) | 2.3–3.0 s, then 60 fps (vsync) |

Against [Chunker](https://github.com/HiveGamesOSS/Chunker) 1.21.0 converting the same Java world to Bedrock, Bridger was faster in each of five paired runs; the machine was busy, so no ratio is claimed yet ([details](docs/performance.md#comparison-with-chunker-2026-10-15-machine-a)).

## Known limitations

- Worlds: the Overworld, the Nether and the End convert in both directions. Bedrock's Nether ends at y 127, so
  blocks a Java world has on its Nether roof (y 128 and up) are dropped and reported. A server's separate
  `world_nether` / `world_the_end` folders are not read (as in Chunker); Bridger says so. Java Alpha worlds (before
  Beta 1.3) and Pocket Edition worlds before 0.9 are not read. Worlds from before 1.18 have nothing below y 0 after
  conversion.
- Entities: item frames and paintings convert by default. Mobs (villagers, pets, animals, monsters), dropped items,
  armor stands and end crystals convert when asked (`--entities all`, or Advanced → Entities → Everything in the app),
  with their look, names, health and equipment; trades, riders, leashes and armor stand poses are reported. This is
  new and still needs its in-game check. Boats and minecarts are not converted yet. The single-player player converts
  (inventory, armor, position); a server's `playerdata` is not read. Text formatting (colours, bold) is reduced to
  plain text.
- Bedrock-only blocks have no Java equivalent: they are replaced and reported.
- One Java and one Bedrock version at a time. The app and the command line run on Windows x64, Linux x64 and Apple
  Silicon Macs. The Linux and macOS apps check for updates but update by download (no self-install); the macOS app has
  had automated checks only so far (`docs/testing.md`).

## Building from source

Requirements: Visual Studio 2022 17.10+ ("Desktop development with C++"; add "C++ Clang Compiler for Windows" for
the clang-cl presets), CMake ≥ 3.28 and Ninja (both ship with Visual Studio), [vcpkg](https://github.com/microsoft/vcpkg)
at tag `2026.07.29`, and [Node.js](https://nodejs.org) 22+ for the app's interface.

```bat
git clone --recursive https://github.com/MEMOxiiii/bridger.git
cd bridger
:: From an "x64 Native Tools Command Prompt for VS 2022". Set VCPKG_ROOT here: the prompt
:: points it at Visual Studio's bundled vcpkg, which is too old.
set VCPKG_ROOT=%USERPROFILE%\vcpkg
cmake --preset msvc-release
cmake --build --preset msvc-release
ctest --preset msvc-release
```

The first configure builds every dependency with vcpkg, which takes a while. Other presets: `msvc-debug`,
`msvc-asan`, `clangcl-release`, `clangcl-fuzz`.

**Linux and macOS:** GCC 13+ or Apple Clang 16+, CMake 3.28+, Ninja, `zip`, `unzip`, `pkg-config`, Node.js 22+ and
vcpkg at the same tag; on Linux also the GTK 4 and WebKitGTK 6.0 development packages (Ubuntu 24.04:
`sudo apt install libgtk-4-dev libwebkitgtk-6.0-dev`).

```sh
git clone --recursive https://github.com/MEMOxiiii/bridger.git
cd bridger
export VCPKG_ROOT=~/vcpkg
cmake --preset posix-release
cmake --build --preset posix-release
ctest --preset posix-release
build/posix-release/bin/bridger --help
build/posix-release/bin/bridger-gui        # macOS: open build/posix-release/bin/Bridger.app
```

## Documentation

Everything else lives in [docs/](docs/README.md): architecture decisions, the byte-level format notes, safety and
testing, performance, the changelog and third-party licenses. Contributors start with
[AGENTS.md](AGENTS.md) and [docs/CONTRIBUTING.md](docs/CONTRIBUTING.md).

## License

[Mozilla Public License 2.0](LICENSE). Third-party components and their licenses: [docs/THIRD_PARTY.md](docs/THIRD_PARTY.md).

Bridger is not an official Minecraft product and is not approved by or associated with Mojang or Microsoft. It
does not include or distribute any Minecraft assets: textures and models are loaded at runtime from your own
installation or a resource pack you provide.
