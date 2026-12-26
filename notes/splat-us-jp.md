# Versions US et JP de la decompilation (25/12/2026)

ROM reconstruites identiques : US `75ebbe45...`, JP `be62d75c...`, EU toujours `bad781b7...` (`notes/logs/splat-usjp-{us,jp,eu}.log`, non versionnes).
Essai de N64Recomp sur les deux ELF (TOML minimal temporaire, sans hooks) : code retour 0. Rien n'a ete lance en jeu.

## Fichiers
- `decomp/tools/port_symbols.py --to us|jp` : portage (methode en tete du script). Il a besoin d'un EU construit (`decomp/build.py --version eu`).
- `decomp/versions/<ver>/splat.yaml`, `include/` (copie de l'EU), `symbols/` :
  - `symbol_addrs.txt` : **genere**, ne pas modifier a la main ;
  - `local_addrs.txt` : 11 fonctions libultra propres a US/JP, nommees a la main ;
  - `map_fixes.tsv` : correspondances tranchees a la main, avec la raison ;
  - `eu_map.tsv` : adresse EU, adresse cible, nom, confiance, type (`func`, `data`, `insn`, `rom`, `ref`), preuve.
- `decomp/versions/eu/symbols/extra_addrs.txt` : adresses en dur de `src/`, `tools/` et des hooks du TOML. A completer si une adresse est ajoutee, puis relancer le portage.
- `decomp/build.py` : `us` et `jp` ajoutes. `.gitignore` : deja correct (`asm/`, `assets/`, `build/` ignores).

## Segments (adresses ROM ; vram = rom + 0x7FFFF400 dans `main`)
| | EU | US | JP |
|---|---|---|---|
| fin du .text CPU / rspboot | 0x500B0 | 0x4FD80 | 0x4FE20 |
| .data | 0x526A0 | 0x52370 | 0x52410 |
| .rodata | 0x60690 | 0x5FEF0 | 0x5FF90 |
| .bss (vram, taille) | 0x800616E0, 0xC82D0 | 0x80060F40, 0xC82F0 | 0x80060FF0, 0xC8300 |
| tables de fichiers | 0x622E0 | 0x61B40 | 0x61BF0 |
| ressources communes | 0x62630 | 0x61E90 | 0x61F40 |
| voitures | 0x15F210 | 0x15EB40 | 0x15FD70 |
| decors | 0x1DA4C0 | 0x1D9DF0 | 0x1DB020 |
| pistes et MP3 | 0x284730 | 0x284060 | 0x285290 |
| SFX | 0xBC8330 | 0xBC7C60 | 0xBC8E90 |
| remplissage 0xFF | 0xBE64A0 | 0xBE4810 | 0xBE5A40 |

XXH3-64 des ROM (`xxh3_z64` de `GameVersion`) : EU 0x6889A83F674DE068 (valeur deja dans `src/`), US **0xA98BE836A8B1845D**, JP **0xD70C7C59FB09E33E**.

## Bilan du portage
- Les 492 fonctions du jeu sont toutes retrouvees, meme ordre et memes fichiers. Aucune correspondance `douteuse` restante.
- Le decompte « 5105 symboles » vient de `nm` et inclut les `.NON_MATCHING` et les symboles de link. Il vaut aujourd'hui 5087 en EU, 5083 en US, 5087 en JP.
- **Noms EU sans equivalent (11, identiques en US et JP)** : `osViSetYScale`, `__osMotorAccess`, `__osPfsSelectBank`, `__osSumcalc`, `__osIdCheckSum`,
  `__osRepairPackId`, `__osCheckPackId`, `__osGetId`, `__osCheckId`, `__osPfsRWInode`, `bcmp`. La fonction non nommee `func_80047BB0` (pimgr) manque aussi.
- Donnees EU absentes : variables de libultra 2.0I (D_8005DAFC, D_8005EE70, D_8005EEB0, D_8005EEB4, D_800F4580, D_800F45BC, D_801008C8 a D1, D_80118E38) et la chaine « shutdown! ».
- `sans_objet` (3) : remplissages a zero jamais references. Confiance `moyenne` : adresses encadrees par deux references de meme decalage (non lues directement
  par le code), `osLeoDiskInit`, et en JP `menu_confirm_enter`.
- Controle croise US -> JP : les 14 offsets ROM et tous les noms concordent. Les 3 conflits de ce passage sont expliques : debut du bss partage avec la fin
  de la rodata (JP a 0x10 octets de plus), et les deux tableaux de menu du point JP ci-dessous.

## Hooks du TOML : ce qui change en US et JP
Toutes les adresses sont dans `eu_map.tsv` (`hook:`). Les hooks non cites ci-dessous tombent sur la meme instruction, avec les memes registres.
| EU | US et JP | Remarque |
|---|---|---|
| 0x80007280 | **absent** | attente du compteur VI, supprimee en NTSC : ne pas creer ce hook |
| 0x80001884 | 0x80001918 | hStart ecrit 4 fois au lieu de 2 ; accrocher avant la premiere ecriture, meme registre v0 |
| 0x80003EA4 | 0x80003F20 | registre source t2 au lieu de t4 ; `v1` (seul utilise) inchange |
| 0x800074D0 | 0x800075C4 | `jal osViSetMode`, equivalent |

## Points a traiter cote `src/`
1. **Modes VI** : l'EU utilise FPAL_LAN1 (course) et PAL_HAN1 (640x480). US/JP utilisent NTSC_LAN1 et NTSC_HAN1, plus MPAL_LAN1 et MPAL_HAN1 si `osTvType` vaut 2.
   hStart (`tgo_transition_mode_set`) : 0x8005E8DC -> US 0x8005D84C / JP 0x8005D8EC ; 0x8005E29C -> US 0x8005DACC / JP 0x8005DB6C. Les variantes MPAL sont a +0x8C0.
   `osTvType` (0x80000300) doit valoir 1.
2. **`osViSetYScale` n'est jamais appele** en US/JP : pas d'etirement 0,8333.
3. **Microcodes fifo 2.05** au lieu de 2.06. Les hashs XXH3 des segments F3DEX2 et L3DEX2 (texte et donnees) correspondent aux entrees 2.05 deja presentes dans
   `rt64_gbi.cpp`, donc aucun changement du fork n'est attendu ; le rendu des lignes reste a verifier en jeu. Texte L3DEX2 identique a la 2.06.
4. **Vibrations** : le jeu appelle `osMotorStart` et `osMotorStop` au lieu de `__osMotorAccess` (les deux existent dans librecomp).
5. Courses des six saisons et table des demos : octets identiques dans les trois versions.
6. `decomp/tools/tgo_decompress.py` ne connait que les tables EU (`TABLES_EU`).

## Differences de code reelles EU -> US et JP
Les numeros de ligne d'assert et les choix de registres ne sont pas repris.
- `main_boot` : ne vide plus la RDRAM de 0x80140000 a 0x803FFFFF ; sauvegarde 4 modes VI au lieu de 2.
- `main_game_loop` (**50/60 Hz**) : pas de temps = VI / 2, sans le facteur 6/5 de l'EU. `frame_time_update` est identique. 60 VI/s donnent donc le temps reel.
- `main_shutdown` : restaure les modes MPAL ; ni `osViSetYScale(1.0)` ni message « shutdown! ».
- `vi_retrace_update` : hStart = 0x6C a 0x2EC (EU 0x78 a 0x300), 4 modes ; ne teste plus `__osShutdown`.
- `main_start_threads` : n'appelle plus `main_transition_set_offset(0, 0)`.
- `render_views` : bordures des vues calculees un peu autrement (l'EU ajoute 1 pixel dans un cas).
- `set_video_mode` : vStart NTSC (course 0x2501FF, EU 0x2F0269), choix NTSC/MPAL par `osTvType`, pas de `osViSetYScale`, pas d'attente du compteur VI,
  tampon d'image efface a 0 (EU : rempli de 1).
- `pad_rumble_thread` : `osMotorStart`/`osMotorStop` ; vibrations non limitees a la scene de course (test `scene == 2` absent).
- `snd_ai_submit_buffer` : si `__osShutdown` est non nul (reset console), boucle infinie sans appel libultra (US 0x8003FCB0, JP 0x8003FD50), la ou l'EU appelle
  `osStopThread(0)`. Sans effet tant que l'hote ne met pas `__osShutdown` a 1.
- Sons : **19 effets au lieu de 21** ; numeros decales de 1 ou 2 dans les menus, la boutique, les vehicules et la course, et dans la table D_80053DFC.
  Compte a rebours : son 0x10 (EU : 1).
- libultra : version plus ancienne que la 2.0I de l'EU, liee dans un autre ordre. Reecrites : EEPROM, `osMotorInit`, `__osContRamRead/Write`, CRC, `__osSiRawStartDma`,
  `__osViSwapContext`, `osLeoDiskInit`. En plus : `osMotorStart`, `osMotorStop`, `osCartRomInit`, `__osPackRamReadData`, `__osPackRamWriteData`.

### Propre a l'US
- `camera_hud_speed_update` : vitesse sans le facteur 1,6 (mph ; EU et JP en km/h).

### Propre au JP (menu et compteur seulement, le reste est identique a l'US)
- `camera_hud_speed_update` : km/h comme l'EU, trois constantes de position differentes.
- Numeros d'images et positions decales (images japonaises en plus) : `menu_main_enter`, `menu_players_enter`, `menu_players_update`, `menu_laps_enter`,
  `menu_pad_options_enter`, `menu_pad_options_update`, `menu_pad_arrow_point`.
- `menu_confirm_enter`, `menu_confirm_leave` : un objet affiche de plus. C'est l'origine des votes en conflit sur D_800E9EB8 et D_800E9EC0.

### Ressources
Voitures, decors, pistes et MP3 : octets identiques dans les trois ROM. Seules les ressources communes (table 0) et la banque SFX different :
les textures regionales du pack HD ne peuvent venir que de la table 0 ou des donnees du segment `main`.
