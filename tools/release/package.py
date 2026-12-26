#!/usr/bin/env python3
"""Assemble the Windows release zip of Top Gear Overdrive Recompiled.

Usage: py tools/release/package.py <version> [--build build] [--source-url <url>]

Output in <build>/release/:
  TopGearOverdriveRecomp-v<version>-Windows-x64.zip          game folder (RecompLauncher format)
  TopGearOverdriveRecomp-v<version>-Windows-x64-symbols.zip  only with --symbols: the .pdb holds local paths,
                                                             do not publish it

The zip never contains a ROM, a userdata folder or the Windows account name of the build machine:
the script stops if it finds one.
"""
import argparse
import glob
import hashlib
import os
import shutil
import sys
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
HERE = os.path.dirname(os.path.abspath(__file__))
NAME = "TopGearOverdriveRecomp"

GAME_FILES = ["TopGearOverdriveRecomp.exe", "SDL2.dll", "dxcompiler.dll", "dxil.dll"]
# Microsoft Visual C++ runtime, deployed next to the exe (app-local, allowed by the Visual Studio redist list).
VC_RUNTIME = ["msvcp140.dll", "msvcp140_1.dll", "msvcp140_2.dll", "msvcp140_atomic_wait.dll",
              "vcruntime140.dll", "vcruntime140_1.dll"]
UPSCALER_FILES = ["realesrgan-ncnn-vulkan.exe", "vcomp140.dll",
                  "models/realesrgan-x4plus.bin", "models/realesrgan-x4plus.param"]

# (name in LICENSES/, source file relative to the repository)
LICENSES = [
    ("TopGearOverdriveRecomp-GPL-3.0.txt", "LICENSE"),
    ("N64ModernRuntime-GPL-3.0.txt", "external/N64ModernRuntime/COPYING"),
    ("N64Recomp.txt", "external/N64Recomp/LICENSE"),
    ("RT64.txt", "external/RT64/LICENSE"),
    ("SDL2.txt", "external/RT64/src/contrib/mupen64plus-win32-deps/SDL2-2.26.3/COPYING.txt"),
    ("imgui.txt", "external/RT64/src/contrib/imgui/LICENSE.txt"),
    ("implot.txt", "external/RT64/src/contrib/implot/LICENSE"),
    ("im3d.txt", "external/RT64/src/contrib/im3d/LICENSE"),
    ("nativefiledialog-extended.txt", "external/RT64/src/contrib/nativefiledialog-extended/LICENSE"),
    ("plume.txt", "external/RT64/src/contrib/plume/LICENSE"),
    ("re-spirv.txt", "external/RT64/src/contrib/re-spirv/LICENSE"),
    ("spirv-cross.txt", "external/RT64/src/contrib/spirv-cross/LICENSE"),
    ("hlslpp.txt", "external/RT64/src/contrib/hlslpp/LICENSE"),
    ("ddspp.txt", "external/RT64/src/contrib/ddspp/LICENSE"),
    ("stb.txt", "external/RT64/src/contrib/stb/LICENSE"),
    ("zstd.txt", "external/RT64/src/contrib/zstd/LICENSE"),
    ("xxHash.txt", "external/RT64/src/contrib/xxHash/LICENSE"),
    ("miniz.txt", "external/N64ModernRuntime/thirdparty/miniz/LICENSE"),
    ("o1heap.txt", "external/N64ModernRuntime/thirdparty/o1heap/LICENSE"),
    # dxcompiler.dll : LLVM (NCSA) + MIT ; dxil.dll : licence Microsoft (code redistribuable), textes du zip officiel
    # de DXC v1.10.2611 (dxc_2026_11_26.zip).
    ("DirectXShaderCompiler-LICENSE-LLVM.txt", "tools/release/licenses/DirectXShaderCompiler-LICENSE-LLVM.txt"),
    ("DirectXShaderCompiler-LICENSE-MIT.txt", "tools/release/licenses/DirectXShaderCompiler-LICENSE-MIT.txt"),
    ("DirectXShaderCompiler-dxil-LICENSE-MS.txt", "tools/release/licenses/DirectXShaderCompiler-dxil-LICENSE-MS.txt"),
    ("Real-ESRGAN.txt", "tools/release/licenses/Real-ESRGAN.txt"),
    ("Real-ESRGAN-ncnn-vulkan.txt", "tools/release/licenses/Real-ESRGAN-ncnn-vulkan.txt"),
    ("ncnn.txt", "tools/release/licenses/ncnn.txt"),
]
# Licenses written inside headers (no separate file in the repository).
HEADER_NOTICES = """nlohmann/json 3.12.0 - MIT License, Copyright (c) 2013-2025 Niels Lohmann
  https://github.com/nlohmann/json
moodycamel::ConcurrentQueue - Simplified BSD License (or Boost Software License), (c) 2013-2020 Cameron Desrochers
  https://github.com/cameron314/concurrentqueue
"""

FORBIDDEN_EXT = (".z64", ".n64", ".v64", ".pdb", ".tmem")


def die(message):
    print(f"[release] ERREUR : {message}", file=sys.stderr)
    sys.exit(1)


def find_vc_runtime():
    for env in ("VCToolsRedistDir",):
        base = os.environ.get(env)
        if base:
            hits = glob.glob(os.path.join(base, "x64", "Microsoft.VC*.CRT"))
            if hits:
                return sorted(hits)[-1]
    hits = glob.glob(r"C:\Program Files*\Microsoft Visual Studio\*\*\VC\Redist\MSVC\*\x64\Microsoft.VC*.CRT")
    if not hits:
        die("runtime Visual C++ introuvable (Visual Studio installe ?)")
    return sorted(hits)[-1]


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("version", help="ex. 0.1.0")
    parser.add_argument("--build", default=os.path.join(ROOT, "build"))
    parser.add_argument("--source-url", default="https://github.com/Wakiry/TopGearOverdriveRecomp")
    parser.add_argument("--symbols", action="store_true", help="also zip the .pdb (contains local paths)")
    args = parser.parse_args()

    bin_dir = os.path.join(args.build, "bin")
    out_dir = os.path.join(args.build, "release")
    folder = f"{NAME}-v{args.version}"
    stage = os.path.join(out_dir, folder)
    if os.path.exists(stage):
        shutil.rmtree(stage)
    os.makedirs(os.path.join(stage, "LICENSES"))

    for f in GAME_FILES:
        src = os.path.join(bin_dir, f)
        if not os.path.isfile(src):
            die(f"{src} absent : compiler d'abord (cmake --build build)")
        shutil.copy2(src, stage)
    crt = find_vc_runtime()
    for f in VC_RUNTIME:
        shutil.copy2(os.path.join(crt, f), stage)
    for f in UPSCALER_FILES:
        src = os.path.join(bin_dir, "realesrgan", f)
        if not os.path.isfile(src):
            die(f"{src} absent (Real-ESRGAN est copie dans build/bin/realesrgan au build)")
        dst = os.path.join(stage, "realesrgan", f)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copy2(src, dst)

    shutil.copy2(os.path.join(HERE, "recomplauncher.json"), stage)
    with open(os.path.join(HERE, "README.txt"), encoding="utf-8") as f:
        readme = f.read().replace("{VERSION}", args.version).replace("{SOURCE_URL}", args.source_url)
    with open(os.path.join(stage, "README.txt"), "w", encoding="utf-8", newline="\r\n") as f:
        f.write(readme)
    for name, rel in LICENSES:
        src = os.path.join(ROOT, rel)
        if not os.path.isfile(src):
            die(f"licence absente : {rel}")
        shutil.copy2(src, os.path.join(stage, "LICENSES", name))
    with open(os.path.join(stage, "LICENSES", "header-only-libraries.txt"), "w", encoding="utf-8") as f:
        f.write(HEADER_NOTICES)

    # Garde-fou : ni ROM, ni donnees utilisateur, ni symboles dans le zip du jeu.
    for dirpath, dirnames, filenames in os.walk(stage):
        if "userdata" in dirnames or "recompdata" in dirnames:
            die(f"dossier de donnees utilisateur dans {dirpath}")
        for f in filenames:
            if f.lower().endswith(FORBIDDEN_EXT):
                die(f"fichier interdit dans la release : {os.path.join(dirpath, f)}")

    # Garde-fou : le nom de session Windows ne doit figurer dans aucun fichier distribue (ASCII ou UTF-16).
    user = os.path.basename(os.path.expanduser("~")).lower()
    needles = (user.encode("utf-8"), user.encode("utf-16le"))
    for dirpath, _, filenames in os.walk(stage):
        for f in filenames:
            with open(os.path.join(dirpath, f), "rb") as stream:
                data = stream.read().lower()
            if any(n in data for n in needles):
                die(f"chemin ou nom personnel dans {os.path.join(dirpath, f)}")

    game_zip = os.path.join(out_dir, f"{NAME}-v{args.version}-Windows-x64.zip")
    with zipfile.ZipFile(game_zip, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for dirpath, _, filenames in os.walk(stage):
            for f in sorted(filenames):
                full = os.path.join(dirpath, f)
                z.write(full, os.path.join(folder, os.path.relpath(full, stage)))
    sym_zip = os.path.join(out_dir, f"{NAME}-v{args.version}-Windows-x64-symbols.zip")
    zips = [game_zip]
    if args.symbols:
        with zipfile.ZipFile(sym_zip, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
            z.write(os.path.join(bin_dir, "TopGearOverdriveRecomp.pdb"), "TopGearOverdriveRecomp.pdb")
        zips.append(sym_zip)

    for path in zips:
        print(f"[release] {os.path.basename(path)}  {os.path.getsize(path) / 1e6:.1f} Mo  sha256 {sha256(path)}")
    print(f"[release] dossier : {stage}")


if __name__ == "__main__":
    main()
