# Saut de la flèche des menus (EU)

## Symptôme
Vidéo de l'utilisateur (19/12/2026) : plusieurs appuis rapides haut/bas → la flèche revient en arrière avant de
repartir (images 26 et 56). La sélection elle-même est correcte.

## Cause : défaut du jeu d'origine
`func_8001F1DC` (menu.s) anime la flèche. Champs de l'objet :

| Décalage | Rôle |
|---|---|
| 0x68 | avancement t, de 0 à 1 (+ 0,2 x pas de temps par trame) |
| 0x70 | ligne visée (entier) |
| 0x7C | ligne de départ (flottant) |
| 0x74 / 0x78 | pas x / y par ligne |
| 0x80 / 0x84 | origine x / y |

Position : courbe de Hermite (`func_8003C1CC`) entre 0x7C et 0x70. Un appui remet t à 0 et change 0x70, mais 0x7C
n'est mis à jour qu'à la fin de l'animation : un appui avant la fin renvoie la flèche à l'ancienne ligne.
Ce comportement se lit dans le code de la ROM ; il n'a pas été comparé sur console ou émulateur.

## Correctif
Hook N64Recomp à 0x8001F2AC (point commun aux deux sens) → `tgo_menu_cursor_retarget` (`src/platform_sdl.cpp`) :
si t < 1, 0x7C reçoit la ligne correspondant à la position affichée. Sinon, comportement d'origine.

## Vérification
Menu principal, 3 appuis bas puis 3 appuis haut, espacés d'environ 0,1 s, envoyés au clavier (flèches = stick),
position relevée à chaque trame par une sonde temporaire (retirée) :

| | Reculs de la flèche |
|---|---|
| Sans correctif | 4 |
| Avec correctif | 0 |

Non testé : manette réelle, autres menus utilisant cette flèche.
