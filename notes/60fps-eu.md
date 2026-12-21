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
2. **Particules, halos, pluie, étincelles** : traités le 21/12/2026, voir `notes/particles-interpolation.md`. Fumée,
   poussière, neige et halos (rectangles placés par le CPU) reçoivent leur position précédente (commande
   `gEXSetRectPrevious` du fork RT64) ; étincelles : vitesse par sommet (`gEXSetVertexSegment`). La pluie est tirée au
   hasard à chaque image (aucune identité) : rien à interpoler, elle reste ancrée au décor. Non traitée : la variante
   « haute résolution » du jeu (0x8000DC94), désactivée par le hook 0x80006BE8.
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

## 120, 240 et sans limite (20/12/2026)
Piste 0, vue arrière et rétroviseur compris, RTX 4080, écran 240 Hz, 25 images du jeu/s et sortie code 0 dans les trois cas :
| `--framerate` (avant la correction suivante) | images affichées/s en course (`img=`) |
|---|---|
| 120 | 107 à 117 |
| 240 | 209 à 238 |
| display | 216 à 240 |

- Sans limite : RT64 plafonne à la fréquence de l'écran (`rt64_workload_queue.cpp`) et affiche avec synchronisation verticale.
  Dépasser l'écran demanderait de modifier le fork, sans image visible en plus ni réaction plus rapide : les images
  ajoutées sont calculées entre deux images du jeu. `display` est donc le maximum utile.

## Cadence exacte : 60 = 60, 120 = 120, 240 = 240 (20/12/2026)
Les 2 à 10 % d'images manquantes ne venaient pas du PC (aucune image sautée par manque de temps) : RT64 supprimait une
image intermédiaire dès que le calcul attendait l'affichage, même un instant (5 à 20 par seconde).
Fork RT64 (`rt64_workload_queue.cpp`, `rt64_present_queue.cpp`, diff `notes/patches/rt64-frame-pacing.diff`) :
1. une image n'est supprimée que si l'affichage a plus d'un demi-groupe de retard (un groupe = une image du jeu) ;
2. l'heure de chaque image part de l'heure prévue de la précédente, plus de son heure réelle : les retards ne s'ajoutent plus ;
3. à un changement de caméra, la nouvelle image est répétée au même rythme au lieu d'un trou de 40 ms.

Piste 0, vue arrière et rétroviseur compris, sonde temporaire, hors première seconde de course :
| `--framerate` | images/s | écart le plus long |
|---|---|---|
| 60 | 60,0 | 17,4 ms |
| 120 | 120,0 | 9,5 ms |
| 240 | 240,0 | 5,3 ms |

- 240 sans MSAA : 239 à 241 par seconde. Démo à 240 : idem, mêmes coupures de caméra qu'en `original`, toutes nettes.
- Menus à 240 : environ 225 par seconde (le jeu y tourne à 50 images/s), baisses pendant les chargements.
- Contrepartie : l'affichage peut garder jusqu'à 20 à 25 ms d'avance en réserve, donc de retard en plus (estimé, non mesuré).
- Non testés : PC moins puissant (il ne tiendra pas forcément ces valeurs), Vulkan, carte AMD ou Intel, écran à 60, 144 ou 165 Hz.

## Sensation de saut à 120 (20/12/2026)
Signalée par l'utilisateur à 120, pas à 60 ni à 240. Les mesures précédentes ne portaient que sur le rythme d'envoi. Une sonde
temporaire a mesuré la durée réelle de chaque image à l'écran (`IDXGISwapChain::GetFrameStatistics`) et la position du
mouvement dans chaque image. Trois défauts, corrigés dans le fork RT64 (`rt64_present_queue.*`, diff
`notes/patches/rt64-display-sync.diff`) :
1. **Envoi non calé sur l'écran** : par périodes de plusieurs secondes, environ 10 images par seconde restaient
   3 rafraîchissements au lieu de 2. L'envoi est ramené peu à peu au milieu de deux rafraîchissements (`alignToDisplay`), si la
   fréquence de l'écran est un multiple du réglage. Direct3D 12 seulement.
2. **Affichage en double sauté** : deux affichages en file pour la même image du jeu. RT64 sautait le premier en marquant les
   images intermédiaires comme montrées ; le calcul suivant les écrasait pendant leur affichage : avance de 40 ms puis retour
   en arrière, 1 à 6 fois par tranche de 2 s. Présent aussi à 60 et 240. La version précédente (commit e5abb08), qui garde plus
   de réserve, a pu le rendre plus fréquent (non vérifié).
3. **Affichage en double non sauté** : le groupe d'images était rejoué depuis le début. Il est ignoré, ou réduit à sa dernière
   image si le cadrage a changé (transitions des menus).

Après correction, piste 0, 52 s de course par réglage :
| `--framerate` | retours en arrière | durée des images à l'écran |
|---|---|---|
| 60 | 0 | 4 rafraîchissements ; 0 à 2 images avancées ou retardées d'un rafraîchissement par tranche de 2 s |
| 120 | 0 | 2 rafraîchissements, 2 écarts en 52 s |
| 240 | 0 | 1 rafraîchissement, 6 écarts en 52 s |

- Calage tenu à 10 microsecondes. À 60, les écarts vont surtout avec un réveil du jeu par Windows en retard de 2 ms.
- Certains essais ont eu plusieurs secondes perturbées (trous de 30 ms à 60, 109 images/s à 120). Même version, essais suivants
  sans ce défaut : attribué à la charge du PC, sans preuve directe.
- Menus à 120 : 111 à 120 par seconde hors chargements ; à 240 : 220 à 235.
- Non testés : G-Sync / FreeSync (le calage s'y désactive en principe), écran qui n'est pas un multiple du réglage (120 sur
  144 Hz : durées inégales inévitables), plusieurs écrans.

## Ordre conseillé
Particules et pluie si elles gênent.
L'image affichée reste en retard sur le jeu : l'interpolation attend l'image suivante (retard non mesuré).
