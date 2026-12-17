#!/usr/bin/env python3
"""Estime les frontieres de fichiers source du code jeu a partir des
references .rodata (la .rodata est emise par fichier, dans l'ordre de link,
et chaque fichier qui utilise assert() contient la chaine de son nom).

Usage : py file_boundaries.py <text.s> <rodata.s> [--max 0x80044B80]

Methode :
 1. reperer les chaines "*.c" dans la .rodata -> ancres (adresse, fichier) ;
 2. une reference .rodata d'une fonction est attribuee au fichier dont
    l'ancre est la plus proche *avant ou apres* : on utilise des
    intervalles [ancre_i - marge, ancre_i+1 - marge[ ; la marge vient du fait
    que le nom de fichier n'est pas forcement la 1re donnee du fichier ;
 3. affichage, pour chaque fonction, du vote ; puis des plages contigues.
Lecture seule.
"""
import argparse
import re
from bisect import bisect_right


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("text")
    ap.add_argument("rodata")
    ap.add_argument("--max", default="0x80044B80")
    ap.add_argument("-v", action="store_true")
    a = ap.parse_args()
    lim = int(a.max, 16)

    anchors = []
    for line in open(a.rodata, encoding="utf-8"):
        m = re.match(r'^\s*/\* [0-9A-F]+ ([0-9A-F]{8}) \*/ \.asciz "([^"]*\.c)"', line)
        if m:
            anchors.append((int(m.group(1), 16), m.group(2).split("/")[-1]))
    anchors.sort()
    # Bornes de .rodata par fichier : on suppose que chaque fichier commence
    # apres la fin des donnees referencees par le fichier precedent ; a defaut,
    # on prend l'ancre elle-meme comme debut.
    starts = [a_ for a_, _ in anchors]

    funcs = []
    cur = None
    for line in open(a.text, encoding="utf-8"):
        m = re.match(r"^glabel (\S+)", line)
        if m:
            cur = {"name": m.group(1), "refs": []}
            funcs.append(cur)
            continue
        m = re.match(r"^\s*/\* [0-9A-F]+ ([0-9A-F]{8})", line)
        if m and cur is not None and "va" not in cur:
            cur["va"] = int(m.group(1), 16)
        if cur is None:
            continue
        for d in re.findall(r"[DL]_(8006[0-9A-F]{4}|8005F[A-F][0-9A-F]{2})", line):
            v = int(d, 16)
            if 0x8005FA90 <= v < 0x80061110:
                cur["refs"].append(v)

    rows = []
    for f in funcs:
        if f.get("va", 0) >= lim:
            continue
        votes = {}
        for r in f["refs"]:
            i = bisect_right(starts, r) - 1
            name = anchors[i][1] if i >= 0 else "<avant " + anchors[0][1] + ">"
            votes[name] = votes.get(name, 0) + 1
        rows.append((f["va"], f["name"], votes, min(f["refs"]) if f["refs"] else None))
        if a.v:
            print(f"{f['va']:08X} {f['name']:<16} {votes}")

    # Plages contigues (fonctions sans vote rattachees au bloc courant)
    print("--- plages ---")
    cur_file, start, last_ref = None, None, None
    for va, name, votes, mn in rows:
        if not votes:
            continue
        best = max(votes, key=votes.get)
        if best != cur_file:
            if cur_file is not None:
                print(f"{start:08X}  {cur_file}")
            cur_file, start = best, va
    if cur_file is not None:
        print(f"{start:08X}  {cur_file}")


if __name__ == "__main__":
    main()
