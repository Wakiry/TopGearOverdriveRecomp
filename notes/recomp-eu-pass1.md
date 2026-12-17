# N64Recomp - passe 1 (EU NRCP rev 0)

Logs bruts : `notes/recomp-eu-pass1.log` (sortie de N64Recomp, classement des 176 fonctions nommées,
liste des `*_recomp` du runtime, inventaire de `generated/`, dump des OSTask).

## Configuration
- Fichier : `recomp/versions/eu/tgo_eu.toml` (chemins relatifs au dossier du TOML).
- `elf_path = ../../../decomp/versions/eu/build/tgo_eu.elf` (présence vérifiée avant le lancement).
- `output_func_path = generated` -> `recomp/versions/eu/generated/` (ignoré : `.gitignore:19 recomp/versions/*/generated/`).
- `entrypoint = 0x80000400` : le symbole `entrypoint` (ROM 0x1000, 0x3C octets) est renommé
  `recomp_entrypoint`. Cette clé est obligatoire pour générer `lookup.cpp` (`get_entrypoint_address`, `get_rom_name`).
- `uses_mips3_float_mode = false` (GCC/libgultra, FR=0), `functions_per_output_file = 50`.
- `[patches] stubs = []`, `ignored = []` : aucun ajout, voir plus bas.
- Commande : `build/tools/N64Recomp/N64Recomp.exe recomp/versions/eu/tgo_eu.toml` (depuis la racine).

## Classement libultra/libc (automatique, `external/N64Recomp/src/symbol_lists.cpp`)
N64Recomp applique lui-même ses listes internes. Un nom déjà présent dans ces listes ne doit **pas** être répété
dans `[patches]` : il est renommé en `<nom>_recomp` avant que `[patches]` soit traité, donc l'exécution s'arrête sur
« does not exist ».

| Classe | Nb | Effet | Exemples |
|---|---|---|---|
| reimplemented | 49 | non recompilées, appels redirigés vers `<nom>_recomp` (librecomp) | osCreateThread, osRecvMesg, osSetTimer, osViSwapBuffer, osAiSetNextBuffer, osSpTaskLoad, osPiStartDma, osContInit, osEeprom*, osMotorInit, __osMotorAccess, osInvalDCache, osGetCount, __osDisableInt |
| ignored | 71 | non recompilées, aucun appel attendu | __osException, __osDispatchThread, __osDevMgrMain, viMgrMain, __osViSwapContext, __osSiRaw*, __osPack*, __osEepStatus, __osPfs*, __osLeo*, osLeoDiskInit, __osProbeTLB, osMapTLBRdb, rmonPrintf |
| renamed | 21 | recompilées sous `<nom>_recomp` (évite les collisions avec la libc hôte) | memcpy, memset, bcopy, bzero, bcmp, strlen, strchr, sprintf, sinf, cosf, sqrt, ceil, floor, fmod, ldiv, lldiv, __muldi3, __divdi3, __moddi3, __udivdi3, __umoddi3 |
| recompilées | 35 nommées + 495 `func_*` | C normal | guMtxF2L/L2F/IdentF/Ident, guPerspective(F), _Printf, _Putfld, _Litob, _Ldtob, _Ldunscale, _Genld, proutSprintf, osSyncPrintf, __osSumcalc, __osIdCheckSum, pow, sin, cos, tan, exp, log, log10, ldexp, frexp, matherr, assert, rom_dma_copy, decompress + huff_* |

Contrôle de cohérence avec N64ModernRuntime (e4342ae, 119 `*_recomp` dans `librecomp/src`) :
- les 37 fonctions libultra appelées par `jal` depuis le code du jeu (0x80000450-0x80044B80) sont toutes
  « reimplemented » et toutes présentes dans librecomp ;
- aucune fonction recompilée (jeu ou lib) n'appelle de fonction « ignored ». Seuls les helpers du jeu
  `decompress`, `huff_build_tree` et `rom_dma_copy` appellent du code reimplemented (osPiStartDma, osRecvMesg,
  osInvalDCache, osWritebackDCacheAll, osCreateMesgQueue), ce qui est correct ;
- osPiRawStartDma, __osPiGetAccess/RelAccess et osYieldThread sont « ignored » côté N64Recomp mais existent aussi
  dans librecomp. Comme seuls les internes libultra les appellent, il n'y a pas de conséquence.

## Fonctions stubbées / ignorées en plus : aucune
- Pas d'accès matériel direct dans le code du jeu. Les `lui 0xBxxx/0xAxxx` relevés chargent des constantes
  flottantes (0xBF80 = -1.0f, etc.) ou des motifs (0xAAAA), pas des adresses KSEG1.
- Aucun mtc0/mfc0, cache, eret, tlb*, syscall, ll/sc dans le code du jeu. Il reste 21 `break`
  (contrôles de division par zéro de GCC, émis en `do_break`) et des lwl/lwr/swl/swr (supportés).

## Résultat
- N64Recomp : exit 0 au **premier lancement**. `Function count: 5018` (symboles FUNC + NOTYPE + OBJECT,
  dont les alias `.NON_MATCHING` sans instructions, qui n'ont pas d'effet).
- Messages de type info uniquement : tail calls dans `__divdi3`, `__moddi3`, `__udivdi3` (vers les helpers
  libgcc `func_8004E948`/`func_8004EA44`) et « Indirect tail call in recomp_entrypoint » (`jr $t2` -> 0x80000450,
  résolu à l'exécution par `LOOKUP_FUNC`, comportement standard).
- Sortie `recomp/versions/eu/generated/` (7,2 Mo) : `funcs_0.c` à `funcs_11.c` (12 fichiers), `funcs.h`
  (600 déclarations = 551 + 49 reimplemented), `lookup.cpp`, `recomp_overlays.inl` (sections 3 `.entry` et 5 `.main`).
- **551 fonctions générées** = 671 symboles FUNC - 49 reimplemented - 71 ignored (dont 21 `*_recomp` renamed).
- Jump tables : les 27 `jr $reg` à table des fonctions recompilées sont tous traduits en `switch`
  (26 dans le jeu, 1 dans `_Putfld`). Les 2 jtbl restantes (sur 29) relèvent de fonctions ignorées
  (`__osDevMgrMain`, `__osException`). On compte 75 `LOOKUP_FUNC` (jalr et pointeurs de fonctions).
- Couverture : chaque intervalle entre symboles FUNC dans `.entry`/`.main` .text ne contient que des nops
  (padding d'alignement). Aucune fonction n'est mal délimitée et aucune instruction n'est rejetée.
  **Aucun problème de symboles ou de frontières à signaler.**

## Points d'attention pour l'étape build
- `lookup.cpp` : `get_rom_name()` renvoie `"tgo_eu.z64"` (dérivé du nom de l'ELF). librecomp (e4342ae) n'y fait aucune
  référence ; c'est au code hôte de choisir s'il l'utilise. L'identification réelle de la ROM devra passer par le SHA-1 ou le CRC côté projet (multi-versions).
- Le C généré inclut `recomp.h` (`recomp_include` par défaut) et `librecomp/sections.h` (N64ModernRuntime).
- Le runtime doit fournir `do_break`, `LOOKUP_FUNC`/`get_function`, `switch_error` : `switch_error` et `do_break` sont définis dans
  `librecomp/src/recomp.cpp` (l. 460 et 466).
- Les symboles `_recomp` renamed (memcpy_recomp, sprintf_recomp...) sont **générés** depuis la ROM : le runtime ne
  doit pas les redéfinir.

## Microcodes RSP
- `rspboot` (0x8004F4B0, 0xD0), `F3DEX2 fifo 2.06` text/data (0x8004F580 / 0x8005F280) et `L3DEX2 fifo 2.06`
  (0x80050910 / 0x8005F6A0) : chaînes « RSP Gfx ucode F3DEX/L3DEX fifo 2.06 Yoshitaka Yasumoto 1998 » présentes.
  RT64 les prend en charge et RSPRecomp n'est pas nécessaire.
- **Aucun microcode audio.** Aucune chaîne aspMain/n_aspMain/« Audio ucode » dans l'ELF (ressources comprises).
  Il n'y a qu'un site `osSpTaskLoad`/`osSpTaskStartGo` (`func_800018D4`), qui charge l'une des deux OSTask statiques
  0x80052208/0x80052248, toutes deux `type = 1` (M_GFXTASK), ucode_boot_size 0x1000, data 0x800.
  L'audio est décodé et mixé sur CPU (`smallmp3.c`, `sndmix.c`, cf. splat-eu-pass1.md) puis envoyé par
  `osAiSetNextBuffer` (reimplemented). RSPRecomp n'a donc rien à traiter.

## Prochaine étape
Build CMake : compiler `generated/*.c` avec N64ModernRuntime (librecomp + ultramodern) et RT64, puis écrire
le code hôte (enregistrement de la ROM, `recomp_entrypoint`, callbacks RT64/audio/entrées).
