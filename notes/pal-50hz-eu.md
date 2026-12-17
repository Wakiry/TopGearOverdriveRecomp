# Cadence PAL 50 Hz - Top Gear Overdrive EU (NRCP rev 0)

Logs bruts : `notes/pal-50hz-eu.log`. Diff du fork : `notes/patches/n64modernruntime-native-vi-rate.diff`
(branche `tgo-fixes`, **non commité**, au-dessus de c4dab91).

## Symptôme
Course chronométrée par l'utilisateur : ~55 s réelles pour « un peu plus d'une minute » au chrono du jeu.

## Cause (confirmée)
1. **Le jeu cadence sa logique sur le nombre de VI**, pas sur `osGetCount` :
   - `func_800018D4` (thread d'affichage) vide la file VI `D_801021F8` entre deux trames et écrit le nombre
     de VI écoulés dans `D_800F8EA4`.
   - Boucle principale `func_800009CC` (0x8000143C) : `D_801021D0 = D_800F8EA4 / 2 × 6 / 5`, plafonné à 8.
     C'est le pas de temps global (unité 1/30 s), lu par caméra, véhicules, course, menus. Le facteur 6/5
     est la correction PAL codée en dur : le jeu suppose 50 VI/s.
   - Chronos de course `D_80118490` et `D_8011D7E4` : `+= D_801021D0` à chaque trame (remis à 0 en 0x8002CD30).
   - `osGetCount` ne sert qu'à des mesures de durée (`func_80006A7C` = Δcount × 60 / 46 875 000 : charge
     CPU/RSP, `D_800FD874`, `D_801027A0`), pas au temps de jeu.
2. **Modes VI** : `osViSetMode` (0x800074D0) avec `0x8005E280` (type 24 = PAL_HAN1, vSync 624) ou
   `0x8005E8C0` (type 44 = FPAL_LAN1, vSync 625) : PAL 50 Hz. `osViSetEvent(…, 1)` : un message par VI.
3. **ultramodern** : `vi_thread_func` (`ultramodern/src/events.cpp`) code en dur **60** VI/s ;
   `get_remaining_audio_bytes` (`audio.cpp`) aussi (`sample_rate / 60`). `osGetCount`/`osGetTime` : 46,875 MHz
   sur l'horloge réelle, corrects. `osTvType` : librecomp écrit 1 (NTSC), mais l'hôte le force déjà à 0 (PAL)
   dans `on_game_init` (inchangé, correct).

Donc à 60 VI/s, tout le jeu tourne 60/50 = **1,2×** trop vite (55 s réelles → 66 s jeu, cohérent avec la mesure).

## Correctif
- **Fork N64ModernRuntime (`tgo-fixes`)**, API proposable en amont, défaut 60 inchangé :
  `ultramodern::set_native_vi_rate(uint32_t)` / `get_native_vi_rate()` (`ultramodern.hpp`, `events.cpp`).
  Le thread VI lit la cadence une fois au démarrage (l'échéancier est calculé depuis l'instant de départ) ;
  `audio.cpp` utilise la même cadence pour la marge « samples_per_vi ». 0 est ignoré.
- **Hôte** : champ `vi_rate_hz` dans `tgo::GameVersion` (EU = 50, futures US/JP = 60) ; `main.cpp` appelle
  `ultramodern::set_native_vi_rate(version.vi_rate_hz)` avant `recomp::start` (log « Cadence VI : 50 Hz »).
- **Sonde de mesure** (permanente, désactivée par défaut) : option `--timing-log`, une ligne `[timing]` par
  seconde réelle depuis le thread VI (VI, display lists, échantillons audio, chronos lus en RDRAM).

## Mesures (RT64 D3D12, 120 s sans entrée, démo automatique ; régime de course)
| | VI/s | DL/s course (menus) | Chrono jeu / s réelle | Audio (int16/s, attendu 44 100) | Sortie |
|---|---|---|---|---|---|
| Avant (60 Hz) | 60,00 | 30 (60) | **1,200** (+1,20 s/s, 70 s consécutives) | 44 099,4 | code 0 |
| Après (50 Hz) | 50,00 | 25 (50) | **1,000** (66,999 s jeu pour 67,0 s réelles) | 44 099,8 | code 0 |

- Le jeu rend 1 trame par VI dans les menus et 1 trame pour 2 VI en course (`D_800F8EA4 = 2`, `dt = 1,2`) :
  25 i/s en course, 50 i/s dans les menus, comme sur une console PAL.
- Audio : 22 050 Hz stéréo, temps réel avant et après, file SDL stable (~72 ms en fin de test), sans dérive.
  L'audio est piloté par le statut AI simulé (`tgo_ai_status`), indépendant de la cadence VI.
- L'intro/attract dure désormais plus longtemps (début de démo à t≈44 s au lieu de ≈37 s) : attendu, tout
  est cadencé par les VI.

## Fichiers modifiés
- `external/N64ModernRuntime/ultramodern/include/ultramodern/ultramodern.hpp`, `.../src/events.cpp`, `.../src/audio.cpp`
- `src/game_version.hpp`, `src/versions/eu/version_eu.cpp`, `src/main.cpp`
- `src/platform_sdl.cpp`, `src/platform_sdl.hpp`, `src/renderer_null.cpp`, `src/renderer_rt64.cpp` (sonde)

## À retester par l'utilisateur
Même course, même chronométrage au téléphone : le chrono du jeu doit correspondre au temps réel (±1 s).
Le jeu paraîtra un peu moins rapide/fluide qu'avant : c'est la cadence PAL native (50 Hz, 25 i/s en course).
L'interpolation 60 FPS+ reste un chantier séparé (patches HFR).
