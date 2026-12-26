Top Gear Overdrive Recompiled - version {VERSION}
====================================================

PC port of Top Gear Overdrive (Nintendo 64), built by static recompilation
(N64Recomp, N64ModernRuntime, RT64). No game data is included: you need your own
copy of the cartridge.

Requirements
- Windows 10 or 11, 64-bit.
- A graphics card with Direct3D 12 (or Vulkan, with --api vulkan).
- Your ROM of Top Gear Overdrive, .z64, .n64 or .v64. All three releases are supported
  by the same program (SHA-1 of the .z64):
    Europe (NRCP, 50 Hz)  bad781b7a3fe73a0127223cd807fafbc4007dccf
    USA    (NRCE, 60 Hz)  75ebbe451906ce68b0dd43eef9ee44416452a4f1
    Japan  (NRCJ, 60 Hz)  be62d75c7ac1067111cd213365a9583550f897f3

Play
1. Double-click TopGearOverdriveRecomp.exe. The launcher opens.
2. Click "Choose ROM..." and select your ROM (checked by SHA-1). The launcher shows its
   region; the game runs at that region's original speed. Each region has its own saves.
3. Pick your settings and click "Play" (Enter or Start also work).
Hold Shift while starting to reopen the launcher if you turned it off.
F11: fullscreen. F5 to F8: give the keyboard to player 1 to 4.

HD textures
"Create HD pack..." in the launcher builds an AI-upscaled texture pack from your
own ROM (about 15 to 30 minutes, uses the graphics card; Real-ESRGAN is included).
One pack works for the European, US and Japanese versions: run it again with
another ROM to add only the textures the pack does not have yet.

Files
- userdata\ (created next to the game, or in RecompLauncher's data folder):
  settings (graphics.json), saves, texture pack, and a copy of your ROM.
  Never share this folder: it contains your ROM.

Command line (optional)
  TopGearOverdriveRecomp.exe [--game <rom>] [--fullscreen|--windowed] [--resolution auto|original|2x|3x|4x|6x|8x]
                             [--supersampling 1|2|4] [--msaa off|2|4|8] [--framerate original|display|<n>]
                             [--aspect original|expand] [--texture-pack <folder|file.rtz>|off] [--no-launcher]
  TopGearOverdriveRecomp.exe --help lists every option.

Licenses
This program is distributed under the GNU General Public License v3 (it uses
N64ModernRuntime, GPL-3.0). Source code: {SOURCE_URL}
Third-party licenses are in the LICENSES folder.
dxil.dll is Microsoft software distributed under the Microsoft Software License Terms
(LICENSES/DirectXShaderCompiler-dxil-LICENSE-MS.txt), not under the GPL; by using it you
agree to those terms. The Real-ESRGAN model is from https://github.com/xinntao/Real-ESRGAN.
Top Gear Overdrive is a trademark of its respective owners. This project is not
affiliated with or endorsed by them.
