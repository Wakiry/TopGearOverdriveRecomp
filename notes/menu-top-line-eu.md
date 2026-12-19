# Ligne blanche en haut des menus d'avant course, et vidéo d'une course complète (EU, 19/12/2026)

## 1. Défaut
Ligne blanche d'un pixel N64, de x = 0 à 280, tout en haut de Car Select et Track Select, une partie des images seulement.
Présente avec les réglages par défaut comme avec `--resolution original --msaa off` : sans lien avec la haute résolution.

## 2. Cause
- Ces menus sont en 640x480 entrelacé : VI `width` = 1280 (deux lignes réelles), status 0x13056, origine = image + 0x500.
- `VI::fbAddress()` (RT64) retranche « une ligne » à l'origine, calculée avec `width` : 2560 octets au lieu de 1280.
- Adresse obtenue pour l'image A : 0x1D5C00 au lieu de 0x1D6100. Aucune image GPU à cette adresse : RT64 affiche alors la
  copie RDRAM, en 640x480.
- Le tampon de profondeur (0x140000, 640x480) finit en 0x1D6000. La première ligne affichée contient donc la fin de sa
  ligne 479, effacée à 0xFFFC (blanc). L'image B (0x26C100) est précédée de données noires : d'où le clignotement.

Preuves : sans l'effacement de profondeur, plus de ligne ; effacement en rouge, ligne rouge ; bord droit du rectangle
ramené de 408 à 250, ligne raccourcie d'autant ; trace de présentation `fbAddr=1D5C00 viFb=0`.

## 3. Correctif
Fork RT64, `src/hle/rt64_vi.cpp` : la taille de ligne vient de `fbSize().x`, qui détecte déjà le pas doublé.
Les modes sans pas doublé donnent la même adresse qu'avant. Diff : `patches/rt64-vi-interlaced-address.diff`.

## 4. Vérification
- 0 ligne sur 39 captures (Car Select et Track Select, réglages par défaut et d'origine), contre environ une sur deux avant.
- Effet supplémentaire : ces menus sont maintenant rendus en haute résolution avec MSAA.
- Menu principal et départ de course inchangés, arrêt en code 0. À confirmer en jeu par l'utilisateur.

## 5. Course complète (vidéo + `--timing-log`)
Swampy Depot, 3 tours, arrivée 1er sur 12 : 1'02"59, 1'10"19, puis environ 0'55"2 à 0'55"7 (valeur finale non affichée),
soit environ 3'08" au total. Chrono affiché = temps réel (4,0 s par tranche de 4 s de vidéo).
- 362 s de journal : 50,0 VI/s constants, file audio jamais vide, aucune erreur, arrêt propre.
- `race_a` (D_8011D7E4) reste à 0 en course puis compte depuis l'arrivée : renommé `since_finish`.
- `race_b` (D_80118490) est resté à 0 pendant cette course ; il sert aussi de minuterie de scène (`func_80022C5C`) : renommé
  `scene_timer`.
