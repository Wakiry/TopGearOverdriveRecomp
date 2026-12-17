#!/usr/bin/env python3
"""Decompresseur du format maison de Top Gear Overdrive (c/compress.c).

Reimplementation fidele de func_8003CF18 (version Europe NRCP rev 0) :
LZ77 + deux arbres de Huffman semi-statiques (frequences stockees dans le flux).
Voir notes/decompress-eu.md pour la description complete.

Usage :
  py decomp/tools/tgo_decompress.py ROM --rom-offset 0x62630 [-o DIR]
  py decomp/tools/tgo_decompress.py ROM --table 1 --index 3   [-o DIR]
  py decomp/tools/tgo_decompress.py ROM --all                  [-o DIR] [--list]

Lecture seule de la ROM ; sortie par defaut : decomp/versions/eu/build/decompressed/
(ignore par git). Ne jamais versionner les fichiers produits.
"""
import argparse
import os
import struct
import sys

# --- Constantes EU (adresses ROM) -------------------------------------------------
# Tables copiees en RAM au boot (func_80000450 -> func_80007570).
# Cle : numero de table dans l'ordre ROM ; valeur : (debut, fin, base des offsets,
# type logique utilise par le chargeur func_80006xxx, adresse RAM).
TABLES_EU = {
    0: (0x622E0, 0x62350, 0x062630, 1, 0x800FD8C0),
    1: (0x62350, 0x62450, 0x15F210, 0, 0x80101FC0),
    2: (0x62450, 0x62570, 0x1DA4C0, 2, 0x80116CC0),
    3: (0x62570, 0x62630, 0x284730, 3, 0x80129880),
}

CHUNK_BITS = 0x1000  # tampons DMA de 0x200 octets (double buffering)


class BitReader:
    """Flux de bits MSB-first, contigu a partir de l'adresse source (alignee sur 8)."""

    def __init__(self, data, start):
        self.d = data
        self.base = start
        self.pos = 0  # en bits depuis start

    def _byte(self, i):
        i += self.base
        return self.d[i] if i < len(self.d) else 0

    def bit(self):
        b = (self._byte(self.pos >> 3) >> (7 - (self.pos & 7))) & 1
        self.pos += 1
        return b

    def bits(self, n):
        v = 0
        for _ in range(n):
            v = (v << 1) | self.bit()
        return v

    def peek32(self):
        o = self.pos >> 3
        return (self._byte(o) << 24) | (self._byte(o + 1) << 16) | \
               (self._byte(o + 2) << 8) | self._byte(o + 3)


def _bitlen(n):  # func_8003C6D0
    c = 0
    while n:
        n >>= 1
        c += 1
    return c


def _siftdown(heap, i, n, freq):  # func_8003C7B4
    x = heap[i]
    fx = freq[x]
    c = 2 * i + 1
    while c < n:
        if c < n - 1 and freq[heap[c + 1]] < freq[heap[c]]:
            c += 1
        if freq[heap[c]] < fx:
            heap[i] = heap[c]
            i = c
            c = 2 * c + 1
        else:
            break
    heap[i] = x


class HuffTree:
    """Arbre construit par func_8003C868 ; init par func_8003C784(t, min, max, esc_bits, freq_bits, buf)."""

    def __init__(self, br, vmin, vmax, esc_bits, freq_bits):
        self.vmin, self.vmax = vmin, vmax
        self.esc_bits, self.freq_bits = esc_bits, freq_bits
        n = vmax - vmin + 2  # symboles 0..n-1 ; n-1 = echappement
        self.n = n
        freq = [0] * (2 * n)
        heap = []
        count = br.bits(_bitlen(n))
        for i in range(count):
            f = br.bits(freq_bits) if freq_bits else 0
            freq[i] = f
            if f:
                heap.append(i)
        i = 0
        while len(heap) < 2:  # au moins deux feuilles
            if freq[i] == 0:
                heap.append(i)
                freq[i] = 1
            i += 1
        hn = len(heap)
        for i in range(hn // 2, -1, -1):
            _siftdown(heap, i, hn, freq)
        self.left = {}
        self.right = {}
        k = 0
        while hn >= 2:
            a = heap[0]
            heap[0] = heap[hn - 1]
            hn -= 1
            _siftdown(heap, 0, hn, freq)
            b = heap[0]
            assert freq[a] and freq[b] and freq[b] >= freq[a], "compress.c assert 0xD3-0xD5"
            node = n + k
            self.left[node], self.right[node] = a, b
            k += 1
            freq[node] = freq[a] + freq[b]
            freq[a] = freq[b] = 0
            heap[0] = node
            _siftdown(heap, 0, hn, freq)
        self.root = n + k - 1
        # Table de prefixes 6 bits (func_8003C6EC) : lut[t] = (noeud, profondeur)
        self.lut = []
        for t in range(64):
            node, depth, m = self.root, 0, t << 26
            while depth < 6 and node >= n:
                node = self.right[node] if m & 0x80000000 else self.left[node]
                depth += 1
                m = (m << 1) & 0xFFFFFFFF
            self.lut.append((node, depth))

    def decode(self, br):
        n = self.n
        if (br.pos % CHUNK_BITS) < 0xFC0:
            # Chemin rapide : fenetre de 24 bits + table 6 bits (bits au-dela = 0).
            w = ((br.peek32() << (br.pos & 7)) & 0xFFFFFFFF) >> 8
            node, ln = self.lut[w >> 18]
            w <<= ln
            while node >= n:
                node = self.right[node] if w & 0x800000 else self.left[node]
                w <<= 1
                ln += 1
            br.pos += ln
        else:
            node = self.root
            while node >= n:
                node = self.right[node] if br.bit() else self.left[node]
        if node == n - 1:  # echappement : valeur brute sur esc_bits
            return br.bits(self.esc_bits) if self.esc_bits else 0
        return self.vmin + node


def decompress(rom, src, max_out=None, base=None):
    """Decompresse le flux commencant a l'offset ROM src. Retourne (bytes, taille_compressee, nb_skip).

    base : contenu initial de la destination. Le jeu decompresse les entrees "delta" de la
    table 3 (champ link != -1) par-dessus la ressource liee ; les references dist == 0x800
    laissent alors les octets de la base en place.
    """
    if src & 7:
        raise ValueError("source non alignee sur 8 (assert compress.c 0x12C)")
    br = BitReader(rom, src)
    size = br.bits(22)
    if max_out is not None and size > max_out:
        raise ValueError("taille annoncee 0x%X > maximum 0x%X" % (size, max_out))
    lens = HuffTree(br, 0, 0x200, 0, 9)    # D_800EAD88
    dists = HuffTree(br, 0, 0x800, 0, 9)   # D_800EAE60
    out = bytearray(size)
    if base is not None:
        out[:min(size, len(base))] = base[:size]
    o = 0
    skips = 0
    while o < size:
        ln = lens.decode(br)
        if ln == 0:
            out[o] = br.bits(8)
            o += 1
            continue
        dist = dists.decode(br) + 1
        if dist == 0x800:
            # Pas de copie : la destination est laissee telle quelle (base ou 0).
            skips += 1
        else:
            if dist > o:
                raise ValueError("distance 0x%X hors fenetre a 0x%X" % (dist, o))
            for _ in range(ln):
                if o < size:
                    out[o] = out[o - dist]
                o += 1
            continue
        o += ln
    return bytes(out[:size]), (br.pos + 7) >> 3, skips


def read_table(rom, t):
    start, end, base, ltype, ram = TABLES_EU[t]
    ents = []
    for i, off in enumerate(range(start, end, 16)):
        z, link, o, sz = struct.unpack(">IiII", rom[off:off + 16])
        ents.append({"index": i, "link": link, "offset": o, "size": sz, "rom": base + o})
    return ents


def _base_of(rom, ents, e):
    """Entree delta (link != -1, table 3 / func_80006490) : renvoie un callable produisant la base."""
    if e["link"] < 0:
        return None
    b = ents[e["link"]]
    return lambda: decompress(rom, b["rom"])[0]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("rom")
    ap.add_argument("--rom-offset", type=lambda s: int(s, 0))
    ap.add_argument("--table", type=int, choices=sorted(TABLES_EU))
    ap.add_argument("--index", type=int)
    ap.add_argument("--all", action="store_true", help="toutes les entrees des 4 tables")
    ap.add_argument("--list", action="store_true", help="affiche l'inventaire sans ecrire")
    here = os.path.dirname(os.path.abspath(__file__))
    ap.add_argument("-o", "--out", default=os.path.join(here, "..", "versions", "eu", "build", "decompressed"))
    a = ap.parse_args()

    rom = open(a.rom, "rb").read()
    if rom[:4] != b"\x80\x37\x12\x40":
        sys.exit("ROM non big-endian (.z64) attendue")

    jobs = []
    if a.rom_offset is not None:
        jobs.append(("rom_%06X" % a.rom_offset, a.rom_offset, None, None))
    if a.table is not None:
        ents = read_table(rom, a.table)
        sel = ents if a.index is None else [ents[a.index]]
        for e in sel:
            jobs.append(("t%d_%02d_%06X" % (a.table, e["index"], e["rom"]), e["rom"], e["size"], _base_of(rom, ents, e)))
    if a.all:
        for t in sorted(TABLES_EU):
            ents = read_table(rom, t)
            for e in ents:
                jobs.append(("t%d_%02d_%06X" % (t, e["index"], e["rom"]), e["rom"], e["size"], _base_of(rom, ents, e)))
    if not jobs:
        ap.error("indiquer --rom-offset, --table [--index] ou --all")

    if not a.list:
        os.makedirs(a.out, exist_ok=True)
    print("%-20s %8s %8s %8s %8s %6s %s" % ("nom", "rom", "csize", "dsize", "table", "ratio", "skips"))
    for name, src, tsize, base in jobs:
        try:
            data, csize, skips = decompress(rom, src, base=base() if base else None)
        except Exception as ex:  # noqa: BLE001
            print("%-20s %08X ERREUR %s" % (name, src, ex))
            continue
        ts = "%08X" % tsize if tsize is not None else "-"
        print("%-20s %08X %08X %08X %8s %6.3f %d" % (name, src, csize, len(data), ts, csize / max(1, len(data)), skips))
        if not a.list:
            with open(os.path.join(a.out, name + ".bin"), "wb") as f:
                f.write(data)


if __name__ == "__main__":
    main()
