#!/usr/bin/env python3
"""Extrait des caracteristiques par fonction d'un fichier asm splat/spimdisasm.

Usage : py func_features.py <fichier.s> [--min 0x80040000] [--rodata <rodata.s>]

Pour chaque fonction : adresse, taille, callees (jal), registres materiels
(lui 0xA4xx / 0xBFC0 / 0xA460...), instructions COP0 / speciales (eret, cache,
tlb*, mfc0/mtc0, sync, syscall, break), FPU, references aux chaines.
Lecture seule : n'ecrit rien sur disque.
"""
import re
import sys
import argparse

FUNC_RE = re.compile(r"^\s*nonmatching (\S+), (0x[0-9A-Fa-f]+)")
INSN_RE = re.compile(r"^\s*/\* ([0-9A-F]+) ([0-9A-F]{8}) ([0-9A-F]{8}) \*/\s+(\S+)\s*(.*)$")


def parse(path):
    funcs = []
    cur = None
    with open(path, encoding="utf-8") as f:
        for line in f:
            m = FUNC_RE.match(line)
            if m:
                cur = {"name": m.group(1), "size": int(m.group(2), 16), "insns": []}
                funcs.append(cur)
                continue
            m = INSN_RE.match(line)
            if m and cur is not None:
                rom, vram, word, op, args = m.groups()
                if not cur["insns"]:
                    cur["vram"] = int(vram, 16)
                    cur["rom"] = int(rom, 16)
                cur["insns"].append((int(vram, 16), int(word, 16), op, args))
    return funcs


def features(fn):
    callees, hw, special, fpu = [], set(), set(), 0
    for va, word, op, args in fn["insns"]:
        if op == "jal":
            callees.append(args.strip())
        if op == "lui":
            m = re.search(r"(0x[0-9A-Fa-f]+)\s*$", args)
            imm = None
            if m:
                imm = int(m.group(1), 16)
            else:
                m = re.search(r"%hi\(D_(A4[0-9A-F]{6}|BFC[0-9A-F]{5})\)", args)
                if m:
                    imm = int(m.group(1), 16) >> 16
                m2 = re.search(r"\((0x[0-9A-F]+) >> 16\)", args)
                if m2:
                    imm = int(m2.group(1), 16) >> 16
            if imm is not None and (0xA400 <= imm <= 0xA4FF or imm in (0xBFC0, 0x1FC0, 0xA000, 0x8000)):
                hw.add(hex(imm))
        if op in ("mfc0", "mtc0", "eret", "cache", "tlbwi", "tlbp", "tlbr", "tlbwr",
                  "sync", "syscall", "break", "teq", "dmfc0", "dmtc0", "lwc1", "ctc1", "cfc1",
                  "ld", "sd", "dsll32", "ddivu", "ddiv", "dmultu"):
            special.add(op)
        if op.endswith(".s") or op.endswith(".d") or op.startswith("cvt."):
            fpu += 1
    return callees, sorted(hw), sorted(special), fpu


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("asm")
    ap.add_argument("--min", default="0x0")
    ap.add_argument("--max", default="0xFFFFFFFF")
    a = ap.parse_args()
    lo, hi = int(a.min, 16), int(a.max, 16)
    for fn in parse(a.asm):
        if not (lo <= fn["vram"] < hi):
            continue
        callees, hw, special, fpu = features(fn)
        print(f"{fn['vram']:08X} {fn['size']:5X} {fn['name']:<28} "
              f"calls={','.join(c.replace('func_', '') for c in callees)} "
              f"hw={','.join(hw)} sp={','.join(special)} fpu={fpu}")


if __name__ == "__main__":
    main()
