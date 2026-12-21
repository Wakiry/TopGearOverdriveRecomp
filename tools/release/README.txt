Top Gear Overdrive Recompiled - version {VERSION}
====================================================

PC port of Top Gear Overdrive (Nintendo 64, Europe), built by static recompilation
(N64Recomp, N64ModernRuntime, RT64). No game data is included: you need your own
copy of the cartridge.

Requirements
- Windows 10 or 11, 64-bit.
- A graphics card with Direct3D 12 (or Vulkan, with --api vulkan).
- Your ROM of Top Gear Overdrive (Europe), .z64, .n64 or .v64.
  Expected SHA-1 (.z64): bad781b7a3fe73a0127223cd807fafbc4007dccf

Play
1. Double-click TopGearOverdriveRecomp.exe. The launcher opens.
2. Click "Choisir la ROM..." and select your ROM (checked by SHA-1).
3. Pick your settings and click "Jouer" (Enter or Start also work).
Hold Shift while starting to reopen the launcher if you turned it off.
F11: fullscreen. F5 to F8: give the keyboard to player 1 to 4.

HD textures
"Creer le pack HD..." in the launcher builds an AI-upscaled texture pack from your
own ROM (about 15 to 30 minutes, uses the graphics card; Real-ESRGAN is included).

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
