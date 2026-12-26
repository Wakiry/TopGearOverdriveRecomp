# N64Recomp US et JP (25/12/2026)

## Résultat
- `recomp/versions/us/tgo_us.toml`, `recomp/versions/jp/tgo_jp.toml` : portage du TOML EU (45 hooks, EU : 46), mêmes `renamed`, `stubs`/`ignored` vides (aucune fonction stubbée).
- N64Recomp : code 0 pour eu, us, jp ; 551 / 547 / 547 fonctions. C généré EU identique à celui d'avant. `generated/` ignoré par git.
- Rien n'a été lancé en jeu, l'exe n'a pas été relié.

Fonctions EU absentes en US/JP : `__osIdCheckSum`, `__osSumcalc`, `bcmp`, `func_80047BB0`. Les autres écarts de noms sont les routines libgcc non nommées (`func_<adresse>`).

## Vérification des hooks
Désassemblage des trois ELF (`mips64-elf-objdump`), comparaison autour de chaque `before_vram`, des registres lus ou écrits par chaque hook et des emplacements de pile.

| Hook (EU) | US | JP | Remarque |
|---|---|---|---|
| 0x80007280 `set_video_mode` | aucun | aucun | attente du compteur VI supprimée en NTSC, hook non créé |
| 0x80001884 `vi_retrace_update` | 0x80001918 | 0x80001918 | 4 `sw v0` (EU : 2), hook avant le premier ; base `s1` au lieu de `s2`, `v0` inchangé ; hStart 0x6C..0x2EC (EU 0x78..0x300) |
| 0x80003EA4 `render_views` | 0x80003F20 | 0x80003F20 | source `t2` au lieu de `t4` ; `v1` = début des 96 octets des bordures comme en EU (ordre d'écriture et registres différents avant) |

Tous les autres hooks tombent sur la même instruction avec les mêmes registres (seules les adresses des données changent). Détail des allocations différentes hors hooks dans `render_views` (`t6`/`t8`), sans effet.
Les adresses exactes sont dans les TOML et dans `decomp/versions/<ver>/symbols/eu_map.tsv`. Aucun texte de hook ne contient d'adresse.

## Préfixes (`recomp/tools/gen_prefix.py`)
`py recomp/tools/gen_prefix.py eu us jp`, à relancer après chaque N64Recomp. Sortie `generated/prefix.h` : 553 / 549 / 549 symboles (`tgo_<ver>_<nom>`).

Vérification : objets des trois versions compilés avec clang-cl (dossier temporaire ; `version_us.cpp` et `version_jp.cpp` provisoires dérivés de l'EU) puis `llvm-nm`.
- Objets `funcs_*` et `lookup` : tous les symboles externes sont préfixés (hors `_Fenv1` du CRT). Les communs restants sont des constantes et chaînes COMDAT (`__real@`, `__xmm@`, `??_C@`), fusionnées par l'éditeur de liens.
- `version.obj` : instanciations `std::` COMDAT, sans effet.

## À faire à l'étape CMake / src
1. `/FI<generated>/prefix.h` sur `tgo_recomp_<ver>` (C et `lookup.cpp`) et sur `src/versions/<ver>/version_<ver>.cpp`.
2. **Collision restante** : `tgo::game_version()` est définie par chaque `version_<ver>.cpp`. `prefix.h` ne la renomme pas (pas du code généré) : la distinguer dans `src/`.
3. `__divdi3_recomp`, `__udivdi3_recomp`, `__umoddi3_recomp` sont définies à la fois par le C généré et par `librecomp/src/math_routines.cpp` (déjà le cas en EU). Elles sont préfixées, sinon les trois versions se heurtent : le code du jeu appelle alors sa version recompilée, celle de librecomp reste intacte. Aucune bibliothèque du runtime ni `tgo_host` ne référence un symbole généré.
4. Les fonctions `tgo_*` appelées par les hooks lisent des adresses EU (ex. `tgo_transition_hregion` : 0x800525DC ; widescreen, interpolation) : à résoudre par version.
