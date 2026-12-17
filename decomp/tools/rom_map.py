#!/usr/bin/env python3
"""Carte grossiere d'une ROM N64 (lecture seule) : entropie par bloc,
proportion de zeros/0xFF, recherche d'en-tetes de compression connus.

Usage : py decomp/tools/rom_map.py <rom.z64> [--block 0x10000] [--start 0] [--end N]
"""
import argparse, math, re, sys
from collections import Counter

MAGICS = [b"Yay0", b"Yaz0", b"MIO0", b"\x1f\x8b\x08", b"PERS-SZP", b"LZ4", b"FLA2"]

def entropy(b):
    if not b:
        return 0.0
    c = Counter(b)
    n = len(b)
    return -sum(v / n * math.log2(v / n) for v in c.values())

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("rom")
    ap.add_argument("--block", type=lambda x: int(x, 0), default=0x10000)
    ap.add_argument("--start", type=lambda x: int(x, 0), default=0)
    ap.add_argument("--end", type=lambda x: int(x, 0), default=None)
    a = ap.parse_args()
    with open(a.rom, "rb") as f:
        d = f.read()
    end = a.end or len(d)
    print(f"# taille={len(d):#x}")
    for off in range(a.start, end, a.block):
        b = d[off:min(off + a.block, end)]
        z = b.count(0) / len(b)
        ff = b.count(0xFF) / len(b)
        print(f"{off:#08x}  H={entropy(b):.2f}  zero={z:.2f}  ff={ff:.2f}")
    for m in MAGICS:
        hits = [h.start() for h in re.finditer(re.escape(m), d)]
        print(f"magic {m!r}: {len(hits)} {[hex(h) for h in hits[:10]]}")

if __name__ == "__main__":
    sys.exit(main())
