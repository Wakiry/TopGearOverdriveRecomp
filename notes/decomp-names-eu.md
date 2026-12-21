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

## 3. Frontieres du code jeu
| Frontiere | Resultat | Preuve |
|---|---|---|
| displayobj (0x80017BD0) | **confirmee** | 0x80017B80 n'est appelee que depuis `camera.s` (6 appels directs, 7 pointeurs) et est la seule a lire D_80100522 |
| list (0x8003C240) | **confirmee** | constantes 0x80060E70-0x80060EA0 des fonctions 0x8003B144-0x8003BB1C continuent sans trou celles de math3d ; celles de list commencent a 0x80060EC0 |
| game (0x80011DB0) | **restreinte a 0x80011C40 ou 0x80011DB0** | 0x80011870 et 0x80011898 lisent D_80052648, lu seulement par ren_n64 ; 0x80011D14 n'est pas alignee sur 16. 0x80011C40 (appelee depuis `main.s`, initialise D_800FFD10 et des listes) est peut-etre le debut de `game.c` : non tranche |
| shop / game_80022C10 / vehicle | **aucune frontiere de plus** | seules deux fins de fichier a bourrage (0x80022C10, 0x80023970), deja en place ; constantes de shop contigues jusqu'a 0x80060588 ; `game_80022C10` (4 fonctions) reste un fichier |
Script d'appoint (hors depot) : balayage des lui/%hi de chaque fonction par region ; bourrage = `nop` apres le dernier `jr ra`.

## 4. Fonctions du jeu nommees (26) et ressources
Noms ecrits dans `symbol_addrs.txt` (section « Fonctions du jeu nommees ») et dans les `func =` des hooks du TOML (4 hooks
d'attente active gardent `func_800007F8`, `func_800009CC`, `func_800065CC`, `func_80009180`). Confiance par ligne.
| Adresse | Nom | Confiance |
|---|---|---|
| 0x800016BC | `vi_retrace_update` | moyenne |
| 0x800018D4 | `frame_time_update` | moyenne |
| 0x80001FE4 | `render_views` | moyenne |
| 0x80004044 | `draw_track_geometry` | faible |
| 0x80004AD4 | `draw_hud_objects` | faible |
| 0x8000615C | `res_load` (« Loading group %d-%d ») | haute |
| 0x80006AC0 | `set_video_mode` | haute |
| 0x8000C1D4 | `draw_object` | faible |
| 0x8000D7F8 / 0x8000E188 | `draw_particle_rect` / `draw_particle_rect_sized` | moyenne |
| 0x8000E638, E7F8, E940, ECA8 | `spark_lines_begin`, `_flush`, `spark_line_add`, `spark_lines_end` | moyenne |
| 0x80012258 | `view_setup_fov` | faible |
| 0x8001F1DC | `menu_cursor_set_row` | moyenne |
| 0x8002C77C | `ai_update_visibility` | faible |
| 0x80039620 | `world_to_screen` | moyenne |
| 0x8003E3A0 / 0x8003EF38 / 0x8003F178 | `draw_snow` / `draw_rain` / `draw_particles` | haute |
| 0x8003E58C / 0x8003E5F8 | `particle_pool_init` / `particle_pool_init_race` | moyenne |
| 0x8003E938 / 0x8003E9DC | `light_halo_register` / `draw_light_halo` | moyenne |
| 0x8003FABC | `audio_stream_thread` | moyenne |
Deja nommees avant : `assert`, `rom_dma_copy`, `decompress`, `huff_*`, `bit_length`. Reste **466 fonctions en `func_XXXXXXXX`** : leur
nommage demande une lecture fonction par fonction (non faite). Les commentaires du TOML et les notes antérieures gardent les
anciens noms `func_XXXXXXXX` (l'adresse reste la clef).

Ressources (53, `notes/decompress-eu.md`) : la nature exacte de chaque entree reste a prouver. Connu : table 0 (7 entrees, type 1,
0xBF58-0x96078 octets) = textures + modeles, `t0[2]` 594 descripteurs ; table 1 (16, type 0) = 3 descripteurs (1 type 1 + 2 type 2),
vehicules probables ; table 2 (18, type 2) = 1 descripteur, ~0x26000 octets, piste/decor probables ; table 3 (12, type 3,
~1 Mo, avec delta `t3[9]` sur `t3[4]` et `t3[11]` sur `t3[1]`) = pistes chargees en D_801021CC. Le chargeur est `res_load`
(`type`, `index`, destination). Aucun nouveau fait sur le contenu n'a ete etabli ici.
