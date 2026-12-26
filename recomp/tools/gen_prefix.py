#!/usr/bin/env python3
"""Genere recomp/versions/<ver>/generated/prefix.h pour lier plusieurs versions dans un seul exe.

Usage (apres N64Recomp) : py recomp/tools/gen_prefix.py eu us jp

Le header renomme en tgo_<ver>_<nom> chaque symbole externe DEFINI par le C genere :
  - les fonctions RECOMP_FUNC de funcs_*.c (y compris les libc/libultra recompilees suffixees _recomp) ;
  - les fonctions et globales de lookup.cpp et recomp_overlays.inl (les "static" et les "const",
    a liaison interne, sont laissees).
Ce qui n'est que reference (runtime, hooks tgo_*, yield_self_1ms) n'est pas renomme.
A inclure de force (/FI) dans tgo_recomp_<ver> et src/versions/<ver>/version_<ver>.cpp.
"""
import re
import sys
from pathlib import Path

VERSIONS = Path(__file__).resolve().parent.parent / "versions"

FUNC = re.compile(r"^RECOMP_FUNC\s+void\s+(\w+)\s*\(", re.M)
# Definition au niveau fichier : "type nom(...) {" , "type nom[...] =" ou "type nom =" en colonne 0.
GLOBAL = re.compile(
    r'^(?!static\b|const\b|extern\s+(?!"C")|typedef\b|return\b|struct\s+\w+\s*\{)'
    r'(?:extern\s+"C"\s+)?[A-Za-z_][\w:<>]*[\s*&]+(?:const\s+char\s*\*\s*)?(\w+)\s*(?:\([^;{]*\)\s*\{|(?:\[[^\]]*\])?\s*=)',
    re.M)
# lookup.cpp ecrit "const char* get_rom_name()" : fonction externe malgre le "const" initial.
CONST_PTR_FUNC = re.compile(r"^const\s+\w+\s*\*\s*(\w+)\s*\([^;{]*\)\s*\{", re.M)


def symbols(gen: Path) -> list[str]:
    funcs = sorted(gen.glob("funcs_*.c"))
    if not funcs:
        sys.exit(f"C genere absent : {gen} (lancer N64Recomp d'abord)")
    names = set()
    for path in funcs:
        names.update(FUNC.findall(path.read_text(encoding="utf-8")))
    for name in ("lookup.cpp", "recomp_overlays.inl"):
        text = (gen / name).read_text(encoding="utf-8")
        names.update(GLOBAL.findall(text))
        names.update(CONST_PTR_FUNC.findall(text))
    return sorted(names)


def main() -> None:
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    for ver in sys.argv[1:]:
        gen = VERSIONS / ver / "generated"
        names = symbols(gen)
        lines = [f"// Genere par recomp/tools/gen_prefix.py {ver} : ne pas modifier.", "#pragma once", ""]
        lines += [f"#define {n} tgo_{ver}_{n}" for n in names]
        out = gen / "prefix.h"
        content = "\n".join(lines) + "\n"
        # Ne pas retoucher un header identique : evite de tout recompiler.
        if not out.exists() or out.read_text(encoding="utf-8") != content:
            out.write_text(content, encoding="utf-8", newline="\n")
        print(f"{ver} : {len(names)} symboles -> {out.relative_to(VERSIONS.parent.parent).as_posix()}")


if __name__ == "__main__":
    main()
