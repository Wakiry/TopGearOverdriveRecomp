# ELF avec symboles (EU) + build de N64Recomp

Log brut : `notes/elf-build-eu.log`.

## Tâche 1 — ELF / ROM reconstruite : BLOQUÉ (pas de toolchain MIPS)

### Constat
| Élément | État |
|---|---|
| binutils GNU MIPS (`mips-linux-gnu-*`, `mips64-elf-*`, `mips-n64-*`, `mips64-linux-gnu-*`) | absents (PATH + recherche disque) |
| WSL | non installé |
| MSYS2 (`C:\msys64`), devkitPro | absents |
| LLVM 23.1.7 (`C:\Program Files\LLVM\bin`) | présent avec `ld.lld`, `llvm-objcopy`, `llvm-nm`, mais **sans backend MIPS** (targets : aarch64, arm, bpf, nvptx, riscv, wasm, x86). `clang --target=mips-*` -> `unknown target triple` |
| CMake, Ninja, Python 3.14 + splat 0.50.1 / spimdisasm 1.43.0 | présents |

Aucune installation n'a été faite (consigne : pas d'installation lourde sans validation).

### Option recommandée
**binutils GNU MIPS précompilés pour Windows, archive portable (sans installation système)**, par ex. la
toolchain Windows de libdragon (`mips64-elf-as/ld/objcopy/nm`, archive zip win64 des releases GitHub de
DragonMinded/libdragon ; nom exact de l'archive à vérifier). Décompresser hors du dépôt, puis :
```
set TGO_MIPS_PREFIX=C:/chemin/toolchain/bin/mips64-elf-
py decomp/build.py
```
`mips64-elf` convient : le script force `-march=vr4300 -mabi=32` (objets o32 ELF32 big-endian).

### Alternatives
1. **WSL2 + `apt install binutils-mips-linux-gnu`** : la référence de la plupart des projets de décompilation
   N64 (sortie spimdisasm conçue pour GNU as) ; le plus fiable, mais installation système lourde.
   Le script fonctionne alors tel quel dans WSL (`python3 decomp/build.py`, préfixe auto-détecté).
2. **`py -m pip install ziglang`** (paquet utilisateur, quelques dizaines de Mo) : clang/lld avec backend MIPS.
   Assembleur intégré LLVM : compatibilité avec la sortie spimdisasm non garantie (macros `.ent`, `.set gp=64`,
   expansions de pseudo-instructions). Nécessiterait d'ajouter le lanceur `zig` dans `find_clang()`.
3. **LLVM officiel complet** (installateur qui inclut la cible Mips) : même réserve que 2 sur l'assembleur.
4. Compiler binutils depuis les sources : nécessite MSYS2/Cygwin, déconseillé.

### Système de build livré : `decomp/build.py` (non validé faute de toolchain)
`py decomp/build.py [--version eu] [--skip-split] [--toolchain auto|gnu|clang] [--prefix P] [--clean] [-j N]`
1. Détection toolchain : `--prefix`, sinon `TGO_MIPS_PREFIX`, sinon préfixes GNU usuels dans le PATH ; repli
   sur clang/ld.lld/llvm-objcopy si LLVM a le backend MIPS (`TGO_LLVM_BIN`). Échec propre sinon (testé).
2. `py -m splat split splat.yaml` dans `decomp/versions/eu/` (sautable avec `--skip-split`).
3. Liste des objets **lue dans `build/tgo_eu.ld`** (157 objets) : les 3 fichiers périmés de la passe 1
   (`asm/1050.s`, `asm/data/526A0.data.s`, `asm/data/60690.rodata.s`) ne sont donc jamais assemblés.
   `.s` -> `as -EB -march=vr4300 -mtune=vr4300 -mabi=32 -G0 -no-pad-sections -Iinclude` ;
   `.bin` (16 fichiers : ipl3, rsp/*, filetable*, res_bank*, padding) -> stub `.incbin` en section `.data`
   (section attendue par le .ld). Build incrémental (mtime), parallèle.
4. `ld -EB -nostdlib --no-check-sections -T build/tgo_eu.ld -T build/undefined_syms_auto.txt
   -T build/undefined_funcs_auto.txt -Map build/tgo_eu.map -o build/tgo_eu.elf`.
5. `objcopy -O binary` -> `build/tgo_eu.z64` ; `nm -n` -> `build/tgo_eu.sym.txt` (comptage symboles / .text).
6. SHA-1 comparé à `bad781b7a3fe73a0127223cd807fafbc4007dccf` ; en cas d'écart, liste des 20 premières
   plages d'octets différentes par rapport à la ROM de base (lecture seule).

Sorties attendues (toutes sous `decomp/versions/eu/build/`, ignoré par git) : `tgo_eu.elf`, `tgo_eu.map`,
`tgo_eu.z64`, `tgo_eu.sym.txt`, `asm/**.o`, `assets/**.o`.

Points à surveiller au premier build réel : `SUBALIGN(16)` du .ld splat (un subsegment non aligné sur 16
décalerait tout le reste — les frontières viennent du bourrage 16 octets, donc a priori OK) ; ROM attendue
de 0xC00000 octets (le segment `padding` se termine à 0xC00000).

Résultat SHA-1 : **non disponible**. Nombre de symboles dans l'ELF : **non disponible**.

## Tâche 2 — N64Recomp : OK
- Script : `decomp/tools/build_n64recomp.bat [Release|Debug]` (vswhere -> vcvars64 -> CMake/Ninja).
- Compilateur : **MSVC 19.52.37029 (Visual Studio Community 2026 18.12, x64)**, CMake + Ninja, Release.
- Build hors source : `build/tools/N64Recomp/` ; cibles `N64RecompCLI` (sortie `N64Recomp.exe`) et `RSPRecomp`
  (utile plus tard pour les microcodes, F3DEX2/L3DEX2 étant standards il ne servira sans doute pas).
- Exécutables : `build/tools/N64Recomp/N64Recomp.exe` (affiche
  `Usage: ... <config file> [--dump-context]`), `build/tools/N64Recomp/RSPRecomp.exe`.
- Avertissements : 1 seul, C4834 (`[[nodiscard]]` ignoré) dans `external/N64Recomp/lib/fmt/include/fmt/base.h:930`
  (bibliothèque tierce) ; non désactivé, sans impact.
- Sous-module `external/N64Recomp` non modifié (`git status` vide), commit 598ce20.
