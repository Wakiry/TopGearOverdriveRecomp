# Écran large (EU), 19/12/2026

Réglage : `--aspect original|expand` ou `"aspect"` dans `graphics.json`. Défaut `expand` depuis le 20/12/2026 (demande de l'utilisateur) ;
`original` : 4:3, cadre d'origine.
Code : `src/widescreen.cpp`, hooks `tgo_wide_*` dans `recomp/versions/eu/tgo_eu.toml`, format de la fenêtre transmis par
`src/renderer_rt64.cpp`. Aucun changement dans les forks.

## Pourquoi RT64 seul ne suffit pas
RT64 (`AspectRatio::Expand`) élargit une vue seulement si viewport ∩ scissor couvre toute la largeur de l'image.
En course, le jeu dessine dans un cadre de 290x220 (x 15..305, y 10..230) entouré de 4 bordures noires.

## Correctifs (1 et 2 joueurs)
| Adresse | Changement |
|---|---|
| `func_80006AC0`, entrée | tables plein cadre (même format, donc même champ vertical) : viewports `D_80052468`, `D_800524E8`/`4F8` ; scissors `D_800522A8`, `D_80052308`/`318` ; compteurs `D_80052438`. Tables d'origine remises à 3-4 joueurs |
| 0x800023B0 | effacement de la profondeur sans marges ; scissor de début d'image 640x480 ramené à la taille réelle (sinon RT64 n'efface pas les côtés et la piste y est masquée) |
| 0x80002698 | fond uni des pistes sans ciel, sans marges (sinon traînées sur les côtés) |
| 0x80003EA4 | 4 rectangles de bordure retirés |
| 0x800123B0 (`func_80012258`) | demi-angle d'élimination : atan(format × tan(fov/2)) + marge d'origine (4/3 × fov/2 dans le jeu) |
| 0x800057A8 (`func_80004AD4`) | compteurs aux bords : projection propre à chaque objet, décalée de ±(format/(4/3) − 1) × w. Objets visés : drapeau 0x4000 (absent du menu pause) et \|x\| > 35 % de la demi-largeur |
| 0x80002B4C | avant chaque vue : GBI étendu RT64 activé et `gEXSetScissorAspect(STRETCH)` ; RT64 les oublie à chaque display list |
| 0x8000D908, 92C, 8000E200, 224 | particules : limite latérale \|x/z\| de 1,1 multipliée par l'élargissement |
| 0x8000E16C, 0x8000E61C | particules : rectangle (12 bits non signés) réécrit en rectangle étendu signé, même taille en mémoire |
| 0x8002C804, 0x8002C80C | adversaires : normales latérales `D_801003E4` ramenées à l'angle d'origine le temps du test de visibilité |

Ne pas modifier l'aspect de la projection (`D_80102A5C`) : RT64 l'élargit déjà.

**Option « haute résolution » du jeu** (`D_80102AC4` = 2, course en 640x240) : affichée écrasée par RT64, aussi en 4:3
(défaut antérieur à l'écran large). Hook 0x80006BE8 : la course passe par le mode 320x240, quel que soit `aspect`. Pas de
perte, le rendu PC étant déjà plus fin.

**Démo en bande étroite** (signalé par l'utilisateur le 20/12/2026) : une des trois démos (`D_8011D7E8` = 1) utilise le mode 1,
640x120, affiché comme une bande écrasée par RT64. Le même hook la fait passer par le mode normal. Vérifié à l'écran.

## Contrôles (captures automatiques, RTX 4080)
- 1 joueur, 16:9 : 8 combinaisons piste/météo (0, 2, 5, 9, 14, 20, 26 et démo), rien de manquant remarqué. Compteurs
  aux bords, menu pause et résultats centrés. Caméras de la démo correctes.
- 21:9 et changement de taille de la fenêtre en pleine course : corrects sur la piste 5 (pluie).
- Particules : 869 rectangles sur 4 000 dessinés hors du 4:3 sur la piste 9, 347 sur 6 000 sur la piste 14.
- IA : angle recalculé vérifié sur un relevé (46,67° pour fov 70). Effet sur le comportement des adversaires non mesuré.
- 2 joueurs : vues, compteurs et pause corrects. Nombre de joueurs forcé en mémoire, voiture 2 sans pilote.
- 4 joueurs (forcé) : image d'origine en 4:3, comme prévu. 3 joueurs : non testé.
- Cadence : 50 VI/s et 25 display lists/s en 4:3, 16:9 à 1 joueur et 16:9 à 2 joueurs.

## Limites
- 3-4 joueurs : 4:3, RT64 n'élargit pas les vues en demi-largeur. Côtés effacés en noir depuis le 21/12/2026 (hook 0x80002498, voir `notes/multi-controller-eu.md`).
- Menus : 4:3 (fond et panneaux conçus pour ce format).
- Plusieurs joueurs : jusqu'à 4 manettes depuis le 21/12/2026 (`notes/multi-controller-eu.md`).
- Rétroviseur : visible en course dans l'une des vues (caméra de type 2), dessiné comme une deuxième vue (caméra de type 6).

## Adresses utiles (analyse statique)
- Projection : `func_80001FE4`, 4 appels guPerspective ; 0x80002744 pour le HUD (fovy 70, 4/3 en dur), 0x80002998, 0x80002A24
  et 0x80002A88 en 3D. Aspect `D_80102A5C`, fov par vue `D_801000D0`.
- Modes vidéo : `func_80006AC0`, table `jtbl_8005FC80` (0 menus, 1 course, 2 deux joueurs, 3-4 trois et quatre joueurs).
- Frustum : `func_80012258` (plans `D_80100234`), test `func_80013440`, objets `func_80013B08`, piste `func_800358FC`.
