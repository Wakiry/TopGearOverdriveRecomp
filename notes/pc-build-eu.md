# Build PC - Top Gear Overdrive EU (NRCP rev 0)

Logs bruts : `notes/pc-build-eu.log` (configure, builds, régénérations N64Recomp, lancements courts).

## Résultat : J1, J2, J3 et J4 atteints

| Jalon | État | Détail |
|---|---|---|
| J1 C généré → `tgo_recomp_eu` (lib statique) | OK | 12 `funcs_*.c` + `lookup.cpp`, 0 avertissement (clang-cl et MSVC) |
| J2 N64ModernRuntime (librecomp + ultramodern) | OK | `add_subdirectory`, lien OK |
| J3 exécutable `build/bin/tgo_eu.exe` | OK | lien complet sans symbole manquant ; le jeu démarre et tourne |
| J4 RT64 + fenêtre + audio | OK | D3D12 (RTX 4080), écran « KEMCO presents » affiché ; audio SDL2 22050 Hz stéréo en temps réel |

Test de contrôle (renderer nul, 12 s) : **714 display lists pour 720 VI** (environ 60 i/s) et 527 616 échantillons
audio (22 050 Hz × 2 × 12 s). Avec RT64 (12 s) : 511 488 échantillons, file SDL stable à environ 58 ms.

## Compilation

- Configuration : `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl`
  depuis un environnement VS x64 (`vcvars64.bat`) avec `C:\Program Files\LLVM\bin` dans le PATH. Build : `cmake --build build`.
- Compilateur retenu : **clang-cl 23.1.7** (lld-link), C++20 pour le code hôte, C11 pour le C généré.
- Flags du C généré : `/O2` forcé (même en Debug) et `/clang:-fno-strict-aliasing` (rdram casté en int32/uint16).
  Sous clang, `RECOMP_FUNC` = `extern inline __attribute__((weak,noinline))`.
- Global : `NOMINMAX` ; **`/EHs` au lieu de `/EHsc`** (ultramodern lève `thread_terminated` depuis des fonctions
  extern "C" ; avec /EHsc le compilateur les suppose non levantes, d'où `-Wexceptions` dans `ultramodern/src/threads.cpp`).
- Comparaison MSVC 19.52 (`build/msvc-j1`, J1 seul) : compile aussi sans erreur ni avertissement (5 s, configure compris).
  clang-cl est conservé car les sous-modules (options `-Wno-*`, RT64) sont prévus pour clang.
- Temps (32 threads) : J1 2 s ; librecomp + ultramodern 11 s ; RT64 40 s ; **build complet `--clean-first` : 42 s** (596 étapes).
- Avertissements restants : 8, **tous dans des sous-modules** (non modifiables) : rabbitizer `CONST`/`UNUSED` redéfinis
  face à windows.h (x4), fmt `nodiscard` (x1), RT64 zstd/D3D12MemAlloc `-Wunused-function`/`-Wswitch` (x3).
  **Aucun avertissement désactivé.** Les 32 `-Wmacro-redefined` initiaux venaient de mon `WIN32_LEAN_AND_MEAN` global :
  retiré (cause corrigée, pas masquée).

## Mise en page multi-versions

- `tgo_recomp_<ver>` : lib statique du C généré de `recomp/versions/<ver>/generated` (fonction CMake `tgo_add_recomp_library`).
- `tgo_host` : code hôte commun (indépendant de la version).
- `tgo_<ver>` : exécutable = `src/versions/<ver>/version_<ver>.cpp` + `tgo_host` + `tgo_recomp_<ver>`.
- Liste `TGO_VERSIONS` (cache, défaut `eu`). Une version par exécutable : les symboles `func_XXXXXXXX`, `lookup.cpp`,
  `section_table` des différentes versions ne peuvent pas cohabiter dans un même binaire.

## Code hôte (src/)

| Fichier | Rôle |
|---|---|
| `main.cpp` | options (`[rom] --null-renderer --api auto/d3d12/vulkan --quit-after ms --userdata dir --no-dialogs`), recherche/validation ROM, `register_game`, callbacks, `recomp::start` |
| `game_version.hpp`, `versions/eu/version_eu.cpp` | description de version : game_id `tgo.eu`, SHA-1, XXH3, PAL, EEPROM 4K, entrypoint, `register_overlays` (inclut `recomp_overlays.inl`) |
| `rom_id.cpp/.hpp` | détection z64/v64/n64, normalisation, SHA-1 (BCrypt Windows) |
| `platform_sdl.cpp/.hpp` | fenêtre SDL2 → HWND, clavier + manette (SDL_GameController), audio `SDL_QueueAudio`, démarrage différé, statut AI simulé |
| `renderer_null.cpp`, `renderer_rt64.cpp`, `renderer.hpp` | `RendererContext` nul (compteurs) et RT64 (`RT64::Application`, HLE, config issue d'ultramodern, sans fichier de config RT64) |
| `runtime_fixes/thread_queue.cpp` | contournement d'un bug d'ultramodern (voir plus bas) |

- Identification ROM : SHA-1 `bad781b7…dccf` vérifié par l'hôte ; librecomp vérifie en plus son propre hash
  **XXH3-64 = `0x6889A83F674DE068`** (calculé sur la ROM .z64). Sans argument, recherche dans `baserom/` (cwd puis parents de l'exe).
- `userdata` par défaut : `build/bin/userdata/` (**librecomp y copie la ROM** `tgo.eu.z64`, dossier sous build/ donc ignoré par git).
- `on_init_callback` : `osTvType` (0x80000300) = 0 (PAL ; librecomp force NTSC).
- Mods librecomp désactivés (`mod_game_id` vide).

## Problèmes trouvés et corrigés (ordre chronologique)

1. **Collisions libc** : `sin cos tan pow exp log log10 ldexp frexp matherr assert` du jeu entrent en conflit avec
   `<math.h>`/`<assert.h>` inclus par `recomp.h` (« conflicting types », macro `assert`). Correction : clé
   `[patches] renamed` du TOML (suffixe `_recomp`), régénération.
2. **`recomp.h` introuvable** pour l'hôte : librecomp lie N64Recomp en PRIVATE ; dossier ajouté à `tgo_host`.
3. **dxcapi.h** (IUnknown/IStream inconnus) : `renderer_context.hpp` définit `WIN32_LEAN_AND_MEAN` avant `<Windows.h>` ;
   `renderer_rt64.cpp` inclut RT64 en premier.
4. **SDL2.lib introuvable** : rt64 lie `SDL2`/`SDL2main` par nom nu ; dossier de lib ajouté (`tgo_sdl2`).
5. **Crash `on_game_init`** (bug à moi) : littéral `0x80000300` non signé, donc non étendu en signe dans `MEM_W`.
6. **Attentes actives** : 7 boucles du jeu bouclent sur une variable sans appel libultra ; avec l'ordonnancement
   coopératif d'ultramodern, tout se bloque (thread principal dans func_80006AC0 sur 0x800525C0). Correction :
   7 `[[patches.hook]]` (`yield_self_1ms(rdram)` en tête de boucle) — 0x80000A14, 0x8000099C, 0x80006198,
   0x80006608, 0x80007240, 0x80007280, 0x800091B0. Liste obtenue par analyse du C généré (boucles arrière de 9 à 15 lignes,
   une lecture à adresse absolue, sans appel ni écriture) ; les boucles plus longues remontées sont des parcours de table.
7. **Aucun message VI** : `update_vi()` d'ultramodern ne bascule l'état VI que si un mode est défini ; le mode factice
   n'est posé que tant que le jeu n'a pas démarré. Démarrer le jeu à la 1re itération (avant le 1er VI) rendait
   `osViSetEvent` inopérant. Correction hôte : `start_game` après 2 VI (`events.vi_callback`).
8. **Bug ultramodern `thread_queue_remove`** (N64ModernRuntime e4342ae, `ultramodern/src/threadqueue.cpp`) : la boucle
   relit toujours la tête (`cur_ptr = queue_to_ptr(queue_)`) au lieu d'avancer. Un thread non en tête n'est jamais retiré
   (boucle infinie ou échec silencieux) ; `osSetThreadPri` sur un autre thread (ici func_8003FC50 sur le thread audio
   0x800F2200) fait remove puis insert, donc une double insertion : la file devient cyclique (`next == self`, vérifié sous lldb),
   et le thread principal boucle sans fin dans `thread_queue_insert` (1 seule display list en 20 s).
   **Contournement projet sans toucher au sous-module** : `src/runtime_fixes/thread_queue.cpp` redéfinit les 5 fonctions
   publiques de threadqueue.cpp (même ordre d'insertion ; remove corrigé ; insert idempotent ; garde file nulle). Il est compilé
   dans l'exécutable (objet prioritaire sur `ultramodern.lib`, membre jamais tiré, aucun doublon). Option
   `TGO_ULTRAMODERN_THREADQUEUE_FIX` (ON). Résultat : 1 → environ 60 display lists/s.
9. **Audio : symbole mal identifié**. `osAiGetLength` (0x80046210) lit **AI_STATUS_REG** (`lui/ori 0xA450000C`) :
   c'est **osAiGetStatus**. Le jeu teste le bit 31 (FIFO pleine) après `osAiSetNextBuffer`. Avec le nom actuel, le thread
   audio remplissait sans fin (environ 186 000 tampons/s, 1 milliard d'échantillons en 12 s). Correction par 2 hooks dans
   func_8003FABC : 0x8003FB5C → statut simulé par l'hôte (`tgo_ai_status` : plein si la file SDL ≥ 2 tampons de 576 trames) ;
   0x8003FB78 → ré-attente du message AI (osRecvMesg bloquant) tant que c'est plein, puis « non plein ». Cela évite le chemin
   d'erreur func_800093E0(…, 0xB9) et aligne la production sur la lecture réelle.

## Points restants / bloquants

- **Crash à la fermeture (code 139)**, après les sauvegardes : le thread timer d'ultramodern (`timer.cpp`, `while (true)`,
  thread détaché, sans test de sortie) lit la RDRAM après le `VirtualFree` de `recomp::start`. C'est un bug du sous-module,
  non masqué. Il faut corriger N64ModernRuntime (arrêt du timer thread avant la libération) ou le mettre à jour.
- **Sous-module à corriger/mettre à jour (décision utilisateur)** : `thread_queue_remove` (point 8) et le thread timer.
  Une fois corrigés, passer `TGO_ULTRAMODERN_THREADQUEUE_FIX=OFF` et supprimer `src/runtime_fixes/`.
- **Symbole à corriger en amont** : `decomp/versions/eu/symbols/symbol_addrs.txt:36` `osAiGetLength` → `osAiGetStatus`
  (et le segment splat `libultra/aigetlen`), puis splat + `decomp/build.py` + N64Recomp. Les hooks AI restent nécessaires
  (`osAiGetStatus_recomp` de librecomp renvoie toujours 0). Vérifier aussi les autres identifications libultra « courtes »
  du même type.
- PAL : ultramodern cadence le VI à 60 Hz (pas de mode 50 Hz). Le jeu PAL tourne donc à la cadence VI NTSC : vitesse
  de jeu à vérifier.
- Type de sauvegarde `Eep4k` supposé (à confirmer avec osEepromProbe / sur matériel).
- Rendu : seul l'écran KEMCO a été vu (capture à 6 et 12 s) ; pas encore de test en jeu (entrées clavier/manette non testées).
  `enable_instant_present`, `send_dummy_workload` et `get_resolution_scale` sont minimaux dans le contexte RT64.
- Les attentes actives sont patchées une par une : toute nouvelle boucle de ce type dans un écran non visité gèlera le jeu
  (même symptôme : thread principal hors appel libultra).

## Dépendances

Aucun téléchargement. Tout est déjà dans les sous-modules :
- SDL2 2.26.3 (headers, `SDL2.lib`, `SDL2.dll`) : `external/RT64/src/contrib/mupen64plus-win32-deps/SDL2-2.26.3` ;
- DXC (`dxcompiler.dll`, `dxil.dll`) : `external/RT64/src/contrib/dxc` (copiés à côté de l'exe en post-build) ;
- xxHash, concurrentqueue, miniz, o1heap, json : `external/N64ModernRuntime/thirdparty`.

## Fichiers

- Créés : `CMakeLists.txt`, `src/main.cpp`, `src/game_version.hpp`, `src/versions/eu/version_eu.cpp`, `src/rom_id.{hpp,cpp}`,
  `src/platform_sdl.{hpp,cpp}`, `src/renderer.hpp`, `src/renderer_null.cpp`, `src/renderer_rt64.cpp`,
  `src/runtime_fixes/thread_queue.cpp`, `notes/pc-build-eu.md`, `notes/pc-build-eu.log`.
- Modifié : `recomp/versions/eu/tgo_eu.toml` (`renamed` + 7 hooks d'attente active + 2 hooks AI) ; `generated/` régénéré.
- Sorties : `build/` (dont `build/bin/tgo_eu.exe`, `build/bin/userdata/`, `build/msvc-j1/` pour la comparaison MSVC).
