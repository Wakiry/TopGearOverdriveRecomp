#!/usr/bin/env python3
"""Porte les symboles d'une version decompilee (defaut : eu) vers une autre ROM.

Usage (racine du depot ou n'importe quel dossier) :
    py decomp/tools/port_symbols.py --to us [--from eu] [--rom <ROM.z64>]
        [--extra <fichier.txt>]... [--report <fichier.md>] [--dry-run]

Entrees :
  * version source : decomp/versions/<from>/ deja construite par decomp/build.py
    (asm/, build/tgo_<from>.ld, build/tgo_<from>.sym.txt, symbols/symbol_addrs.txt) ;
  * ROM cible (lecture seule) ; par defaut target_path de versions/<to>/splat.yaml ;
  * versions/<to>/symbols/local_addrs.txt (facultatif) : fonctions propres a la cible,
    format splat, saisies a la main ; elles ne sont jamais proposees a un nom source ;
  * versions/<to>/symbols/map_fixes.tsv (facultatif) : correspondances tranchees a la main,
    prioritaires : adresse source, adresse cible ou `-` (absente), raison ;
  * versions/<from>/symbols/extra_addrs.txt (facultatif) et --extra : adresses sources
    supplementaires a traduire, une par ligne : `adresse  provenance` (code PC, outils, hooks).
Sorties :
  * versions/<to>/symbols/symbol_addrs.txt : noms portes (+ local_addrs.txt recopie) ;
  * versions/<to>/symbols/<from>_map.tsv : adresse source, adresse cible, nom, confiance, type, preuve ;
  * --report : differences de code reelles, conflits, symboles sans correspondance.

Methode :
 1. fonctions : la ROM cible est decoupee (cibles de jal, jr $ra, debuts trouves par sequence
    exacte), puis appariee : dans l'ordre pour le code du jeu, sans ordre pour les
    bibliotheques (l'ordre de link de libultra change d'une version a l'autre) ;
 2. instructions : alignement global (Needleman-Wunsch) a l'interieur de chaque paire, avec les
    immediats relogeables et les cibles de saut masques ;
 3. donnees : chaque %hi/%lo et chaque jal source aligne donne un vote (adresse source ->
    adresse cible lue dans la ROM cible) ; les pointeurs contenus dans les donnees
    initialisees votent a leur tour ;
 4. symboles sans vote : encadres par deux voisins de meme decalage (moyenne) ou confirmes par
    le contenu (haute) ; sinon l'adresse cible est `?` et les candidats sont en preuve.
Confiance : haute, moyenne, douteuse (a verifier a la main), absente (n'existe pas dans la cible),
sans_objet (remplissage a zero jamais reference, cree par splat autour d'un symbole de taille connue).
"""
from __future__ import annotations

import argparse
import bisect
import collections
import difflib
import re
import struct
import sys
from pathlib import Path

DECOMP = Path(__file__).resolve().parents[1]
DELTA = 0x80000450 - 0x1050      # vram = rom + DELTA dans le segment main (et entry)
GAME_END_NAME = "guMtxF2L"       # premiere fonction de bibliotheque
AUTO = re.compile(r"^(D|jtbl|func)_[0-9A-F]{6,8}$")


def s16(x: int) -> int:
    return ((x & 0xFFFF) ^ 0x8000) - 0x8000


def mask(w: int) -> int:
    """Jeton d'une instruction : immediats relogeables et cibles j/jal effaces."""
    op = w >> 26
    if op in (2, 3):
        return op << 26
    if op in (8, 9, 13, 15) or op >= 32:
        return w & 0xFFFF0000
    return w


class Func:
    def __init__(self, name: str, file: str):
        self.name, self.file = name, file
        self.start = self.end = 0
        self.reloc: dict[int, tuple[str, int]] = {}  # vram -> (hi|lo, adresse resolue)


class Source:
    """Version source, lue dans les sorties de splat et de nm."""

    def __init__(self, ver: str):
        self.dir = DECOMP / "versions" / ver
        base = f"tgo_{ver}"
        need = [self.dir / "build" / f"{base}.ld", self.dir / "build" / f"{base}.sym.txt"]
        for p in need:
            if not p.exists():
                sys.exit(f"ERREUR : {p} absent, lancer d'abord decomp/build.py --version {ver}")
        self.elf_syms: list[tuple[int, str, str]] = []
        self.addr: dict[str, int] = {}
        for line in need[1].read_text().splitlines():
            m = re.match(r"([0-9a-f]+) (\w) (\S+)$", line)
            if m:
                a = int(m[1][-8:], 16)
                self.elf_syms.append((a, m[2], m[3]))
                self.addr.setdefault(m[3], a)
        self.rom = rom_of(self.dir)
        self.funcs: list[Func] = []
        self.ptr: dict[int, int] = {}      # donnees : adresse du mot -> valeur (pointeur symbolique)
        self.sections: list[tuple[int, int, str]] = []
        objs = dict.fromkeys(re.findall(r"build/(asm/[^\s()]+)\.o\(", need[0].read_text()))
        for o in objs:
            self._parse(o)
        self.funcs.sort(key=lambda f: f.start)

    def value(self, expr: str) -> int | None:
        m = re.match(r"([\w.$]+)(?:\s*([+-])\s*(0x[0-9A-Fa-f]+|\d+))?$", expr.strip())
        if not m or m[1] not in self.addr:
            return None
        off = int(m[3], 0) if m[3] else 0
        return self.addr[m[1]] + (off if m[2] != "-" else -off)

    def _parse(self, obj: str) -> None:
        path = self.dir / (obj + ".s")
        if not path.exists():
            return
        data = "/data/" in obj
        cur = None
        lo = hi = None
        for line in path.read_text(encoding="utf-8").splitlines():
            m = re.match(r"\s*/\* (?:([0-9A-F]+) )?([0-9A-F]{8})(?: ([0-9A-F]{8}))? \*/\s*(.*)", line)
            if not m:
                g = re.match(r"(glabel|endlabel) (\S+)", line)
                if g and g[1] == "glabel":
                    cur = Func(g[2], obj[4:])
                    self.funcs.append(cur)
                elif g:
                    cur = None
                continue
            v = int(m[2], 16)
            lo = v if lo is None else lo
            hi = v + 4
            if cur is not None:
                cur.start = cur.start or v
                cur.end = v + 4
                r = re.search(r"%(hi|lo)\(([^)]+)\)", m[4])
                if r:
                    a = self.value(r[2])
                    if a is not None:
                        cur.reloc[v] = (r[1], a)
            elif data:
                r = re.match(r"\.word (\.?[A-Za-z_][\w.]*(?: [+-] 0x[0-9A-F]+)?)", m[4])
                if r and m[3]:
                    self.ptr[v] = int(m[3], 16)
        if lo is not None:
            self.sections.append((lo, hi, obj[4:]))


def rom_of(vdir: Path) -> bytes:
    m = re.search(r"^\s*target_path:\s*(.+?)\s*$", (vdir / "splat.yaml").read_text(encoding="utf-8"), re.M)
    return (vdir / m[1]).resolve().read_bytes()


def words(rom: bytes) -> tuple[int, ...]:
    return struct.unpack(">%dI" % (0x70000 // 4), rom[:0x70000])


def split_functions(ws, start: int, end: int, forced: set[int]) -> list[tuple[int, int]]:
    """Decoupe [start, end[ (offsets ROM) : cibles de jal, jr $ra final, eret."""
    starts = {r // 4 for r in forced}
    for i in range(start // 4, end // 4):
        if ws[i] >> 26 == 3:
            t = (0x80000000 | (ws[i] & 0x3FFFFFF) << 2) - DELTA
            if start <= t < end:
                starts.add(t // 4)
    out, i, stop = [], start // 4, end // 4
    while i < stop:
        while i < stop and ws[i] == 0:
            i += 1
        if i >= stop:
            break
        b = far = i
        while i < stop:
            w, op = ws[i], ws[i] >> 26
            if i > b and i in starts:
                break
            if op in (1, 4, 5, 6, 7, 20, 21, 22, 23) or (op == 17 and (w >> 21) & 31 == 8):
                far = max(far, i + 1 + s16(w))
            elif op == 2:
                t = ((0x80000000 | (w & 0x3FFFFFF) << 2) - DELTA) // 4
                if b < t < b + 0x800:
                    far = max(far, t)
            if w == 0x03E00008 and far <= i + 1:
                i += 2
                break
            if w == 0x42000018 and far <= i:
                i += 1
                break
            i += 1
        out.append((b * 4, i * 4))
    return out


def find_exact(tokens_src, tokens_dst, lo: int, hi: int) -> int | None:
    """Position unique d'une suite de jetons (>= 6 instructions) dans la cible."""
    n = len(tokens_src)
    if n < 6:
        return None
    hits = [i for i in range(lo, hi - n + 1)
            if tokens_dst[i] == tokens_src[0] and tokens_dst[i:i + n] == tokens_src]
    return hits[0] if len(hits) == 1 else None


def similarity(a, b) -> float:
    if a == b:
        return 1.0
    if min(len(a), len(b)) * 3 < max(len(a), len(b)):
        return 0.0
    sm = difflib.SequenceMatcher(None, a, b, False)
    return sm.ratio() if sm.quick_ratio() >= 0.5 else 0.0


def align(a, b) -> list[tuple[int, int]]:
    """Needleman-Wunsch en bande sur deux suites de mots bruts ; paires (i, j) alignees."""
    def score(x: int, y: int) -> float:
        if x == y:
            return 3.0
        if mask(x) == mask(y):
            return 2.8
        ox, oy = x >> 26, y >> 26
        if ox != oy:
            return -9.0
        if ox == 0 or ox == 17:
            return 1.0 if x & 0x3F == y & 0x3F else -9.0
        return 2.0 if x >> 16 == y >> 16 else 0.6

    pre = 0
    while pre < min(len(a), len(b)) and mask(a[pre]) == mask(b[pre]):
        pre += 1
    post = 0
    while post < min(len(a), len(b)) - pre and mask(a[-1 - post]) == mask(b[-1 - post]):
        post += 1
    pairs = [(i, i) for i in range(pre)]
    A, B = a[pre:len(a) - post], b[pre:len(b) - post]
    n, m = len(A), len(B)
    if n and m:
        band = abs(n - m) + 150
        prev = {j: -0.3 * j for j in range(0, min(m, band) + 1)}
        trace = []
        for i in range(1, n + 1):
            lo, hi = max(0, i - band), min(m, i + band)
            cur, tr = {}, {}
            for j in range(lo, hi + 1):
                best, how = -1e9, 0
                if j and j - 1 in prev:
                    best, how = prev[j - 1] + score(A[i - 1], B[j - 1]), 1
                if j in prev and prev[j] - 0.3 > best:
                    best, how = prev[j] - 0.3, 2
                if j - 1 in cur and cur[j - 1] - 0.3 > best:
                    best, how = cur[j - 1] - 0.3, 3
                cur[j], tr[j] = best, how
            trace.append(tr)
            prev = cur
        i, j, mid = n, m, []
        while i and j:
            how = trace[i - 1][j]
            if how == 1:
                mid.append((pre + i - 1, pre + j - 1))
                i, j = i - 1, j - 1
            elif how == 2:
                i -= 1
            else:
                j -= 1
        pairs += reversed(mid)
    pairs += [(len(a) - k, len(b) - k) for k in range(post, 0, -1)]
    return pairs


class Port:
    def __init__(self, src: Source, rom: bytes, local: dict[int, str]):
        self.src, self.rom, self.local = src, rom, local
        self.S, self.T = words(src.rom), words(rom)
        self.tS, self.tT = [mask(w) for w in self.S], [mask(w) for w in self.T]
        self.prefer: dict[int, int] = {}     # fonction source -> cible designee par ses appelants
        for _ in range(4):
            self.votes: dict[int, collections.Counter] = collections.defaultdict(collections.Counter)
            self.where: dict[tuple[int, int], list[int]] = collections.defaultdict(list)
            self.insn: dict[int, int] = {}       # instruction source -> instruction cible
            self.diffs: dict[str, list[str]] = {}
            self.match: dict[str, tuple[int, int, float]] = {}
            self.unmatched_dst: list[tuple[int, int]] = []
            self._functions()
            self._instructions()
            # Fonctions jumelles (__osSi*Access / __osPi*Access...) : les appelants tranchent.
            prefer = {}
            for f in src.funcs:
                c = self.votes.get(f.start)
                if c and f.name in self.match:
                    c = c.copy()
                    c[self.match[f.name][0] + DELTA] -= 1      # vote de la paire elle-meme
                    t, n = c.most_common(1)[0]
                    if n > 0:
                        prefer[f.start] = t
            if prefer == self.prefer:
                break
            self.prefer = prefer
        self.seen_ptr: set[int] = set()
        self.jumps: list[tuple[int, int, int, int]] = []
        self._pointers()

    # -- 1. fonctions ------------------------------------------------------
    def _functions(self) -> None:
        funcs = [f for f in self.src.funcs if f.start >= 0x80000450]
        text_end_src = max(f.end for f in funcs) - DELTA
        # Fin de .text cible : le microcode rspboot suit le code, identique dans toutes les versions.
        boot = self.src.rom[text_end_src + (-text_end_src % 16):][:0x40]
        self.text_end = self.rom.index(boot)
        lo, hi = 0x1050, self.text_end
        tok = {f.name: self.tS[(f.start - DELTA) // 4:(f.end - DELTA) // 4] for f in funcs}
        forced = {a - DELTA for a in self.local}
        for f in funcs:
            p = find_exact(tok[f.name], self.tT, lo // 4, hi // 4)
            if p is not None:
                forced.add(p * 4)
        dst = split_functions(self.T, lo, hi, forced)
        dtok = [self.tT[b // 4:e // 4] for b, e in dst]
        free = [k for k, (b, _) in enumerate(dst) if b + DELTA not in self.local]
        limit = self.src.addr[GAME_END_NAME]
        game = [f for f in funcs if f.start < limit]
        libs = [f for f in funcs if f.start >= limit]
        first_lib = next(k for k in range(len(dst)) if dtok[k] == tok[GAME_END_NAME])
        ent = next((f for f in self.src.funcs if f.start == 0x80000400), None)
        if ent is not None:             # segment entry : meme adresse et meme taille partout
            self.match[ent.name] = (0x1000, ent.end - DELTA, 1.0)
        # Jeu : programmation dynamique dans l'ordre.
        gd = [k for k in free if k < first_lib]
        n, m, band = len(game), len(gd), abs(len(game) - len(gd)) + 12
        best = [[0.0] * (m + 1) for _ in range(n + 1)]
        sim: dict[tuple[int, int], float] = {}
        for i in range(1, n + 1):
            for j in range(1, m + 1):
                v = max(best[i - 1][j], best[i][j - 1])
                if abs(i - j) <= band:
                    r = sim[i, j] = similarity(tok[game[i - 1].name], dtok[gd[j - 1]])
                    if r >= 0.4:
                        v = max(v, best[i - 1][j - 1] + r)
                best[i][j] = v
        i, j, used = n, m, set()
        while i and j:
            r = sim.get((i, j), 0)
            if r >= 0.4 and best[i][j] == best[i - 1][j - 1] + r:
                k = gd[j - 1]
                self.match[game[i - 1].name] = (*dst[k], r)
                used.add(k)
                i, j = i - 1, j - 1
            elif best[i][j] == best[i - 1][j]:
                i -= 1
            else:
                j -= 1
        # Bibliotheques : meilleur score d'abord, a egalite l'ordre relatif.
        cand = []
        ld = [k for k in free if k >= first_lib]
        for x, f in enumerate(libs):
            for y, k in enumerate(ld):
                r = similarity(tok[f.name], dtok[k])
                if r >= 0.6:
                    wish = self.prefer.get(f.start)
                    rank = 1 if wish is None else 0 if wish == dst[k][0] + DELTA else 2
                    cand.append((-r, rank, abs(x - y), f.name, k))
        for r, _, _, name, k in sorted(cand):
            if name not in self.match and k not in used:
                self.match[name] = (*dst[k], -r)
                used.add(k)
        self.unmatched_dst = [dst[k] for k in range(len(dst)) if k not in used]

    # -- 2. instructions ---------------------------------------------------
    def vote(self, a: int, b: int, at: int) -> None:
        self.votes[a][b] += 1
        self.where[a, b].append(at)

    def _instructions(self) -> None:
        import rabbitizer
        for f in self.src.funcs:
            if f.name not in self.match:
                continue
            b, e, _ = self.match[f.name]
            i0, j0 = (f.start - DELTA) // 4, b // 4
            A = self.S[i0:(f.end - DELTA) // 4]
            B = self.T[j0:e // 4]
            pairs = align(A, B)
            amap = {f.start + 4 * i: j0 + j for i, j in pairs}
            self.vote(f.start, b + DELTA, f.start)
            # Votes des couples lui/lo : le %hi de meme symbole et de meme registre le plus proche.
            ok_lo = set()
            his = [v for v, r in f.reloc.items() if r[0] == "hi"]
            for v, (kind, addr) in f.reloc.items():
                if kind != "lo" or v not in amap:
                    continue
                w = self.S[(v - DELTA) // 4]
                base = w >> 21 & 31
                c = [h for h in his if (self.S[(h - DELTA) // 4] >> 16 & 31) == base
                     and ((self.S[(h - DELTA) // 4] & 0xFFFF) << 16) + s16(w) == addr - (1 << 32 if addr >> 31 > 1 else 0)]
                c.sort(key=lambda h: (h > v, abs(h - v)))
                h = next((h for h in c if h in amap), None)
                if h is None:
                    continue
                tw, th = self.T[amap[v]], self.T[amap[h]]
                if th >> 26 != 15 or tw >> 26 != w >> 26 or (th >> 16 & 31) != (tw >> 21 & 31):
                    continue
                self.vote(addr, (((th & 0xFFFF) << 16) + s16(tw)) & 0xFFFFFFFF, v)
                ok_lo |= {v, h}
            out = []
            inv = {j: i for i, j in pairs}
            for i, w in enumerate(A):
                v = f.start + 4 * i
                if v not in amap:
                    out.append((v, None, w, None))
                    continue
                self.insn[v] = amap[v] * 4 + DELTA
                t = self.T[amap[v]]
                if w >> 26 == 3 and t >> 26 == 3:
                    self.vote(0x80000000 | (w & 0x3FFFFFF) << 2, 0x80000000 | (t & 0x3FFFFFF) << 2, v)
                elif w >> 26 == 2 and t >> 26 == 2:
                    x = 0x80000000 | (w & 0x3FFFFFF) << 2
                    y = 0x80000000 | (t & 0x3FFFFFF) << 2
                    if x in amap and amap[x] * 4 + DELTA != y:
                        out.append((v, self.insn[v], w, t))
                elif w != t and v not in ok_lo:
                    # Branchement : meme destination apres alignement -> simple decalage.
                    if mask(w) == w and w >> 16 == t >> 16 and (w >> 26 in (1, 4, 5, 6, 7, 17, 20, 21, 22, 23)):
                        d = amap.get(v + 4 + 4 * s16(w))
                        if d is not None and d == amap[v] + 1 + s16(t):
                            continue
                    out.append((v, self.insn[v], w, t))
            for j, t in enumerate(B):
                if j not in inv:
                    out.append((None, (j0 + j) * 4 + DELTA, None, t))
            if out:
                def key(o):
                    return o[1] if o[1] is not None else self.near(o[0])
                out.sort(key=key)

                def dis(w, v):
                    return "-" if w is None else re.sub(r"\s+", " ", rabbitizer.Instruction(w, v or 0).disassemble())
                self.diffs[f.name] = [
                    f"{'%08X' % a if a else '-':8} {dis(w, a):38} | {'%08X' % c if c else '-':8} {dis(t, c)}"
                    for a, c, w, t in out]

    def near(self, v: int) -> int:
        while v not in self.insn:
            v -= 4
            if v < 0x80000400:
                return 0
        return self.insn[v] + 1

    # -- 3. pointeurs dans les donnees ---------------------------------------
    def _pointers(self) -> None:
        for _ in range(4):
            keys = self.anchors()
            for v, value in self.src.ptr.items():
                if v in self.seen_ptr:
                    continue
                r = self.lookup(v, keys)
                if r is None:
                    continue
                t = self.word(r)
                if t is None or not 0x80000400 <= t < 0x80800000:
                    continue
                self.seen_ptr.add(v)
                if value in self.insn:           # etiquette de table de sauts
                    if self.insn[value] != t:
                        self.jumps.append((v, r, value, t))
                    continue
                self.vote(value, t, v)

    def word(self, a: int) -> int | None:
        r = a - DELTA
        return struct.unpack_from(">I", self.rom, r)[0] if 0x1000 <= r < len(self.rom) - 4 else None

    def best(self, a: int) -> tuple[int, bool] | None:
        """Adresse votee et unanimite."""
        c = self.votes.get(a)
        if not c:
            return None
        (t, n), *rest = c.most_common()
        return (t, True) if not rest else ((t, False) if n > rest[0][1] else None)

    def anchors(self) -> list[tuple[int, int]]:
        out = []
        for a in sorted(self.votes):
            b = self.best(a)
            if b and b[1] and a >= 0x80000400:
                out.append((a, b[0] - a))
        return out

    @staticmethod
    def bracket(a: int, keys) -> tuple[tuple | None, tuple | None]:
        i = bisect.bisect_right(keys, (a, 1 << 40))
        return (keys[i - 1] if i else None), (keys[i] if i < len(keys) else None)

    def lookup(self, a: int, keys) -> int | None:
        p, n = self.bracket(a, keys)
        if p and p[0] == a:
            return a + p[1]
        if p and n and p[1] == n[1]:
            return a + p[1]
        return None

    def same_content(self, a: int, size: int, d: int, keys) -> bool:
        """Contenu initialise identique aux pointeurs pres."""
        for v in range(a & ~3, a + max(size, 1), 4):
            x, y = struct.unpack_from(">I", self.src.rom, v - DELTA)[0], self.word((v + d) & ~3)
            if v in self.src.ptr:
                if x == y:
                    continue
                m = self.insn.get(x) or self.lookup(x, keys)
                if m is not None and m != y:
                    return False
            elif x != y:
                return False
        return True


def load_named(path: Path) -> list[tuple[str, int, str]]:
    out = []
    for line in path.read_text(encoding="utf-8").splitlines():
        m = re.match(r"([\w.]+)\s*=\s*(0x[0-9A-Fa-f]+);(.*)$", line)
        if m:
            out.append((m[1], int(m[2], 16), m[3]))
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--from", dest="src", default="eu")
    ap.add_argument("--to", dest="dst", required=True)
    ap.add_argument("--rom")
    ap.add_argument("--extra", action="append", default=[])
    ap.add_argument("--report")
    ap.add_argument("--dry-run", action="store_true")
    a = ap.parse_args()

    src = Source(a.src)
    ddir = DECOMP / "versions" / a.dst
    rom = Path(a.rom).read_bytes() if a.rom else rom_of(ddir)
    lpath = ddir / "symbols" / "local_addrs.txt"
    local = {v: n for n, v, _ in load_named(lpath)} if lpath.exists() else {}
    by_name = {n: v for v, n in local.items()}
    p = Port(src, rom, local)
    keys = p.anchors()
    starts = sorted({x for x, k, n in src.elf_syms if x >= 0x80000400 and not n.endswith(".NON_MATCHING")})
    used = set(src.ptr.values()) | {x[1] for f in src.funcs for x in f.reloc.values()}
    fixes: dict[int, tuple[int | None, str]] = {}
    fpath = ddir / "symbols" / "map_fixes.tsv"
    if fpath.exists():
        for line in fpath.read_text(encoding="utf-8").splitlines():
            if line and line[0] != "#":
                x, y, why = line.split("\t")
                fixes[int(x, 16)] = (None if y == "-" else int(y, 16), why)
    init = [s for s in src.sections if "/bss" not in s[2] and not s[2].endswith(".bss")]
    named = load_named(src.dir / "symbols" / "symbol_addrs.txt")
    funcs = {f.start: f for f in src.funcs}

    rows: dict[tuple[int, str], tuple] = {}

    def data_row(addr: int):
        """(cible | None, confiance, preuve) pour une adresse de donnee quelconque."""
        i = bisect.bisect_right(starts, addr)
        end = starts[i] if i < len(starts) else addr + 4
        initialised = any(s <= addr < e for s, e, _ in init)
        b = p.best(addr)
        prev, nxt = p.bracket(addr, keys)
        if b:
            t, unanimous = b
            n = sum(p.votes[addr].values())
            why = f"{n} ref."
            if not unanimous:
                return t, "douteuse", why + " en conflit : " + ", ".join(
                    f"{x:08X} x{c} (src {p.where[addr, x][0]:08X})" for x, c in p.votes[addr].most_common())
            if initialised and not p.same_content(addr, end - addr, t - addr, keys):
                return t, "haute", why + ", contenu different"
            return t, "haute", why
        if not prev or not nxt:
            return None, "douteuse", "hors des donnees encadrees"
        if prev[1] == nxt[1]:
            t = addr + prev[1]
            if initialised:
                if p.same_content(addr, end - addr, prev[1], keys):
                    return t, "haute", "encadree, contenu identique"
                return t, "moyenne", "encadree, contenu different"
            return t, "moyenne", f"encadree par {prev[0]:08X} et {nxt[0]:08X}"
        # Champ d'un symbole vote : le decalage du symbole contenant s'applique.
        i = bisect.bisect_right(starts, addr) - 1
        if i >= 0 and starts[i] == prev[0] and starts[i] != addr:
            return addr + prev[1], "moyenne", f"champ de {prev[0]:08X}"
        cands = sorted({prev[1], nxt[1]})
        if initialised:
            good = [d for d in cands if p.same_content(addr, end - addr, d, keys)]
            nonzero = any(src.rom[addr - DELTA:end - DELTA])
            if len(good) == 1 and nonzero:
                return addr + good[0], "haute", "contenu identique (un seul decalage voisin)"
        return None, "douteuse", "candidats " + " / ".join(f"{addr + d:08X}" for d in cands)

    def add(addr: int, name: str, kind: str) -> None:
        if (addr, name) in rows:
            return
        if addr in fixes:
            t, why = fixes[addr]
            rows[addr, name] = (t, "absente" if t is None else "haute", kind, "tranche a la main : " + why)
        elif addr < 0x80000400 or addr >= 0x80400000:
            rows[addr, name] = (addr, "haute", kind, "adresse fixe (hors du jeu)")
        elif addr in funcs or kind == "func":
            f = funcs.get(addr)
            if addr == 0x80000400:
                rows[addr, name] = (addr, "haute", kind, "entree")
            elif f is not None and f.name in by_name:
                rows[addr, name] = (by_name[f.name], "haute", kind, "autre implementation, identifiee a la main (local_addrs.txt)")
            elif f is None or f.name not in p.match:
                rows[addr, name] = (None, "absente", kind, "aucune fonction semblable dans la cible")
            else:
                b, e, r = p.match[f.name]
                t = b + DELTA
                callers = p.votes[addr]
                bad = [x for x in callers if x != t]
                nd = len(p.diffs.get(f.name, []))
                conf = "haute" if nd == 0 or r >= 0.9 or (sum(callers.values()) > 1 and not bad and r >= 0.6) else "moyenne"
                why = f"{sum(callers.values()) - 1} appel(s), " + ("code identique" if nd == 0 else f"{nd} instr. differentes, ressemblance {r:.3f}")
                if bad:
                    conf, why = "douteuse", why + ", appels vers " + ", ".join(
                        f"{x:08X} (src {p.where[addr, x][0]:08X})" for x in bad)
                rows[addr, name] = (t, conf, kind, why)
        elif addr in p.insn:
            t = p.insn[addr]
            w, x = p.S[(addr - DELTA) // 4], p.T[(t - DELTA) // 4]
            around = all(p.insn.get(addr + d) in (None, t + d) for d in (-4, 4)) and \
                (addr - 4 in p.insn or addr + 4 in p.insn)
            same = "identique" if w == x else "identique hors adresse" if mask(w) == mask(x) else f"DIFFERENTE {w:08X}/{x:08X}"
            conf = "douteuse" if mask(w) != mask(x) else "haute" if around else "moyenne"
            rows[addr, name] = (t, conf, "insn", "instruction " + same + ("" if around else ", voisines differentes"))
        elif 0x80000450 <= addr < p.text_end + DELTA and addr < src.funcs[-1].end:
            rows[addr, name] = (None, "absente", "insn", "instruction sans equivalent aligne")
        else:
            t, conf, why = data_row(addr)
            if t is None and addr not in used and name == f"D_{addr:08X}":
                conf, why = "sans_objet", "jamais reference dans la source ; " + why
            rows[addr, name] = (t, conf, kind, why)

    for n, v, opt in named:
        add(v, n, "func" if "type:func" in opt else "data")
    for f in src.funcs:
        add(f.start, f.name, "func")
    # Offsets ROM et tailles charges par lui/addiu (tables de fichiers, bases de ressources, taille du bss).
    for v in sorted(x for x in p.votes if 0x10000 <= x < 0x2000000):
        b = p.best(v)
        name = f"D_{v:X}"
        if b:
            rows[v, name] = (b[0], "haute" if b[1] else "douteuse", "rom", f"{sum(p.votes[v].values())} ref.")
        else:
            rows[v, name] = (None, "douteuse", "rom", "votes " + ", ".join(f"{x:X}" for x in p.votes[v]))
    skipped = 0
    for v, k, n in src.elf_syms:
        if n.endswith(".NON_MATCHING") or n.startswith("_MIPS") or k == "a" \
                or re.search(r"_(START|END|SIZE|VRAM|ROM_START|ROM_END|BSS_\w+)$", n) or v < 0x80000000:
            skipped += 1
            continue
        add(v, n, "data")
    extras = [src.dir / "symbols" / "extra_addrs.txt"] if (src.dir / "symbols" / "extra_addrs.txt").exists() else []
    for path in extras + [Path(x) for x in a.extra]:
        for line in path.read_text(encoding="utf-8").splitlines():
            m = re.match(r"\s*(0x[0-9A-Fa-f]{8})\s+(.+?)\s*$", line)
            if m:
                add(int(m[1], 16), m[2], "ref")

    table = sorted(rows.items())
    lines = ["# adresse_%s\tadresse_%s\tnom\tconfiance\ttype\tpreuve" % (a.src, a.dst)]
    for (v, n), (t, conf, kind, why) in table:
        lines.append(f"{v:08X}\t{'?' if t is None else '%08X' % t}\t{n}\t{conf}\t{kind}\t{why}")
    count = collections.Counter((r[2], r[1]) for r in rows.values())
    for (k, c), n in sorted(count.items()):
        print(f"{k:5} {c:9} {n}")
    print(f"{skipped} symboles de link ignores (_START, _END, _SIZE, .NON_MATCHING...)")

    # symbol_addrs.txt de la cible
    comment = ["// Symboles - Top Gear Overdrive, version %s. GENERE par decomp/tools/port_symbols.py --to %s :" % (a.dst.upper(), a.dst),
               "// ne pas modifier a la main (noms : symboles %s ; noms propres a cette version : local_addrs.txt)." % a.src.upper(),
               "// Correspondance complete et confiance de chaque adresse : %s_map.tsv" % a.src, ""]
    lost = []
    dst_syms = []
    for n, v, opt in named:
        if n in by_name:
            continue
        t, conf, kind, why = rows[v, n]
        if t is None or conf in ("absente",):
            lost.append((n, v, conf, why))
            continue
        if n in p.match:
            b, e, _ = p.match[n]
            opt = re.sub(r"size:0x[0-9A-Fa-f]+", f"size:0x{e - b:X}", opt)
        if conf != "haute":
            opt += f" [portage {conf}]" if opt.count("//") > 1 else f" // [portage {conf}]"
        dst_syms.append((t, f"{n} = 0x{t:08X};{opt}"))
    if lpath.exists():
        for n, v, opt in load_named(lpath):
            dst_syms.append((v, f"{n} = 0x{v:08X};{opt}"))
    dst_syms.sort(key=lambda x: x[0])
    body = comment + [s for _, s in dst_syms]
    if lost:
        body += ["", "// ---- Noms %s sans equivalent dans cette version ----" % a.src.upper()]
        body += [f"// {n} ({a.src} {v:08X}), {conf}, {why}" for n, v, conf, why in lost]

    rep = [f"# Portage {a.src} -> {a.dst} (genere par port_symbols.py)", "", "## Noms sans correspondance"]
    rep += [f"- {n} {v:08X} : {conf}, {why}" for n, v, conf, why in lost] or ["(aucun)"]
    rep += ["", "## Fonctions de la cible sans source"]
    rep += [f"- {b + DELTA:08X}-{e + DELTA:08X} (0x{e - b:X}) {p.local.get(b + DELTA, '???')}" for b, e in p.unmatched_dst] or ["(aucune)"]
    rep += ["", "## Correspondances douteuses"]
    rep += [f"- {v:08X} {n} -> {'?' if r[0] is None else '%08X' % r[0]} : {r[3]}" for (v, n), r in table if r[1] == "douteuse"] or ["(aucune)"]
    rep += ["", "## Tables de sauts divergentes"]
    rep += [f"- table {v:08X}->{r:08X} : {x:08X} -> {t:08X} (attendu {p.insn[x]:08X})" for v, r, x, t in p.jumps] or ["(aucune)"]
    rep += ["", "## Differences de code (source | cible), adresses relogees exclues"]
    for f in src.funcs:
        if f.name in p.diffs:
            rep += ["", f"### {f.name} ({f.file}, {f.start:08X}, {len(p.diffs[f.name])} lignes)"] + p.diffs[f.name]
    if a.report:
        Path(a.report).write_text("\n".join(rep) + "\n", encoding="utf-8", newline="\n")
    print(f"{len(lost)} nom(s) sans correspondance, {len(p.unmatched_dst)} fonction(s) cible sans source, "
          f"{len(p.diffs)} fonction(s) modifiee(s)")
    if not a.dry_run:
        (ddir / "symbols").mkdir(parents=True, exist_ok=True)
        (ddir / "symbols" / f"{a.src}_map.tsv").write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
        (ddir / "symbols" / "symbol_addrs.txt").write_text("\n".join(body) + "\n", encoding="utf-8", newline="\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
