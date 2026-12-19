# Coutures du HUD en haute résolution (EU)

Le HUD de course est dessiné en triangles (aucun rectangle texturé, sauf les 4 bords noirs). Le jeu
(`ren_n64.s`, 0x80009910 et 0x80009A48) déclare toutes ses tuiles avec `uls = ult = 2` (décalage d'un demi-texel),
filtrage bilinéaire.

## Défaut 1 : dernier texel perdu sur les textures en clamp (corrigé)
- RT64, `src/hle/rt64_state.cpp` : largeur = `(lrs - uls + 4) / 4`. Avec uls = 2 et lrs = 60 : 15 texels au lieu de 16.
- Matériel : `(lrs >> 2) - (uls >> 2) + 1` = 16. `clampAlignedToMask`, dans la même fonction, calcule déjà ainsi.
- Effet : dernière colonne et dernière ligne absentes, l'avant-dernière étirée. Visible à toutes les résolutions : halo
  du joueur carré, pastille « 1 » coupée, marche de couleur dans la jauge. Concerne toute texture en clamp du jeu.
- Correction : formule du matériel pour sampleWidth / sampleHeight. Diff `notes/patches/rt64-clamp-tile-size.diff`.
- Vérifié au départ de Frigid Peaks contre ares v148 : halo, pastille et jauge conformes. Car Select, Track Select : OK.

## Défaut 2 : trait fin à droite de certains sprites (corrigé)
- Chiffres et flèche de la jauge : texture IA8 en répétition (`cm 0 0`), coordonnées 0 à 31,97 (ou 15,98). Dans le
  dernier demi-texel, le filtre mélange le dernier texel avec le premier, donc le bord opposé du sprite.
- Vient des données du jeu. En 320x240 ce demi-texel tombe rarement sur le centre d'un pixel ; en haute résolution,
  toujours.
- Correction (fork RT64, `clampSpriteEdges` dans `src/hle/rt64_state.cpp`) : clamp sur un axe si les triangles sont
  dessinés sans profondeur (ni test ni écriture), si l'axe est en répétition sur toute la tuile et si les coordonnées,
  mises à l'échelle du mipmap (`shift`), n'en sortent pas. Réglage `EnhancementConfiguration::rect.clampSpriteEdges`,
  actif par défaut, case « Clamp Sprite Edges » du menu développeur.
- Écarté : clamp sur toutes les IA8 (arbres déformés) ; critère « projection orthographique » (le HUD est en
  perspective, à plat devant la caméra).

## Vérifications
Corrigé et sans défaut nouveau : Car Select, Track Select, départ de Frigid Peaks, deux images de la démo, écran titre.
Écran Snowblind : flocons identiques avec et sans les corrections ; chaque flocon (rectangle texturé, non visé par la
correction) a un petit trait dessous, peut-être le même défaut. Non vérifiés : menu principal, autres pistes jouées.

## Constat annexe : niveau de mipmap
RT64 multiplie le niveau de détail par la résolution (`textureLOD.scale = false`) : en haute résolution, les chiffres
et les décors utilisent donc des versions réduites des textures, comme en 320x240. `textureLOD.scale = true` pourrait
donner une image plus nette. Testé le 19/12/2026 (`texture_detail = full`) : décors et
chiffres nettement plus détaillés au départ de Frigid Peaks, cadence inchangée (50 VI/s, 25 display lists/s).

## Méthode
Sondes temporaires dans `RDP::drawTexRect`, `RSP::drawIndexedTri` et `RDP::setTile` et `State::fullSync`, toutes retirées.
