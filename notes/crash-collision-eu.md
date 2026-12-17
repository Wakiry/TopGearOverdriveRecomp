# Crash à la première collision (EU) — analyse et correctif

Date : 2026-12-17. Log détaillé : `notes/crash-collision-eu.log`.

## Symptôme
Course lancée (manette SDL), crash à la première collision. Journal Windows : `tgo_eu.exe`, 0xC0000005, offset 0x1FA697, image 0x6B230C19 (= build du 16/12 23:09, horodatage PE vérifié).

## Symbolisation (minidump `CrashDumps/tgo_eu.exe.38808.dmp`, lu en place)
Ni cdb ni WinDbg installés : parseur de minidump Python (scratchpad) + `llvm-symbolizer`/`llvm-objdump` (LLVM 23).
- Exception : lecture à l'adresse **0x6E0**, thread **graphique** (pas le thread de jeu).
- RIP rva 0x1FA697 = `RT64::Interpreter::processDisplayLists`, `external/RT64/src/hle/rt64_interpreter.cpp:179` : `func = hleGBI->map[opCode]` avec `hleGBI == nullptr` (rcx=0, opcode rax=0xD9 → 0x18 + 0xD9*8 = 0x6E0).
- Pile : `Interpreter::processDisplayLists` ← `Application::processDisplayLists` (rt64_application.cpp:529) ← `Rt64RendererContext::send_dl` (src/renderer_rt64.cpp:183) ← `gfx_thread_func` (ultramodern events.cpp:378).
- OSTask (copie sur la pile) : ucode 0x8004F580 (F3DEX2), ucode_data 0x8005F280, data_ptr 0x8010CF40 ; la faute survient à +0x788 dans la display list, donc **après** une bascule de microcode en cours de liste.

Ce n'est donc pas une fonction MIPS recompilée qui fautait : aucune adresse N64 invalide, aucune instruction mal traduite.

## Cause racine
- `func_8000E638` (ren_n64.s, 0x8000E638) émet `G_RDPHALF_1 0x5F6A0` + `G_LOAD_UCODE 0x50910` = **gSPLoadUcode(L3DEX2)** ; `func_8000ECA8` revient à F3DEX2 (0x4F580/0x5F280). Les deux sont appelées via une table de pointeurs (main.s, 0x80001F30) : mode de rendu « lignes », utilisé par un effet visible en course (déclenché ici par la collision ; aussi atteint dans la démo automatique ~54 s après le lancement).
- RT64 identifie un microcode par hash XXH3 du texte **et** de la data. Hashs calculés depuis la ROM :
  - F3DEX2 fifo 2.06 : texte 0x0B8FE363267ADCB4, data 0xD4619CEDD1213E15 → connus.
  - L3DEX2 fifo 2.06 : texte 0xA2F9906594260FD4 (= entrée « L3DEX2.fifo 2.05 »), data **0x56A837AB6D5BB446 absente de la base** (chaîne « RSP Gfx ucode L3DEX fifo 2.06 Yoshitaka Yasumoto 1998 »).
- `getGBIForUCode` renvoie nullptr (« Unable to find a matching GBI… »), `loadUCodeGBI` laisse `hleGBI` nul, et la commande suivante déréférence nul. La piste vibration/Rumble Pak est écartée : le crash est indépendant de l'entrée (reproduit sans aucune entrée, manette ou clavier).
- La règle de CLAUDE.md « F3DEX2/L3DEX2 fifo 2.06 gérés par RT64 » est donc inexacte pour L3DEX2.

## Correctif (src/ uniquement, sous-module RT64 intact)
`src/renderer_rt64.cpp` :
- `load_ucode_hook` remplace `map[0xDD]` (G_LOAD_UCODE) des GBI actifs (F3DEX2, L3DEX2). Si texte+data correspondent au L3DEX2 fifo 2.06 (hash XXH3, indépendant de l'adresse), il reproduit `loadUCodeGBI(..., false)` avec le GBI `GBIUCode::L3DEX2` de RT64 (construit comme RT64 le fait : `GBI_RDP::setup` + `GBI_L3DEX2::setup`, flags par défaut). Sinon délégation à `loadUCodeGBI` ; si le résultat est nul, le GBI précédent est conservé (garde-fou, message unique sur stderr).
- `send_dl` : si le microcode de la tâche est inconnu, la display list est ignorée (message unique) au lieu de crasher ; installation du hook sur le GBI actif.
- Message unique sur stdout à la première bascule L3DEX2 2.06 (`[tgo] RT64 : bascule vers L3DEX2 fifo 2.06 … prise en charge`).

Build : `cmake --build build`, 0 erreur, 0 avertissement.

## Tests (sans intervention, `--api d3d12 --quit-after N --no-dialogs`)
| Run | Binaire | Résultat |
|---|---|---|
| A | correctif, 150 s | bascule L3DEX2 2.06 interceptée, arrêt propre, code 0 |
| B | contre-épreuve (hook désactivé temporairement) | « Unable to find a matching GBI » puis **segfault à 54 s** (code 139) |
| C | correctif restauré, 120 s | bascule interceptée, arrêt propre, code 0 |

## Limites et points à signaler
- **RT64 ne dessine pas les lignes L3DEX2** : `GBI_L3DEX2::line3D` est un `assert(false)` (inactif en RelWithDebInfo/NDEBUG). L'effet dessiné en lignes sera invisible (le reste de la liste est rendu normalement). Un build Debug assertera sur cette commande.
- Correctif amont souhaitable (sous-module RT64, non modifié, à décider) : entrée `L3DEX2.fifo 2.06` dans `rt64_gbi.cpp` (texte 0x1190 partagé avec 2.05, data 0x3F0 = 0x56A837AB6D5BB446) et implémentation de `line3D`. Le hook pourra alors être retiré.
- Retest utilisateur : lancer une course, provoquer collisions/sorties de piste, à la manette **et** au clavier (le correctif ne dépend pas du périphérique) ; vérifier dans la console la ligne `bascule vers L3DEX2 fifo 2.06` et noter tout élément graphique manquant au moment des collisions (effet en lignes).
