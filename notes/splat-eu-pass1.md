# splat - Top Gear Overdrive (Europe) - passe 1

## Outils
- splat64 0.50.1 (spimdisasm 1.43.0), Python 3.14.10, installe via `py -m pip install "splat64[mips]"`.
- Config : `decomp/versions/eu/splat.yaml` ; symboles : `decomp/versions/eu/symbols/symbol_addrs.txt`.
- Commande : `cd decomp/versions/eu && py -m splat split splat.yaml` (log : `notes/splat-eu-pass1.log`).
- Script : `decomp/tools/rom_map.py` (entropie par bloc + recherche d'en-tetes de compression, lecture seule).
- Sorties (toutes ignorees par git, verifie avec `git check-ignore` / `git status`) : `asm/`, `assets/`, `build/` sous `decomp/versions/eu/`.
  `include/` (macro.inc, labels.inc, include_asm.h) est genere par splat mais ne contient rien de la ROM.

## En-tete
- NRCP rev 0, entree 0x80000400, champ libultra 0x00001449 => libultra **2.0I**.
- IPL3 : CRC32(0x40-0x1000) = 0x90BB6CB5 => CIC-6102/7101 (standard, chargement 1 Mo a 0x80000400).

## Code d'entree (0x1000, VRAM 0x80000400, hasm, 0x50 octets)
- Clear BSS : 0x800616E0, taille 0xC82D0 (fin 0x801299B0).
- `$sp` = 0x800F88C0, saut vers 0x80000450 (fonction d'init : clear 0x80140000-0x803FFFFF puis remplissage 0xAA de piles via func_8004DFF0 (memset probable)).

## Segment principal `main` (ROM 0x1050-0x622E0, VRAM 0x80000450-0x800616E0)
| ROM | VRAM | Contenu | Type splat |
|---|---|---|---|
| 0x01050-0x500B0 | 0x80000450-0x8004F4B0 | .text CPU (0x4F060 o, **668 fonctions**) | asm |
| 0x500B0-0x50180 | 0x8004F4B0 | rspboot (0xD0) | bin |
| 0x50180-0x51510 | 0x8004F580 | F3DEX2 "fifo 2.06" text (0x1390) | bin |
| 0x51510-0x526A0 | 0x80050910 | L3DEX2 "fifo 2.06" text (0x1190) | bin |
| 0x526A0-0x60690 | 0x80051AA0 | .data (inclut data F3DEX2 @0x8005F280, L3DEX2 @0x8005F6A0) | data |
| 0x60690-0x622E0 | 0x8005FA90 | .rodata (jumptable + chaines, suggestion splat) | rodata |
| - | 0x800616E0-0x801299B0 | .bss (0xC82D0) | bss |

- Pas de microcode audio (aspMain) : audio en MP3 decode sur CPU (`c/smallmp3.c`, `c/sndmix.c`).
- Aucune instruction invalide dans .text, `undefined_funcs_auto` vide, 69 symboles non definis
  (registres materiels 0xA4xxxxxx, 0x800003xx osTvType/osMemSize..., adresses physiques des ucodes,
  offsets ROM, taille BSS) : normal pour une passe 1.

## Compilateur (provisoire : GCC)
- 0 `move` encode en `or` (IDO) contre 3672 `addu rd, rs, $zero` (GNU as).
- Sauvegarde de `$ra` le plus souvent a 0x10(sp) (cadres GCC o32), 41 `sw $fp`.
- Libultra sans `or` non plus => probablement libgultra (KMC GCC 2.7.2 ou SN64). A confirmer par
  comparaison de fonctions libultra connues (ex. bcopy/bzero, osCreateThread).
- Fichiers sources vus dans les assert : `c/main.c`, `c/pad.c`, `c/ren_n64.c`, `../c/game.c`, `camera.c`,
  `displayobj.c`, `logos.c`, `menu.c`, `shop.c`, `vehicle.c`, `ai.c`, `race_main.c`, `track.c`, `math3d.c`,
  `list.c`, `c/compress.c`, `particle.c`, `c/smallmp3.c`, `c/sndmix.c`.

## libultra
- Code utilisant les registres materiels : 0x80046210-0x8004C2DC ; `eret` unique a 0x800493DC
  (__osException / __osDispatchThread dans cette zone). libultra estimee ~0x80045xxx-0x8004F4B0.
- Identifies par chaines d'assert (ajoutes a symbol_addrs) : __osSiRawReadIo 0x80046950,
  __osSiRawWriteIo 0x800469E0, osPiRawReadIo 0x80046D60, __osSpRawStartDma 0x80049990,
  osEPiRawReadIo 0x8004C040. Chaine " +-#0" (_Printf) et ":sqrt" en rodata.
- Presence de ces asserts : libultra compilee avec assertions (variante _d ?) a verifier.

## Carte ROM
| ROM | Contenu |
|---|---|
| 0x000000-0x000040 | en-tete |
| 0x000040-0x001000 | IPL3 6102 |
| 0x001000-0x0622E0 | entry + main (code/donnees, non compresse) |
| 0x0622E0-0x062630 | 4 tables de fichiers, copiees en RAM au boot par func_80007570(dst, rom, len) |
| 0x062630-0x15F210 | res_bank0 (table0, 7 entrees) |
| 0x15F210-0x1DA4C0 | res_bank1 (table1, 16 entrees, base en dur dans le code) |
| 0x1DA4C0-0x284730 | res_bank2 (table2, 18 entrees, base en dur) |
| 0x284730-0xBC8330 | res_bank3 (base en dur ; zone 0x700000+ pleine de syncs MP3 => musique) |
| 0xBC8330-0xBE64A0 | res_bank4 (base en dur, references 0x8004405C/0x80044B00) |
| 0xBE64A0-0xC00000 | padding 0xFF |

- Entropie 7.9-8.0 bits/octet de 0x64000 a 0xBE64A0 : donnees compressees partout (hors MP3).
- Aucun en-tete Yay0/Yaz0/MIO0/gzip/PERS-SZP : compression maison (`c/compress.c`).
- Tables : entrees 16 o `{0, 0xFFFFFFFF, offset, taille}` ; hypothese : offset compresse relatif a la
  base de banque, taille = taille decompressee (ratios 0.24-0.57). table3 a un format different
  (offsets ROM absolus ex. 0x443A98, 0x455C10, 0x472AF8).
- Chargement : func_8003CF18(dst, base+offset) appele depuis 0x80006264-0x80006390 (chargeur + decompression probable).
- Pas d'overlay de code detecte (aucun autre bloc MIPS hors segment principal ; a confirmer apres
  decompression des banques).

## Problemes / remarques
- `assets/filetable.bin` et `assets/resources.bin` : restes perimes de la 1re execution (segmentation
  remplacee). Non supprimes (regle CLAUDE.md) ; a effacer avec accord.
- .text en un seul fichier `asm/1050.s` (5 Mo) : decoupage en fichiers non fait.
- Frontiere data/rodata (0x60690) issue d'une heuristique splat.

## Prochaines etapes
1. Identifier libultra par signatures (comparaison avec libgultra 2.0I) et separer game/libultra en sous-segments.
2. Analyser func_80007570 (DMA), func_8003CF18 et compress.c : ecrire un decompresseur dans decomp/tools/.
3. Determiner si des banques contiennent du code (overlays) apres decompression.
4. Generer l'ELF avec symboles (build splat + ld) pour N64Recomp.
