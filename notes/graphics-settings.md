# Haute résolution, MSAA, suréchantillonnage (19/12/2026)

## Constat de départ
- RT64 suivait déjà la taille de la fenêtre (`WindowIntegerScale`), mais le MSAA était coupé et rien n'était réglable.
- Le processus n'était pas déclaré compatible DPI : sur un écran à 150 %, le jeu était rendu dans 1280x720 puis étiré
  par Windows en 1920x1080. Corrigé par `SDL_HINT_WINDOWS_DPI_SCALING` (`src/platform_sdl.cpp`) : même taille
  apparente, mais en vrais pixels.

## Réglages (`src/graphics_settings.*`)
Fichier `userdata/graphics.json`, créé au premier lancement, jamais réécrit ensuite. La ligne de commande le remplace
pour un lancement.

| Clé JSON | Option | Valeurs | Défaut |
|---|---|---|---|
| `resolution` | `--resolution` | `auto` (suit la fenêtre), `original` (320x240), `2x` | `auto` |
| `supersampling` | `--supersampling` | `1`, `2`, `4` | `1` |
| `msaa` | `--msaa` | `off`, `2`, `4`, `8` | `4` |
| `texture_detail` | `--texture-detail` | `original` (mipmaps choisis comme en 320x240), `full` (selon la résolution de rendu, plus net) | `full` |

- Valeur invalide : message et valeur par défaut (JSON), ou arrêt en code 2 (ligne de commande).
- MSAA non géré par la carte (nombre d'échantillons ou positions programmables) : coupé, un message le signale.
- Suréchantillonnage abaissé si le rendu dépasse x20 (6400x4800) : protection de la mémoire vidéo. Recalculé quand la
  fenêtre change de taille.
- Journal : `[tgo] Fenetre LxH : rendu xN (...)`.

## Fork RT64 (`tgo-fixes`), **non commité**
`src/hle/rt64_workload_queue.cpp` : en `WindowIntegerScale`, l'échelle est multipliée par `downsampleMultiplier`. Sans
cela, le suréchantillonnage réduisait l'image sous la résolution de la fenêtre. Ce mode s'adapte aussi à la hauteur de
chaque image (course 320x240, menus 640x480), ce qu'une échelle fixe ne fait pas.
Diff : `notes/patches/rt64-window-scale-ssaa.diff`.

## Mesures (RTX 4080, fenêtre 1920x1080, démo, une configuration à la fois, 72 s)
| Réglage | Rendu en course | Listes/s en course | GPU en course | Mémoire vidéo max (système entier) |
|---|---|---|---|---|
| sans MSAA | 1600x1200 | 25,0 | 37 % à 1696 MHz | 4,7 Go |
| **défaut : MSAA x4** | 1600x1200 | 25,0 | 35 % à 1639 MHz | 4,6 Go |
| SSAA x2 + MSAA x4 | 3200x2400 | 25,0 | 77 % à 2925 MHz | 7,6 Go |
| SSAA x4 + MSAA x8 | 6400x4800 | 25,0 | 61 % à 2925 MHz | 14,3 Go |

- 50,0 VI/s partout, sortie en code 0. Les 25 images/s en course sont la cadence du jeu, pas une limite du rendu.
- L'utilisation GPU n'est pas comparable d'une ligne à l'autre quand la fréquence change.
- MSAA vérifié en 320x240 sur des images proches de la démo : contours lissés en x4 et x8, en escalier sans MSAA. À
  1600x1200, l'effet est discret.
- Redimensionnement en cours de jeu testé (4 tailles), sans erreur.
- Non testé : Vulkan, plein écran 4K, autre carte graphique, course jouée à la main.

## Reconfigurer CMake
L'ajout d'un fichier source relance CMake, qui a besoin de `vcvars64.bat` et de `C:\Program Files\LLVM\bin` dans le PATH.
Sinon, la configuration échoue et vide les options du cache (`/EHsc`) : refaire la configuration avec `cmake --fresh`.

## Saccades avec le suréchantillonnage x4 (21/12/2026)
Signalé par l'utilisateur : jeu saccadé en Car Select, pire en course. Réglages enregistrés par le launcher :
suréchantillonnage x4, MSAA x4, résolution auto, images/s = écran (239 Hz). Vitesse du jeu intacte (50 VI/s, 25 DL/s).
Images affichées par seconde en course (démo, RTX 4080, 240 visées) :

| Configuration | Image calculée | Avant | Après plafond x12 |
|---|---|---|---|
| Fenêtre 1920x1080, x4 | 6400x4800 (x20) | 60-75 | 3200x2400 (x10) : ~156 |
| Plein écran 4K, x4 | 5760x4320 (x18) | 100-125 | 2880x2160 (x9) : 208-233 |
| Plein écran 4K, x1 | 2880x2160 (x9) | 234-240 | inchangé |

- Plafond `kMaxRenderScale` 20 → 12 (3840x2880) dans `src/renderer_rt64.cpp` : le suréchantillonnage est abaissé
  au-delà. Le launcher indique le coût (x2 = 4 fois plus de pixels, x4 = 16 fois plus) et conseille « Non ».
- Réglage de l'utilisateur remis à `"supersampling": "1"` (avec son accord).
- Non expliqué : en fenêtre (lancée depuis le terminal, peut-être sans le focus), la cadence plafonne vers 110-138
  images/s quels que soient la charge (x1, sans MSAA) et la cible (120 → 110, écart jusqu'à 28 ms). Plein écran : 240.
  À confirmer par l'utilisateur en jouant (test « Fluidité » de CLAUDE.md).
