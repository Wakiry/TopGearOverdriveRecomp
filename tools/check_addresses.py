#!/usr/bin/env python3
"""Controle des adresses du jeu utilisees par le code PC.

Usage : py tools/check_addresses.py
  1. chaque ligne de src/game_addresses.def correspond aux tables decomp/versions/{us,jp}/symbols/eu_map.tsv ;
  2. aucune autre adresse du jeu (0x80000400 a 0x807FFFFF) n'est ecrite dans le code de src/ (hors commentaires).
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
# Debut du code (identique dans les trois versions) et signature des ROM .z64.
ALLOWED = {"80000450", "80371240"}
LINE = re.compile(r'^X\((\w+),\s*0x([0-9A-F]{8}), 0x([0-9A-F]{8}), 0x([0-9A-F]{8}),')


def load_map(ver):
    table = {}
    for line in (ROOT / f"decomp/versions/{ver}/symbols/eu_map.tsv").read_text(encoding="utf-8").splitlines():
        fields = line.split("\t")
        if len(fields) > 3 and re.fullmatch(r"[0-9A-F]{8}", fields[0]):
            table[fields[0]] = (fields[1], fields[3])
    return table


def main():
    errors = 0
    maps = {"us": load_map("us"), "jp": load_map("jp")}
    count = 0
    for line in (ROOT / "src/game_addresses.def").read_text(encoding="utf-8").splitlines():
        if not line.startswith("X("):
            continue
        m = LINE.match(line)
        if m is None:
            print("ligne illisible :", line)
            errors += 1
            continue
        count += 1
        name, eu, us, jp = m.groups()
        for ver, value in (("us", us), ("jp", jp)):
            expected, confidence = maps[ver].get(eu, ("absente", ""))
            if expected != value:
                print(f"{name} ({ver}) : 0x{value}, table : {expected}")
                errors += 1
            elif confidence != "haute":
                print(f"note : {name} ({ver}) de confiance {confidence}")
    for path in sorted((ROOT / "src").rglob("*.[ch]pp")):
        for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
            for value in re.findall(r"0x(80[0-9A-Fa-f]{6})\b", line.split("//")[0]):
                if value not in ALLOWED and 0x80000400 <= int(value, 16) < 0x80800000:
                    print(f"{path.relative_to(ROOT).as_posix()}:{number} : adresse en dur 0x{value}")
                    errors += 1
    print(f"{count} adresses, {errors} erreur(s)")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
