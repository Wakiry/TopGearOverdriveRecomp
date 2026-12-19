# Voiture grise ou incomplète à l'entrée de Car Select (EU, 19/12/2026)

## 1. Défaut
Vidéo de l'utilisateur : entre le choix du nombre de joueurs et Car Select, la voiture apparaît environ 0,1 s seule et
grise, puis avec des morceaux manquants, avant l'écran complet.

## 2. Cause
- Le jeu change d'écran en faisant glisser l'image vers la droite : `func_800016BC` (thread VI) écrit `hStart`
  (0x78 = en place, 0x2F8 = sortie) dans les deux modes VI. `func_800007F8` cas 2 = sortie, cas 3 = entrée, 15 VI chacune.
- Il lance la sortie puis change de mode vidéo (`func_80006AC0`) : la sortie se poursuit avec le nouvel écran.
- Les deux premières images du nouvel écran sont incomplètes dans la liste d'affichage du jeu lui-même : 682 triangles au
  lieu de 1241, ni panneau, ni sol, ni effacement de profondeur. Les morceaux manquants dépendent donc de la mémoire.
- RT64 ignorait `hStart` (`VI::viewRectangle()` fixe) : ces images étaient affichées en plein écran, sans glissement.

## 3. Correctif
- Fork RT64, `src/hle/rt64_vi.cpp` : décalage de l'image = largeur manquante par rapport à 640, si le bord droit est en place
  (diff `patches/rt64-vi-interlaced-address.diff`, avec le correctif d'adresse).
- Hooks 0x800074D0 et 0x80001884 (`tgo_transition_mode_set`, `tgo_transition_hregion`, `src/platform_sdl.cpp`) : image masquée
  (`hStart` = `hEnd`) du changement de mode au début de l'entrée. Ce masquage s'écarte du jeu d'origine, qui laisse passer
  ces images pendant la fin de la sortie (déduit du code, non vérifié sur console ni émulateur).

## 4. Vérification
Captures serrées (environ 60/s), réglages par défaut et `--resolution original --msaa off` : menu → Car Select → Track Select
→ course, aucune image incomplète sur les captures examinées, image pleine en course, arrêt propre. Validé en jeu par l'utilisateur le 19/12/2026.
