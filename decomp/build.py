#!/usr/bin/env python3
"""Build du desassemblage Top Gear Overdrive : splat -> as -> ld -> ELF -> ROM -> SHA-1.

Usage (depuis n'importe quel dossier) :
    py decomp/build.py [--version eu] [--skip-split] [--toolchain auto|gnu|clang]
                       [--prefix mips-linux-gnu-] [--clean] [-j N]

Toolchain MIPS (aucune n'est fournie par le depot) :
  * gnu   : binutils GNU ciblant MIPS (as, ld, objcopy, nm). Prefixe detecte dans le PATH
            parmi PREFIXES ci-dessous, ou force par --prefix / variable TGO_MIPS_PREFIX
            (le prefixe peut contenir un chemin : C:/toolchain/bin/mips64-elf-).
  * clang : clang + ld.lld + llvm-objcopy dont le backend MIPS est compile
            (verifie via `llvm-objdump --version`). Variable TGO_LLVM_BIN pour le dossier.
Le resultat de reference est celui de GNU as/ld (sorties spimdisasm prevues pour GNU as).

Sorties (toutes sous decomp/versions/<ver>/build/, ignore par git) :
  build/asm/**.o, build/assets/**.o, build/tgo_<ver>.elf, build/tgo_<ver>.map,
  build/tgo_<ver>.z64 (ROM reconstruite), build/tgo_<ver>.sym.txt (nm).
"""
from __future__ import annotations

import argparse
import concurrent.futures as cf
import hashlib
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

DECOMP = Path(__file__).resolve().parent

VERSIONS = {
    "eu": {
        "basename": "tgo_eu",
        "sha1": "bad781b7a3fe73a0127223cd807fafbc4007dccf",
    },
    "us": {
        "basename": "tgo_us",
        "sha1": "75ebbe451906ce68b0dd43eef9ee44416452a4f1",
    },
    "jp": {
        "basename": "tgo_jp",
        "sha1": "be62d75c7ac1067111cd213365a9583550f897f3",
    },
}

PREFIXES = [
    "mips-linux-gnu-",
    "mips64-linux-gnu-",
    "mips64-elf-",
    "mips-n64-",
    "mips64-ultra-elf-",
    "mips64-none-elf-",
    "mips-elf-",
]

GNU_ASFLAGS = ["-EB", "-march=vr4300", "-mtune=vr4300", "-mabi=32", "-G0", "-no-pad-sections", "-Iinclude"]
CLANG_ASFLAGS = ["--target=mips-unknown-linux-gnu", "-march=mips3", "-mabi=32", "-fno-pic", "-mno-abicalls",
                 "-G0", "-c", "-x", "assembler", "-Iinclude"]


def log(msg: str) -> None:
    print(msg, flush=True)


class Toolchain:
    def __init__(self, kind: str, as_cmd: list[str], ld: str, objcopy: str, nm: str):
        self.kind, self.as_cmd, self.ld, self.objcopy, self.nm = kind, as_cmd, ld, objcopy, nm

    def describe(self) -> str:
        return f"{self.kind}: as={' '.join(self.as_cmd)} ld={self.ld} objcopy={self.objcopy} nm={self.nm}"


def _which(name: str) -> str | None:
    return shutil.which(name) or shutil.which(name + ".exe")


def find_gnu(prefix: str | None) -> Toolchain | None:
    cands = [prefix] if prefix else ([os.environ["TGO_MIPS_PREFIX"]] if os.environ.get("TGO_MIPS_PREFIX") else PREFIXES)
    for p in cands:
        tools = {t: _which(p + t) for t in ("as", "ld", "objcopy", "nm")}
        if all(tools.values()):
            return Toolchain("gnu", [tools["as"]] + GNU_ASFLAGS, tools["ld"], tools["objcopy"], tools["nm"])
    return None


def find_clang() -> Toolchain | None:
    dirs = [os.environ.get("TGO_LLVM_BIN"), None, r"C:\Program Files\LLVM\bin"]
    for d in dirs:
        def tool(n: str) -> str | None:
            if d:
                p = Path(d) / (n + ".exe")
                return str(p) if p.exists() else None
            return _which(n)
        clang, lld, objcopy, nm, objdump = (tool(n) for n in ("clang", "ld.lld", "llvm-objcopy", "llvm-nm", "llvm-objdump"))
        if not all((clang, lld, objcopy, nm, objdump)):
            continue
        out = subprocess.run([objdump, "--version"], capture_output=True, text=True).stdout
        if re.search(r"^\s*mips\s", out, re.M):
            return Toolchain("clang", [clang] + CLANG_ASFLAGS, lld, objcopy, nm)
    return None


def pick_toolchain(kind: str, prefix: str | None) -> Toolchain:
    tc = None
    if kind in ("auto", "gnu"):
        tc = find_gnu(prefix)
    if tc is None and kind in ("auto", "clang"):
        tc = find_clang()
    if tc is None:
        sys.exit("ERREUR : aucune toolchain MIPS trouvee (binutils GNU mips-* dans le PATH, "
                 "ou LLVM avec backend MIPS). Voir notes/elf-build-eu.md.")
    return tc


def run(cmd: list[str], cwd: Path) -> None:
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    if r.stdout.strip():
        print(r.stdout.rstrip())
    if r.returncode != 0:
        print(r.stderr.rstrip(), file=sys.stderr)
        sys.exit(f"ERREUR ({r.returncode}) : {' '.join(map(str, cmd))}")
    if r.stderr.strip():
        print(r.stderr.rstrip())


def objects_from_ld(ld_path: Path) -> list[str]:
    """Objets references par le script splat (les .s/.bin non references sont ignores)."""
    seen: dict[str, None] = {}
    for m in re.finditer(r"(build/(?:asm|assets)/[^\s()]+\.o)\(", ld_path.read_text()):
        seen.setdefault(m.group(1), None)
    return list(seen)


def source_for(obj: str, vdir: Path) -> Path:
    rel = obj[len("build/"):-len(".o")]
    if rel.startswith("asm/"):
        return vdir / (rel + ".s")
    return vdir / (rel + ".bin")


def assemble(tc: Toolchain, obj: str, vdir: Path) -> str | None:
    src = source_for(obj, vdir)
    out = vdir / obj
    out.parent.mkdir(parents=True, exist_ok=True)
    if not src.exists():
        return f"source manquante : {src}"
    if out.exists() and out.stat().st_mtime >= src.stat().st_mtime:
        return None
    if src.suffix == ".bin":
        # Binaire brut -> .o via un stub .incbin dans .data (section attendue par le .ld).
        stub = out.with_suffix(".incbin.s")
        stub.write_text('.section .data, "wa"\n.incbin "%s"\n' % src.as_posix())
        src_arg = stub
    else:
        src_arg = src
    cmd = tc.as_cmd + ([str(src_arg), "-o", str(out)])
    r = subprocess.run(cmd, cwd=vdir, capture_output=True, text=True)
    if r.returncode != 0:
        out.unlink(missing_ok=True)
        return f"{src.relative_to(vdir)} :\n{r.stderr.strip()}"
    if r.stderr.strip():
        print(f"[as] {src.relative_to(vdir)} : {r.stderr.strip()}")
    return None


def first_diffs(a: bytes, b: bytes, limit: int = 20) -> list[str]:
    out, i, n = [], 0, min(len(a), len(b))
    while i < n and len(out) < limit:
        if a[i] != b[i]:
            j = i
            while j < n and a[j] != b[j]:
                j += 1
            out.append(f"  0x{i:07X}-0x{j:07X} ({j - i} octets)")
            i = j
        else:
            i += 1
    if len(a) != len(b):
        out.append(f"  taille : reconstruite 0x{len(a):X} vs base 0x{len(b):X}")
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--version", default="eu", choices=sorted(VERSIONS))
    ap.add_argument("--skip-split", action="store_true", help="ne pas relancer splat")
    ap.add_argument("--toolchain", default="auto", choices=["auto", "gnu", "clang"])
    ap.add_argument("--prefix", help="prefixe binutils GNU (ex. mips-linux-gnu-)")
    ap.add_argument("--clean", action="store_true", help="supprime build/asm et build/assets (objets) avant build")
    ap.add_argument("-j", type=int, default=os.cpu_count() or 4)
    args = ap.parse_args()

    ver = VERSIONS[args.version]
    vdir = DECOMP / "versions" / args.version
    base = ver["basename"]
    ld_script = vdir / "build" / f"{base}.ld"

    tc = pick_toolchain(args.toolchain, args.prefix)
    log(f"[toolchain] {tc.describe()}")

    if not args.skip_split:
        log("[splat] split")
        run([sys.executable, "-m", "splat", "split", "splat.yaml"], vdir)

    if args.clean:
        for d in ("build/asm", "build/assets"):
            shutil.rmtree(vdir / d, ignore_errors=True)

    objs = objects_from_ld(ld_script)
    log(f"[as] {len(objs)} objets")
    with cf.ThreadPoolExecutor(args.j) as ex:
        errors = [e for e in ex.map(lambda o: assemble(tc, o, vdir), objs) if e]
    if errors:
        for e in errors:
            print(e, file=sys.stderr)
        sys.exit(f"ERREUR : {len(errors)} fichier(s) non assemble(s)")

    elf = vdir / "build" / f"{base}.elf"
    rom = vdir / "build" / f"{base}.z64"
    ld_cmd = [tc.ld, "-EB", "-nostdlib", "-T", f"build/{base}.ld",
              "-T", "build/undefined_syms_auto.txt", "-T", "build/undefined_funcs_auto.txt",
              "-Map", f"build/{base}.map", "-o", f"build/{base}.elf"]
    if tc.kind == "gnu":
        ld_cmd[1:1] = ["--no-check-sections", "--accept-unknown-input-arch"]
    log("[ld] " + " ".join(ld_cmd[1:]))
    run(ld_cmd, vdir)

    log("[objcopy] ELF -> ROM")
    run([tc.objcopy, "-O", "binary", str(elf), str(rom)], vdir)

    syms = subprocess.run([tc.nm, "-n", str(elf)], capture_output=True, text=True).stdout
    (vdir / "build" / f"{base}.sym.txt").write_text(syms)
    lines = [l for l in syms.splitlines() if l.strip()]
    funcs = sum(1 for l in lines if re.match(r"^[0-9a-fA-F]+ [Tt] ", l))
    log(f"[nm] {len(lines)} symboles dans l'ELF dont {funcs} en .text (T/t)")

    data = rom.read_bytes()
    sha = hashlib.sha1(data).hexdigest()
    log(f"[sha1] {sha}  {rom.relative_to(DECOMP)}")
    if sha == ver["sha1"]:
        log("[OK] ROM reconstruite identique a la ROM de base")
        return 0
    log(f"[ECHEC] attendu {ver['sha1']}")
    # Diagnostic : comparaison avec la ROM de base (lecture seule).
    import yaml  # fourni avec splat
    cfg = yaml.safe_load((vdir / "splat.yaml").read_text())
    baserom = (vdir / cfg["options"]["target_path"]).resolve()
    if baserom.exists():
        log("Plages differentes (20 premieres) :")
        for l in first_diffs(data, baserom.read_bytes()):
            log(l)
    return 1


if __name__ == "__main__":
    sys.exit(main())
