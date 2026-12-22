# Noms et frontieres de la decompilation EU (21/12/2026)

Les quatre chantiers « decompilation » de CLAUDE.md. ROM reconstruite toujours identique (SHA-1 `bad781b7...`,
`notes/logs/decomp-names-build.log`) ; N64Recomp : 0 erreur ; exe reconstruit, demo 10 (hooks) et fermeture verifies.

## 1. Noms libultra/libm en confiance faible (15 fonctions)
Verification par comportement (`decomp/versions/eu/asm/libultra`, `libm`) :
- `__osPfsRequestOneChannel`, `__osPfsGetOneChannelData`, `__osPfsRequestData`, `__osPfsGetInitData` : **haute**. Paquets PIF
  `01 03 00 FF FF FF` + octet de fin `0xFE`, nombre de canaux lu dans `__osMaxControllers` (D_801008C4), decodage de l'erreur
  (`byte1 & 0xC0 >> 4`), du type (`b4 << 8 | b3`) et du statut.
- `__osRepairPackId`, `__osCheckPackId`, `__osGetId`, `__osCheckId`, `__osPfsRWInode` : **moyenne** (graphe d'appels : `__osGetId`
  appelle `__osCheckPackId`/`__osRepairPackId`, `__osCheckId` utilise `bcmp`, tous passent par `__osContRamRead/Write` et
  `__osPfsSelectBank`).
- `__osLeoResume` (`__osEnqueueThread`/`__osPopThread`) et `__osLeoAbnormalResume` (appelle `__osLeoResume`) : **moyenne**.
- `rmonPrintf` : corps vide (sauvegarde des 4 arguments), **moyenne**.
- `sin`, `cos`, `tan` : **haute** (division par pi, reduction modulo pi, seuil 1e-8 ; `cos`/`tan` appellent le noyau `func_8004E210`).
- `log10` : **haute** (`log(x) * 0.4342944819`, constante D_800616D8).
- **`ldexp` etait faux : c'est `modf`** (0x8004F3A0, masque la mantisse selon l'exposant, renvoie `x - partie entiere`, ecrit la
  partie entiere par le pointeur a2). Renomme ; `modf` est dans la liste interne de N64Recomp, donc retire de `renamed` du TOML
  (le repeter provoque « does not exist »). Le fichier splat reste `libm/ldexp` (nom de sous-segment seulement).

## 2. Donnees libultra
Nommees dans `symbol_addrs.txt` (section « Donnees libultra ») : `osClockRate` (62 500 000), `osViClock`, `__osShutdown`
(teste par le gestionnaire de pre-NMI ; le jeu le lit aussi), `__OSGlobalIntMask` (0x003FFF01), file des threads
(`__osThreadTail`, `__osRunQueue`, `__osActiveQueue`, `__osRunningThread`, `__osFaultedThread`), `__osTimerList`/`__osBaseTimer`,
`__osPiDevMgr`, `__osCurrentHandle`, `__osViDevMgr`, **`osViModeTable` (0x8005DB00, entrees de 0x50 octets, premier mode NTSC LPN1 :
ctrl 0x320E, largeur 0x140, vsync 0x20D ; les « D_8005E8C0... » vus par `main` sont les types 0x2C/0x2D de la meme table)**,
`__osViContexts` + `__osViCurr`/`__osViNext`, `__osSiAccessQueueEnabled`, `__osPiAccessQueueEnabled`, `__osContLastCmd`,
`__osMaxControllers`, `__osPfsPifRam`. Non faits : tables libm (D_8005EEC0/F0C0, constantes), constantes et chaines de
`libultra.rodata`, sous-champs des gestionnaires. Piege splat : une virgule suffit ; `;` et `:` dans le commentaire d'un
symbole font echouer la lecture de `symbol_addrs.txt`.

## 3. Frontieres du code jeu (mise a jour 21/12/2026, soir)
Methode : une donnee (statique) lue par plusieurs fonctions ne peut pas etre coupee par une frontiere de fichier. On calcule, pour chaque
debut de fonction aligne sur 16, s'il est « couvert » par un intervalle de statiques partages (< 0x4000) ; un debut libre est un
candidat de frontiere. Les 21 frontieres deja connues sont toutes libres (contre-verification).
| Frontiere | Resultat | Preuve |
|---|---|---|
| displayobj (0x80017BD0) | **confirmee** | 0x80017B80 n'est appelee que depuis `camera.s` et est la seule a lire D_80100522 |
| list (0x8003C240) | **confirmee** | constantes 0x80060E70-0x80060EA0 sans trou avec celles de math3d ; celles de list commencent a 0x80060EC0 |
| **game : 0x80011C40** | **tranchee** (`splat.yaml` : ROM 0x12840) | les statiques D_800E9DF0/DF4/DF8 ne sont lues que par 0x80011C40, 0x80011DB0, 0x80011E34 (et 0x800127F4/0x80012804) ; 0x80011870 et 0x80011898 restent dans ren_n64 (D_80052648 n'y est lue que par ren_n64). ROM reconstruite identique |
| menu / shop / game_80022C10 / vehicle | **aucune frontiere en plus** | les seuls debuts libres sont 0x8001A0F0, 0x8001FDD0, 0x80022C10, 0x80023970, deja en place ; le « fichier sans assert » possible de 0x8001A0F0 a 0x8001AC10 est couvert par des statiques de menu |
Debuts libres non prouves (dans main, camera, math3d) : 0x80007570, 0x80007EF0, 0x80015D80, 0x8003B860, 0x8003BA40 (math3d : constantes contigues, donc pas une frontiere).

## 4. Fonctions du jeu : toutes nommees
Les 492 fonctions du jeu portent un nom (0 `func_XXXXXXXX` dans `asm/game`) : 34 avant, **458 le 21/12/2026** par 7 sous-agents
(un par groupe de fichiers, un TSV par groupe dans `notes/names/*.tsv` : adresse, nom, confiance, description). Confiance de ces 458 :
voir le decompte des TSV. Chaque nom est dans `symbol_addrs.txt` (section « par module ») ; les 44 hooks du TOML
utilisent les nouveaux noms (aucun `func_` restant dans les `func =`). Prefixes : `main_`, `pad_`, `res_`, `ren_`, `game_`, `race_`, `vehicle_`,
`ai_`, `menu_`, `logos_`, `shop_`, `mp3_`, `snd_`, `particle_`, `math_`, `list_`, `camera_`, `dobj_`, `track_`, `game2_`.
Les noms en confiance **faible** (environ 60) sont des deductions ; ceux de confiance moyenne viennent de la structure et des appelants.
Correction : 0x8003FABC n'est pas le thread audio mais l'envoi d'un tampon a l'AI (`snd_ai_submit_buffer`) ; le thread est `snd_main_thread`
(0x8003FC94). Piege : `asm/1000.s` (segment `hasm`, ecrit a la main) appelait `func_80000450` : remplace par `main_boot`.
Faits releves par les agents : un vehicule = 0x1EC octets a partir de D_800F5900 (4 roues de 0x2C) ; le MP3 est un decodeur MPEG-2 LSF couche III
mono (une granule par appel, `mp3_decode_frame` 0x80043C1C) ; mixeur ADPCM 4 bits sur 8 voix ; machine a etats des scenes
(`race_main`) 0 logos, 1 menu, 2 course, 3 boutique, 4 fin de saison, 5 erreur ; table de 13 ecrans de menu a D_80053A2C (0x18 octets par ecran).

## 5. Ressources (53) : identifiees par traçage de `res_load` (hook `TGO_RES_LOG=1`)
`res_load(type, indice, entree)` (0x8000615C, message « Loading group %d-%d ») : **`type` = table (attention : l'ordre des tables est
celui du chargeur, pas celui de `notes/decompress-eu.md`)**, `indice` = emplacement de destination, `entree` = numero dans la table.
29 demos forcees (une par course distincte, voiture `i % 15`) + menus + apercus + couleurs + generique (`notes/logs/res/`, non versionne).
| Type du chargeur | Table ROM | Entrees | Contenu etabli |
|---|---|---|---|
| 0 | 0x62350 (base 0x15F210, `t1_*`) | 16 | **modeles de vehicules** : entrees 0 a 14 = les 15 voitures (la demo charge la voiture du joueur en emplacement 0 puis 5 adversaires : 10-14, 5-9 ou 0-4 selon `voiture % 3`) ; entree 15 chargee seulement par le generique avec l'entree 4 (voiture speciale/generique) |
| 1 | 0x622E0 (base 0x062630, `t0_*`) | 7 | **ressources communes de course** : entrees 0, 1 et 2 chargees a chaque course (emplacement 6) ; entrees 4 et 6 chargees par les apercus (Track/Car Select) ; 3 et 5 non observees |
| 2 | 0x62450 (base 0x1DA4C0, `t2_*`) | 18 | **ensemble de decor de la course** : entree = octet 9 de la structure de course (`race[9]`, que `extract_all.py` appelait « musique ») ; observees 0-11, 13-17 (16 = piste de fond du menu principal) ; 12 non observee |
| 3 | 0x62570 (base 0x284730, `t3_*`) | 12 | **geometrie de la piste** : entree = octet 8 de la structure de course (numero de piste 0 a 11) ; `t3[9]` et `t3[11]` sont des deltas sur `t3[4]` et `t3[1]` |
Structure de course (28 octets, 6 saisons x 8 courses, 29 combinaisons distinctes) : octet 8 = piste (table 3), octet 9 = decor (table 2),
octets 10-12 = moment, meteo, miroir (cf. `tools/textures/extract_all.py`). Les noms exacts des pistes et des voitures (texte affiche) restent
a relier aux chaines du jeu : non fait. `notes/decompress-eu.md` donnait l'ordre des tables 0/1 a l'envers ; le present tableau fait foi.

## 6. Verification en jeu des 59 noms de faible confiance (21/12/2026, soir)
Methode : hook temporaire sur l'entree de chacune des 59 fonctions (journal par fonction, scene, mode de jeu et, pour les cameras, l'octet de mode a +0x49),
puis 8 demos, les taches menus/apercus/generique/manette/couleurs et trois courses jouees (touches C, L, R, Z, B, croix, pause, arrivee forcee,
avec et sans fin de saison). Le hook et le code de journal ont ete retires apres coup (rien n'est conserve dans `src/` ni dans le TOML).
Resultat : 41 noms passent a haute ou moyenne, 18 restent faibles.
- **Confirmes** : feux d'artifice de l'arrivee (`ren_fw_*`, haute), icones de resultats et prime (haute), pistes (`track_*`), vehicule (`vehicle_*`), HUD, scene et lumieres.
- **Cameras** (octet +0x49) : mode 6 = camera principale de course (`camera_update_attached`) ; mode 1 = **vue arriere** (C bas), renommee `camera_update_rear_view` ;
  mode 4 = survol a l'arrivee et en demo ; mode 8 = apres l'arrivee. Modes 0 (`camera_update_chase`) et 3 (`camera_update_orbit`) non observes.
- **Options** : l'ecran Options lance le mode de jeu 2 (course d'essai avec dialogue de reglage du son, barres Sbar et SCur) : `menu_options_start_race` et
  `race_sound_dialog_*` confirmes. Le 4e choix du menu principal lance le **generique** : `menu_start_ai_race` renomme `menu_start_credits_race`.
- **Restent faibles (18)** : code mort jamais appele ni reference (`ren_palette_copy_opaque`, `game_fall_step`, `game_object_look_at`, `camera_follow_smooth`,
  `dobj_path_find_link(_reverse)`, `math_line_hits_sphere`, `race_clear_car_models`), non declenches par nos tests (`camera_update_orbit`, `ren_light_object_vertices`,
  `track_tint_vertex_colors`, `race_minimap_move`, `ren_fw_spawn_trail`) et sans preuve de role (`res_entry_activate`, `pad_save_get_variant`,
  `game_pad_inject_buttons`, `game_reset_slot_tables`, `game_slot_clear`, `race_pause_menu_item_update`).
Tableau final : 165 haute, 275 moyenne, 18 faible.

## 7. Les 18 derniers noms faibles (22/12/2026)
Chaque fonction et ses appelants lus en entier, puis verification en jeu (meteo forcee, mode de camera force, captures `notes/screens/noms/`).
Plus aucun nom faible : 183 haute, 275 moyenne.
- **Renommees** : `res_entry_register_model`, `camera_update_free` (ex `orbit` : camera libre, A avance, B recule, stick tourne),
  `ren_headlights_light_vertices` (phares, meteo 1 = nuit, absente des six saisons), `game_pad_add_buttons` (boutons logiques : A 0x20, B 0x40, Z 0x800),
  `game_gravity_drop` (ex `fall_step`).
- **Sauvegarde** : `pad_save_get_variant` = variante 0/1/2 tiree a la creation (62/31/6 %), qui fixe le nombre de voitures debloquees (12/13/14, `D_80102A71`).
- **Corrections des sections 6 et de la veille** :
  - C bas **change de vue** (mode 0 poursuite -> mode 1 rapprochee), ce n'est pas la vue arriere : `camera_update_rear_view` redevient `camera_update_vehicle_view`.
  - La camera principale est 0x801004D8 (mode 0, `camera_update_chase`), pas 0x80100568. **R** = vue arriere (drapeau 0x200, `camera_update_attached`).
  - `race_pause_menu_item_update` est en confiance moyenne (il etait liste a tort parmi les faibles).
  - Le detail « restent faibles » de la section 6 est remplace par la presente section.
- `game_reset_slot_tables` et `game_slot_clear` : comportement lu (moyenne), les deux tables remises a 0xFF ne sont jamais lues.

## 8. Numeros de pistes et de voitures (22/12/2026, lus a l'ecran)
Le jeu n'affiche **aucun nom de voiture** (Car Select montre le modele seul). Les noms de pistes s'affichent dans Track Select et Car Select ; ils ne sont
ni en texte dans la ROM, ni dans les ressources decompressees, ni en RDRAM (probablement des images). Releve : course ecrite dans la premiere
entree de saison, puis capture de l'ecran (`notes/screens/noms-affiches/`, non versionne).
| Piste (octet 8, table 3) | Nom affiche |
|---|---|
| 0 et 5 | Frigid Peaks |
| 1, 6 et 11 | Fertile Canyon |
| 2 et 7 | Swampy Depot |
| 3 et 8 | Down Town |
| 4 et 9 | Sandy Beaches |
| 10 | Space Truckin' (apercu « ? », icones extraterrestre) |

`t3[9]` et `t3[11]` sont des deltas de `t3[4]` et `t3[1]`, ce qui concorde avec les noms.

| Voiture (table 0, meme numero que la position dans Car Select, verifie par `res_load`) | Modele (description, sans nom dans le jeu) |
|---|---|
| 0 | coccinelle moderne (jaune) |
| 1 | coupe sportif avec aileron (brun rouge) |
| 2 | tout-terrain a rampe de phares (vert sombre) |
| 3 | coupe bas (bleu) |
| 4 | sportive a bandes blanches (rouge) |
| 5 | gros 4x4 type Hummer (vert) |
| 6 | coupe arrondi (grenat) |
| 7 | supercar a grand aileron (rouge orange) |
| 8 | prototype a roues apparentes (vert) |
| 9 | supercar (blanche) |
| 10 | hot-dog |
| 11 | sportive a decor flammes |
| 12 | logo N (Nintendo) sur roues |
| 13 | taco |
| 14 | roulotte avec un ane |
| 15 | non proposee au choix, chargee par le generique |
