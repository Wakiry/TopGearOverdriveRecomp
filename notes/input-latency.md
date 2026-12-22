# Latence d'entrée (EU) — 21/12/2026

Mesure de l'appui jusqu'à l'image affichée, puis réglage `latency` (Normale / Réduite / Minimale, défaut Réduite).

## Résultat
| Situation (médiane, lecture par le jeu → image affichée) | Avant (`normal`) | `reduced` (défaut) | `minimal` |
|---|---|---|---|
| Menus, 50 i/s du jeu, cadence d'origine | 50,5 ms | 31,4 ms (−19) | = reduced |
| Menus, `--framerate 60` | 55,0 ms | 36,4 à 45,3 ms (−10 à −19, deux séries) | = reduced |
| Course, cadence d'origine (25 i/s) | 67,1 ms | 53,3 ms (−14) | = reduced |
| Course, 60 i/s (1re image intermédiaire) | 90,8 ms | 74,8 à 78,2 ms (−13 à −16, deux séries) | 61,5 ms (−29) |
| Course, 240 i/s (1re image intermédiaire) | 75,0 ms | 58,0 ms (−17) | 53,2 ms (−22) |

À ajouter : l'attente de la lecture par le jeu (0 à 20 ms en menu, 0 à 40 ms en course, ~10 / ~20 ms en moyenne) et
l'échantillonnage de l'hôte (≤ 2 ms). Régularité (course, 66 s, statistiques DXGI) : `reduced` aussi régulier que
`normal` (60 i/s : 99,5 % des images tenues 4 rafraîchissements à 240 Hz, contre 97,3 % avant) ; `minimal` un peu moins
(94 % à 60 i/s, 49 images doublées sur 15 600 à 240 i/s).

## Ce que fait le réglage (`src/renderer_rt64.cpp`, `apply_latency`)
- `normal` : RT64 d'origine (`SkipBuffering`, réserve d'une demi-image du jeu).
- `reduced` : **PresentEarly** (l'image est présentée dès la fin de son calcul, sans attendre le VI qui suit
  `osViSwapBuffer`) + **réserve d'une image intermédiaire**.
- `minimal` : PresentEarly + aucune réserve.
- Réserve = nombre d'images intermédiaires de l'image du jeu précédente que l'affichage peut encore avoir à montrer
  quand la suivante est calculée, avant d'en sauter une. Notre commit e5abb08 (cadence exacte) l'avait portée à une
  demi-image du jeu pour ne plus perdre d'images ; mesure : l'affichage restait alors en permanence **une image du jeu en
  retard** (~40 ms à 25 i/s : la 1re image de l'image N attendait que les 2-3 images de N−1 soient montrées). Une réserve
  d'une image intermédiaire rattrape ce retard une fois au début, sans perte d'image ensuite (60,0 images/s mesurées).
- Fork RT64 `tgo-fixes` (non commité) : `EnhancementConfiguration::Presentation::interpolationReserve` (−1 = moitié
  du groupe, comportement précédent, valeur par défaut de RT64), lu dans `WorkloadQueue::threadConfigurationUpdate`,
  et hook `RT64::SetRenderHookPresent` (mesures). Diff complet `notes/patches/rt64-low-latency.diff`
  (`rt64-present-hook.diff` en est un sous-ensemble périmé, à supprimer si accord).

## Réglage exposé
- `graphics.json` : `"latency": "normal" | "reduced" | "minimal"` (défaut `reduced`) ; ligne de commande
  `--latency normal|reduced|minimal`.
- Launcher et menu en jeu : « Latence » dans Affichage (`src/settings_ui.cpp`), traduit en 9 langues
  (`src/launcher_i18n.cpp`) ; appliqué en direct depuis le menu (`update_config`).

## Méthode
- Journal `TGO_LATENCY_LOG=<csv>` (`src/latency_probe.*`, sans effet sans la variable) : entrée vue par l'hôte (`in`),
  lecture par le jeu (`rd`), changement de sélection d'un menu (`cur`, hook du curseur) et première display list où le
  curseur a bougé (`cmv`), display list reçue / traitée par RT64 (`dl`/`wl`, identifiant de workload), VI (`vi`),
  `present()` de RT64 (`pr`, hook `RT64::SetRenderHookPresent` du fork), instant d'affichage DXGI (`sync`,
  `GetFrameStatistics`, même horloge QueryPerformanceCounter), scène et caméra (`scn`, `cam`).
- Essais sans recompiler : `TGO_RT64_PRESENT=console|skip|early`, `TGO_RT64_PRESENT_WAIT=auto|on|off`,
  `TGO_RT64_BUFFERING=double|triple`, `TGO_INTERP_RESERVE=<n>` (prioritaires sur le réglage au démarrage).
- `tools/latency/run_latency.py` : manette virtuelle, 40 appuis à instants aléatoires ; `menu` (stick haut/bas dans le
  menu principal), `race` (Car Select, course, accélérateur **B** tenu, coups de volant). Analyse : `analyze_latency.py`,
  `summary.py` (tableau), `stages.py` (chaîne image par image), `race_reaction.py` (image de réaction en course, par la
  rotation de la caméra), `smoothness.py` (régularité). Contrôle visuel : `visual_check.py` + `window_capture.py`
  (capture de la **seule fenêtre du jeu**, `PrintWindow`, jamais l'écran). Journaux et captures : `build/latency/`.
- RTX 4080, écran 240 Hz, fenêtre 1920x1080, D3D12, MSAA x4, pack HD, PC libre.

## Chaîne observée
- Boucle principale (`update_gfx`, `Sleep(1)`) : 1,79 ms en moyenne, p99 2,7 ms : minuteur à 1 ms.
- Le jeu lit la manette une fois par image (50/s en menu, 25/s en course), ~4 ms après l'envoi de sa display list, et
  réagit dans la **première display list suivante** : menus 40/40 appuis (curseur), course 38/40 (caméra, 2 une image plus
  tard). Latence propre au jeu : attente de la lecture + une image du jeu (20 ms en menu, 40 ms en course).
- Avant : la display list traitée attendait le VI suivant (~17-18 ms : le jeu l'envoie juste après un VI) ; PresentEarly
  le supprime. Avec images intermédiaires, l'affichage gardait en plus une image du jeu de retard (voir réserve).
- `present()` → affichage : ~6-10 ms (composition DWM).

## Toutes les séries (ms depuis l'appui : médiane / p90 / max ; 40 appuis)
Séries `build/latency/s2` (avant réglage), `s3` (réserve), `s4` (réglage final) ; `lecture→affiché` neutralise le hasard
de l'instant de l'appui.

| Série | lecture | affiché (1re image) | affiché (image complète) | lecture→affiché (1re) |
|---|---|---|---|---|
| menu skip orig | 11,9 | 62,6 / 70,0 / 71,1 | idem | 50,5 / 53,6 / 58,7 |
| menu early orig | 13,4 | 44,6 / 50,7 / 53,0 | idem | 31,4 / 33,6 / 36,1 |
| menu skip 60 | 11,1 | 64,8 / 73,6 / 80,6 | 68,1 | 55,0 / 59,1 / 65,7 |
| menu early 60 | 8,5 | 46,0 / 59,1 / 79,2 | 47,8 | 36,4 / 45,0 / 64,0 |
| course skip orig | 24,3 | 90,1 / 102,8 / 105,5 | idem | 67,1 / 70,2 / 70,8 |
| course early orig | 17,1 | 66,7 / 88,6 / 89,4 | idem | 53,3 / 54,7 / 60,6 |
| course early orig, plein écran | 19,0 | 74,9 / 91,0 / 94,5 | idem | 55,5 / 58,3 / 59,9 |
| course skip 60 | 16,4 | 109,3 / 125,9 / 142,2 | 127,7 | 90,8 / 98,7 / 105,2 |
| course early 60 | 23,2 | 109,2 / 128,9 / 139,3 | 134,4 | 89,0 / 98,7 / 99,3 |
| course skip 60, presentWait off | 15,6 | 100,2 / 118,5 / 125,2 | 124,8 | 83,5 / 91,8 / 93,9 |
| course early 60, presentWait off | 20,1 | 113,7 / 132,1 / 133,5 | 138,6 | 94,4 / 100,7 / 102,7 |
| course skip 60, plein écran | 22,5 | 111,6 / 125,7 / 131,7 | 133,1 | 90,1 / 96,7 / 97,8 |
| course early 60, plein écran | 19,8 | 113,1 / 127,4 / 135,6 | 135,4 | 92,6 / 99,4 / 100,5 |
| course early 60, réserve 1 | 22,4 | 98,4 / 116,0 / 121,3 | 123,2 | 74,8 / 84,1 / 99,8 |
| course early 60, réserve 0 | 19,2 | 81,7 / 97,7 / 103,6 | 101,7 | 61,5 / 66,7 / 67,1 |
| course skip 60, réserve 0 | 17,1 | 88,6 / 110,5 / 118,1 | 117,1 | 71,2 / 76,3 / 80,9 |
| course skip 240 | 24,4 | 96,8 / 111,0 / 114,0 | 132,2 | 75,0 / 76,8 / 78,5 |
| course early 240 | 21,2 | 92,1 / 109,1 / 113,1 | 129,2 | 71,1 / 72,6 / 74,0 |
| course early 240, réserve 1 | 23,9 | 81,9 / 97,0 / 99,8 | 117,0 | 58,0 / 59,6 / 60,4 |
| course early 240, réserve 0 | 22,5 | 76,3 / 88,5 / 89,8 | 109,7 | 53,2 / 55,0 / 58,5 |

- **PresentEarly seul** : −19 ms en menu, −14 ms en course d'origine, rien en course avec images intermédiaires (le
  retard d'une image du jeu de la réserve masquait le gain).
- **presentWait désactivé** : pas de gain net (+5 / −7 ms selon le mode, dans le bruit), non retenu.
- **Plein écran** (`--fullscreen`, bureau) : pas de gain, non retenu. Triple tampon non essayé (ajoute une image en file).
- Images intermédiaires : l'image complète arrive par nature ~20-40 ms après la première (interpolation entre l'image
  précédente et la nouvelle) ; `original` reste la cadence la plus réactive pour l'image complète.

## Contrôle visuel (PresentEarly, captures de la fenêtre du jeu)
Comparé à SkipBuffering sur la même séquence : menu principal, sous-menus, entrée dans Car Select 640x480 (image masquée
puis glissement), retour (glissement), passage à la démo (image noire puis démo), Track Select, départ de course
(compte à rebours), conduite à 60 i/s (8 captures rapprochées), vue arrière, caméras, pause, 2 joueurs (Car Select,
départ, conduite, pause) : identiques, aucun défaut vu. Limite : PresentEarly ignore les changements d'écran faits par
les seuls registres VI ; les transitions du jeu redessinent à chaque image, donc non concernées dans ce qui a été vu.
Captures : `build/latency/shots/v_early_*`, `v_skip_*`, `v2_early_*`.

## Vérification du réglage final (`s4`, sans variable d'essai)
`--framerate 60`, réglage par défaut : course 78,2 ms (lecture→affiché, contre 90,8), 60,0 images/s, 99,8 % des images
tenues 4 rafraîchissements ; menus 45,3 ms (contre 55,0). Launcher : ligne « Latence — Réduite (conseillé) » affichée.

## 3-4 joueurs, Vulkan, écran 60 Hz (22/12/2026)
Écran actuel : 3840x2160 à 60 Hz (maximum annoncé par Windows), fenêtre, MSAA x4, `--framerate 60` sauf mention. 40 appuis
par série (`build/latency/s5`). **Mesure différente des tableaux ci-dessus** : de la lecture par le jeu jusqu'à `present()`
de RT64 (les statistiques DXGI d'affichage ne renvoient rien sur cet écran) ; ne pas comparer aux valeurs « affiché ».
Médianes en ms :

| Situation | `normal` | `reduced` | `minimal` |
|---|---|---|---|
| Menus, D3D12 | 44,4 | 39,8 | 34,3 |
| Menus, Vulkan | 42,8 | 38,8 | 34,2 |
| Course 1 joueur, D3D12 | 69,9 | 59,2 | 58,1 |
| Course 1 joueur, Vulkan | 70,2 | 61,3 | 61,8 |
| Versus 3 joueurs, D3D12 | 74,2 | 60,2 | 58,8 |
| Versus 4 joueurs, D3D12 | 70,2 | 60,2 | 52,8 |
| Versus 4 joueurs, Vulkan | 63,8 | 51,1 | 58,9 |
| Course 1 joueur, cadence d'origine | 57,9 | 49,1 | - |
| Versus 4 joueurs, cadence d'origine | 55,7 | 45,9 | - |

- Le réglage garde son effet à 3-4 joueurs (−10 à −14 ms) et sous Vulkan (−9 à −13 ms en course). Les écarts entre
  `reduced` et `minimal`, ou entre APIs, de moins de ~8 ms ne sont pas significatifs (une seule série).
- Cadence : 60,0 présentations/s partout (59,9 au pire), 0 à 3 écarts de plus de 1,5 période par série.
- Versus : manettes virtuelles, `run_latency.py --scenario versus --players N` (nouveau), écran partagé vérifié par capture ;
  seule la manette 1 donne les coups de volant.

## Non testé
Écrans 144 Hz (l'écran actuel plafonne à 60 Hz), autres cartes, G-Sync/FreeSync, menu Setup/Options, instant d'affichage
réel à 60 Hz.
