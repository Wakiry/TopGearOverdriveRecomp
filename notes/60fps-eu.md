# Plus de 25 images par seconde : étude (20/12/2026)

**Conclusion : faisable sans toucher à la vitesse ni à la conduite.** RT64 calcule des images intermédiaires entre deux images
du jeu. Essai direct concluant en course. Changements de caméra puis pertes de fluidité corrigés le 20/12/2026
(voir plus bas).

Option : `--framerate original|display|<30 à 360>` ou `"framerate"` dans `graphics.json`. Défaut `60` depuis le 20/12/2026
(demande de l'utilisateur) ; `original` redonne 25 images/s.
`display` suit l'écran ; une valeur fixe est limitée à la fréquence de l'écran.

## Pourquoi l'interpolation
- Une image dessinée = un pas de logique. La course attend 2 VI par image (`D_800521F4` = 2, écrit en 0x80000F14), soit 25/s.
- Faire tourner la logique à 50/s changerait le jeu : braquage de l'IA, tirages aléatoires, éclairs et pluie avancent par
  image, sans pas de temps. Écarté.

## Essais (RTX 4080, écran 240 Hz, 1920x1080, MSAA x4, pack IA)
| Réglage | VI/s | images du jeu/s | GPU |
|---|---|---|---|
| original | 50,00 | 25,00 | 52 %, 155 W |
| 60 | 50,00 | 25,00 | 62 %, 184 W |
| display (240) | 50,00 | 25,00 | 69 %, 191 W |

- Débit du son identique dans les trois cas. Une course de 24 s par réglage.
- 25 images distinctes par seconde captées en original, environ 53 à 60 (la capture plafonne elle-même vers 60/s : le
  chiffre exact à 60 et à 240 n'est pas mesuré).
- Piste 0 : route, décor, voitures, compteurs et minicarte sans défaut vu. Piste 5 (pluie) et démo : idem hors coupures.
- Transitions des menus : correctes.
- Mode de présentation : celui par défaut (`SkipBuffering`) suffit. `PresentEarly` marche aussi, sans gain constaté.

## Défauts et travail restant
1. **Changement de caméra : image fausse** : corrigé, section suivante.
2. **Particules, halos** : rectangles projetés par le CPU (0x8000DC94, 0x8000DEFC, 0x8000E3AC), sans matrice : restent
   à 25/s. Effet à l'oeil non jugé. **Pluie et étincelles** (`func_8000E940`) : sommets réécrits à chaque image, à examiner.
3. **Objet qui apparaît** : affiché à sa vraie place dès sa première image, sans interpolation. Aucun défaut vu.
4. **Texte** : un identifiant par caractère, selon son rang. Un chiffre qui change ne glisse pas.
5. Non testés : 2 joueurs, 21:9, Vulkan, latence, PC moins puissant, courses longues, autres pistes.

## Correction des images fausses (20/12/2026)
Code : `src/frame_interpolation.cpp`, hooks `tgo_interpolation_*` du TOML. Rien n'est ajouté à la display list en `original`.

1. **Saut de caméra** (hook 0x80002B34, avant chaque vue) : l'interpolation est suspendue pour cette seule image
   (`gEXSetRefreshRate` à 0) si la scène, le type de caméra, le véhicule suivi, la caméra de bord de piste ou la vue
   arrière change, ou si la caméra se déplace de plus de 400 unités. `D_800E9E00` n'est pas utilisé.
2. **Mauvaises associations**, causes de deux images fausses restantes (image qui suit un saut dans la démo ; rétroviseur
   affiché, caméra qui se redresse d'un coup). RT64 devinait quelles matrices vont ensemble, et son mode automatique
   abandonne l'interpolation de la position, pas celle de la rotation, quand le déplacement change brusquement de sens.
   Chaque matrice reçoit donc un identifiant (`gEXMatrixGroup`), position toujours interpolée :
   - piste (0x8000424C, puis 0x80004468 après un tronçon mobile) et lignes (0x8000E704) : un par vue, interpolation simple.
     La décomposition en rotation serait fausse ici : les points sont loin de l'origine ;
   - tronçons mobiles (0x80004420) : numéro du tronçon ;
   - objets (0x8000580C, 0x80005A44, 0x80005B8C) et caractères (0x800058D8) : adresse de l'objet, vue, et un numéro qui
     change si l'objet a disparu une image ou bougé de plus de 400 unités (adresse réutilisée).
3. **Fork RT64** (`src/hle/rt64_game_frame.cpp`, diff `notes/patches/rt64-shared-transform-ids.diff`) : la matrice de la
   piste est comptée plusieurs fois par image (une par changement de projection proche/lointaine), en nombre variable.
   Les copies en trop reprennent la dernière correspondance au lieu de rester non interpolées.

### Vérifié à 60 (RTX 4080, pack IA)
- Démo (34 s) et piste 0 avec changements de vue, vue arrière et rétroviseur : toutes les coupures nettes, les deux images
  fausses ont disparu. Piste 20 (nuit) et menus : aucun défaut vu sur les images examinées.
- 45 à 50 images distinctes/s pour 49 à 55 captures/s (25,3 en `original`) ; 50 VI/s, 25 images du jeu/s.
- Display list : 9 720 octets au plus sur 40 000 (démo et piste 0).
- Le pilote audio muet des tests tombe parfois à 32 768 éch./s au lieu d'environ 43 000. Ce palier (minuterie Windows à
  15,6 ms) existe aussi dans des essais antérieurs sans interpolation ; il ne concerne pas le jeu.

## Pertes de fluidité en course et en vue arrière (20/12/2026)
Signalées par l'utilisateur à `--framerate 60`. Cause : le hook laissait RT64 deviner la cadence du jeu
(`VIHistory::logicalRateFromFactors`). Il suppose 60 VI/s, donc 30 images/s au lieu de 25, et abandonne l'interpolation
tant que les trois derniers écarts ne sont pas égaux : une image décalée d'un VI suffit.
Correction : le hook donne la cadence exacte, fréquence VI de la version / `D_800521F4` (float, VI par image).

Écarts entre images affichées, piste 0, vue arrière et rétroviseur compris (sonde temporaire dans RT64) :
| Cadence | images/s en course | écarts de plus de 36 ms |
|---|---|---|
| devinée par RT64 | 46 à 51 | 0 à 7 par seconde |
| exacte | 57 à 60 | 0, sauf 1 à certains changements de caméra |

Piste 20 : 59 à 60 en course. Menus : baisse brève pendant les chargements, présente aussi en `original`.
`--timing-log` affiche désormais `img=` (images affichées) et `ecart_max=` (ms, pris au dessin : surestime l'écart réel).

## Ordre conseillé
Particules et pluie si elles gênent.
L'image affichée reste en retard sur le jeu : l'interpolation attend l'image suivante (retard non mesuré).
