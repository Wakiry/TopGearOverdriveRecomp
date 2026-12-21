# Plusieurs manettes (EU) — 21/12/2026

## Constat
- La version PC ne lisait qu'une manette (`get_input` refusait les ports 1 à 3, `get_connected_device_info` ne déclarait que le port 0).
- Le jeu n'interroge les ports qu'une fois, au démarrage : `func_80008654` (pad.s) appelle `osContInit`, range le masque des ports présents dans `D_80052600`, initialise le Rumble Pak de ces ports seulement (`D_80077C30`), puis le thread `func_80009064` ne copie à chaque lecture que les ports de ce masque. Un port absent au démarrage reste donc ignoré toute la partie.
- Menus : Versus propose 1 à 4 joueurs quoi qu'il arrive ; Car Select attend chaque joueur (« Player N ») sur sa propre manette ; les autres menus et la pause n'écoutent que le joueur 1 (à 3-4 joueurs, on quitte la pause par A sur « Continue »).

## Correctif (`src/platform_sdl.cpp`, `src/main.cpp`)
- Les 4 ports sont toujours déclarés branchés, avec Rumble Pak : une manette branchée après le lancement fonctionne ; un port sans manette donne un joueur immobile.
- Jusqu'à 4 manettes SDL : chacune prend la première place libre (joueur 1 à 4) dans l'ordre de branchement et la garde jusqu'à son débranchement ; une manette en surnombre reprend la place libérée. Voyant de joueur réglé (`SDL_GameControllerSetPlayerIndex`), vibration par joueur. Journal `[tgo] Manette du joueur N : <nom>`.
- Clavier : joueur 1 par défaut, `--keyboard-player 1|2|3|4`, et F5 à F8 en cours de partie (journal `[tgo] Clavier : joueur N`). Clavier et manette d'un même joueur s'additionnent.

## Manettes virtuelles de test (`TGO_TEST_PADS=<fichier>`)
Manettes SDL virtuelles (`SDL_JoystickAttachVirtualEx`), pilotées par les lignes ajoutées au fichier : `attach`, `detach <n>`,
`button <n> <a|b|x|y|start|back|lb|rb|up|down|left|right> 0|1`, `axis <n> <lx|ly|rx|ry|lt|rt> <valeur>`. Elles passent par le même
chemin que de vraies manettes ; les vraies manettes sont alors ignorées (manette virtuelle n = joueur n). Journal : boutons lus
par le jeu (`[test-pads] joueur N lit XXXX`) et vibrations (`[test-pads] vibration N : force`). Sans la variable, rien n'est actif.

## Défaut trouvé : côtés et bordures à 3-4 joueurs
À 3-4 joueurs l'image reste en 4:3 et le jeu ne dessine rien hors de ses vues : les bordures (et en écran large les côtés)
gardaient l'image précédente, le texte de Track Select (« selection », « Peaks »), visible aussi en 4:3 dans la bordure droite.
Le jeu prévoit un effacement en noir en début d'image (`func_80001FE4`, 0x80002494), désactivé (`D_800521F9` = 0). Hook
0x80002498 (`tgo_wide_frame_clear`, `src/widescreen.cpp`) : activé en course à 3-4 joueurs, en 4:3 comme en large ; en large,
le scissor de début d'image est ramené à la taille réelle (hook 0x800023B0) pour que RT64 efface aussi les côtés.

## Vérifié (automatique, manettes virtuelles, 1920x1080)
- 4 joueurs, large et 4:3 : Car Select de chaque joueur, course, pause et reprise, côtés noirs ; voitures 2 et 4 accélèrent,
  voiture 3 braque à gauche, voiture 1 immobile ; vibrations des joueurs 3 et 4 au contact des murs.
- Débranchement du joueur 4 (ou 3, ou 2) en course : sa voiture ralentit ; nouvelle manette branchée : elle prend sa place et
  la voiture repart. Captures `notes/screens/manettes/`.
- 3 joueurs (4e case : carte) et 2 joueurs (écran large, vue du joueur 2 en mouvement) : idem.
- Clavier en joueur 2 (F5/F6) avec une manette Xbox en joueur 1 : Car Select et course à 2.
- Cadence sous `--timing-log` : 50 VI/s, 25 display lists/s à 2 et 3 joueurs.
- Non vérifié : deux vraies manettes, vibration ressentie sur une vraie manette du joueur 2 à 4.
