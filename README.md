# Top Gear Overdrive Recompiled

A native PC port of **Top Gear Overdrive** (Nintendo 64), made by static recompilation with
[N64Recomp](https://github.com/N64Recomp/N64Recomp), [N64ModernRuntime](https://github.com/N64Recomp/N64ModernRuntime)
and the [RT64](https://github.com/rt64/rt64) renderer.

**No game data is included.** You need your own ROM of Top Gear Overdrive (`.z64`, `.n64` or
`.v64`). One executable supports the three releases and picks the region from the ROM:

| Region | Code | Speed | SHA-1 (`.z64`) |
|---|---|---|---|
| Europe | NRCP | 50 Hz | `bad781b7a3fe73a0127223cd807fafbc4007dccf` |
| USA | NRCE | 60 Hz | `75ebbe451906ce68b0dd43eef9ee44416452a4f1` |
| Japan | NRCJ | 60 Hz | `be62d75c7ac1067111cd213365a9583550f897f3` |

## Features
- Native Windows executable with a launcher (ROM selection, display and control settings).
- Widescreen and ultrawide (1 and 2 players), high resolution, MSAA and supersampling.
- 60 fps and higher through frame interpolation, with the game running at the original speed of its region (PAL or NTSC).
- Up to four controllers, keyboard for any player, rumble.
- Optional HD texture pack built on your PC from your own ROM with Real-ESRGAN; one pack serves all three regions.

## Playing
Download a release, unzip it, run `TopGearOverdriveRecomp.exe`, choose your ROM in the launcher and press Play.
The release is also set up for [RecompLauncher](https://recomplauncher.com) (`recomplauncher.json`).

## Building (Windows)
Requirements: Visual Studio 2026 (C++ workload), LLVM/clang-cl, CMake, Ninja, Python 3, and a MIPS binutils
toolchain (`mips64-elf-*`) for the decompilation step.

```
git clone --recursive https://github.com/Wakiry/TopGearOverdriveRecomp.git
```

1. Put your ROMs (Europe, USA and Japan) in `baserom/` (never commit them). With fewer ROMs, list the versions to
   build in `TGO_VERSIONS`, e.g. `-DTGO_VERSIONS="eu;us"` at step 4.
2. Split each ROM and build its symbol ELF: `py decomp/build.py --version eu` (then `us`, `jp`; set `TGO_MIPS_PREFIX` to your `mips64-elf-` prefix).
3. Build N64Recomp (`decomp\tools\build_n64recomp.bat`), then recompile:
   `build\tools\N64Recomp\N64Recomp.exe recomp\versions\eu\tgo_eu.toml` (same for `us` and `jp`). The CMake build
   then runs `recomp/tools/gen_prefix.py`, which keeps the three versions apart in the executable.
4. From a VS x64 developer prompt with LLVM in `PATH`:
   `cmake -S . -B build -G Ninja` then `cmake --build build`.
5. Windows release zip: `py tools/release/package.py <version>`.

`decomp/` is our own decompilation project (splat configuration and symbols); `recomp/` holds the N64Recomp
configuration; `src/` is the PC host code; `notes/` contains technical reports (in French).

## Submodules
`external/N64ModernRuntime` and `external/RT64` point to forks with fixes for this game (branch `tgo-fixes`):
thread shutdown, PAL VI rate, VI scaling, AI FIFO, L3DEX2 microcode and line drawing, frame pacing and more.

## License
GPL-3.0 (see `LICENSE`), as required by N64ModernRuntime. Third-party licenses are listed in the release.
Top Gear Overdrive is a trademark of its respective owners. This project is not affiliated with or endorsed by them.
