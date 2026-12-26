# CLAUDE.md

## Contexte
- Tu es un ingénieur en rétro-ingénierie.
- Projet : recompilation statique de **Top Gear Overdrive** (Nintendo 64) vers PC, avec N64Recomp.
- Réponds en français. Sois précis et technique, sans pédagogie superflue.

## Règles de sécurité et de dépôt
- La ROM appartient à l'utilisateur. Ne la télécharge jamais, ne la publie jamais, ne la commite jamais.
- Les dossiers `baserom/`, `assets/`, `asm/` (sorties de splat) et `build/` doivent figurer dans `.gitignore`.
- Ne modifie pas les sous-modules (`external/N64Recomp`, `external/N64ModernRuntime`, `external/RT64`). Signale-moi s'il faut en changer.
  - **Exception validée** : `external/N64ModernRuntime` est forké localement, branche `tgo-fixes` (base e4342ae), pour corriger les bugs d'ultramodern. Modifications autorisées sur cette branche uniquement ; commits seulement sur ma demande. Fork GitHub : https://github.com/Wakiry/N64ModernRuntime (branche `tgo-fixes`, remote `origin` ; l'original est le remote `upstream`).
  - **Exception validée (18/12/2026)** : `external/RT64` est forké localement, branche `tgo-fixes` (base d9817c6), pour ajouter L3DEX2 fifo 2.06 et `line3D`. Même règles : modifications sur cette branche uniquement, commits seulement sur ma demande. Ces forks sont maintenus par nous et restent nos sous-modules. Fork GitHub : https://github.com/Wakiry/rt64 (branche `tgo-fixes`, remote `origin` ; l'original est `upstream`). Un nouveau commit d'un fork doit être poussé sur son fork avant le push du dépôt principal qui le référence.

- Ne fais aucun commit ni push sans ma demande explicite.
- Dépôt public : n'écris jamais dans un fichier versionné un chemin contenant mon nom de session Windows (`C:\Users\<nom>\…`) ni d'autre donnée personnelle ; utiliser des chemins relatifs ou `%USERPROFILE%`. L'historique a été nettoyé le 21/12/2026.
- Tous les messages de commit, les releases et le changelog sont rédigés **en anglais**.
- Ne supprime aucun fichier sans ma confirmation.

## Pipeline du projet
1. **Split de la ROM** : splat (`splat64[mips]`, Python) à partir d'un fichier YAML de configuration. Sorties : `asm/` et `assets/`.
2. **Symboles** : produire un ELF avec symboles, indispensable à N64Recomp. Source : notre décompilation (`decomp/`, splat + `symbol_addrs.txt`), assemblée et linkée par `decomp/build.py`.
3. **Recompilation** : N64Recomp prend en premier argument un fichier TOML qui indique les chemins d'entrée et de sortie, et permet de stubber ou d'ignorer certaines fonctions.
4. **Build PC** : CMake (C++20) compile le C généré, lié au runtime (N64ModernRuntime : `ultramodern` + `librecomp`) et au renderer (RT64).
5. **Test** : lancement du binaire, comparaison du comportement avec la ROM d'origine.

## Organisation du dépôt (un seul dépôt, décompilation isolée)
- Objectif : supporter **toutes les versions de la ROM** (EU, puis US, JP, révisions éventuelles).
- `decomp/` : autonome, sans dépendance vers le reste. Entrée `baserom/`, sortie ELF + symboles dans `build/`. Doit pouvoir être extrait en dépôt séparé (`git subtree split`).
  - `decomp/versions/<ver>/` : YAML splat et `symbols/` propres à chaque version (`eu`, `us`, `jp`…).
  - `decomp/tools/` : scripts communs (vérification des SHA-1, portage des symboles entre versions).
- `recomp/versions/<ver>/` : TOML N64Recomp par version ; `recomp/patches/` : patches écrits par **nom de symbole**, jamais par adresse.
- `src/` : code PC (runtime, intégration RT64). `notes/` : logs et rapports des sous-agents.
- Dépôt GitHub : https://github.com/Wakiry/TopGearOverdriveRecomp (public, licence GPL-3.0, depuis le 21/12/2026). Push seulement sur ma demande, jamais de release sans mon accord.

## Versions de ROM connues
| Version | Code | Rév. | SHA-1 | Fichier |
|---|---|---|---|---|
| Europe | NRCP | 0 | `bad781b7a3fe73a0127223cd807fafbc4007dccf` | `baserom/Top Gear Overdrive (Europe).z64` |
| USA | NRCE | 0 | `75ebbe451906ce68b0dd43eef9ee44416452a4f1` | `baserom/Top Gear Overdrive (USA).z64` |
| Japon | NRCJ | 0 | `be62d75c7ac1067111cd213365a9583550f897f3` | `baserom/Top Gear Overdrive (Japan).z64` |

## Sous-agents
- Délégation par défaut aux sous-agents de `.claude/agents/` (splat-config, re-analyst, recomp-toml, build-engineer) ; les petites tâches restent dans la conversation principale.
- Modèles actuels : build-engineer, re-analyst, splat-config → `opus` ; recomp-toml → `sonnet`.
- Alerte-moi dès qu'un sous-agent devrait changer de modèle (tâche devenue plus simple ou plus complexe, résultats insuffisants, coût disproportionné), avec le modèle recommandé et la raison. Ne modifie pas son modèle sans mon accord.
- Chaque sous-agent doit rendre un **résumé court (10 lignes maximum)** : ce qui a été fait, les fichiers modifiés, les points bloquants, la prochaine étape.
- Le détail (logs, sorties brutes) va dans un fichier sous `notes/`, dont le chemin est donné dans le résumé.
- Ne jamais coller une sortie brute longue dans la conversation principale.

## Commandes utiles (Windows)
- Python : `py -m pip install splat64[mips]`
- Configuration CMake : `cmake -S . -B build -G Ninja`
- Build : `cmake --build build`
- Après l'ajout d'un fichier source, CMake se reconfigure : lancer le build depuis un environnement VS x64 (`vcvars64.bat`) avec `C:\Program Files\LLVM\bin` dans le PATH, sinon le cache est vidé (réparer avec `cmake --fresh` et les options de `CMakeLists.txt`)
- Réglages graphiques : `build/bin/userdata/graphics.json`, ou `--resolution auto|original|2x|3x|4x|6x|8x`, `--supersampling 1|2|4`, `--msaa off|2|4|8`, `--texture-detail original|full`, `--aspect original|expand`, `--framerate original|display|<n>` (défaut 60)
- ELF + vérif. ROM (Git Bash) : `TGO_MIPS_PREFIX="$(cd ..; pwd)/tools/mips64-toolchain/extracted/bin/mips64-elf-" py decomp/build.py` (depuis la racine du dépôt)`
- Décompression des ressources : `py decomp/tools/tgo_decompress.py "baserom/Top Gear Overdrive (Europe).z64" --all`
- Compiler N64Recomp : `decomp\tools\build_n64recomp.bat`
- Recompiler (N64Recomp) : `build\tools\N64Recomp\N64Recomp.exe recomp\versions\eu\tgo_eu.toml` (idem `us`, `jp`) ; `decomp/build.py --version us|jp` pour les autres ELF
- Trois versions : `py decomp/tools/port_symbols.py` (symboles EU → US/JP), `py recomp/tools/gen_prefix.py eu us jp` (préfixes, relancé par le build), adresses par région dans `src/game_addresses.def` contrôlées par `py tools/check_addresses.py`
- Pack HD fabriqué par l'exe (sans Python) : bouton « Créer le pack HD… » du launcher, ou `TopGearOverdriveRecomp.exe --make-texture-pack` (extraction dans `userdata/textures-extraites/`, pack dans `userdata/textures/`) ; `--extract-all <dossier>` pour l'extraction seule, `build\bin\tgo_make_pack.exe <extraction> <pack>` pour l'assemblage seul ; Real-ESRGAN copié dans `build/bin/realesrgan/` au build
- Pack IA : chargé d'office depuis `build/bin/userdata/textures/` (copie de `build/textures-ia/`, à recopier après chaque nouvelle fabrication) ; `--texture-pack off` pour les textures d'origine
- Manettes : jusqu'à 4, joueurs attribués dans l'ordre de branchement ; clavier = joueur 1, `--keyboard-player 1|2|3|4` ou F5 à F8 en cours de partie. Commandes clavier et manette configurables (launcher ou menu en jeu), clé `controls` de `graphics.json` (`src/input_bindings.*`).
- Menu en jeu : Échap ou Back/Guide de la manette met le jeu en pause (graphismes, son, commandes, langue, quitter) ; réglages enregistrés à sa fermeture (`src/game_menu.*`, `src/settings_ui.*`).
- Launcher : s'ouvre quand le jeu est lancé sans option (double-clic), si `"launcher": true` dans `graphics.json` ou si Maj est enfoncée ; `--launcher` le force, `--no-launcher` l'empêche. 9 langues (fr, en, de, es, it, pt-BR, nl, pl, ru), changées à la volée, clé `language` (vide = langue de Windows, sinon anglais) ; textes dans `src/launcher_i18n.cpp` (clé = texte français). Plein écran : `--fullscreen`/`--windowed`, F11 en jeu
- Release Windows : `py tools/release/package.py <version>` → `build/release/TopGearOverdriveRecomp-v<version>-Windows-x64.zip` (+ `-symbols.zip`), avec `recomplauncher.json`, runtime VC, Real-ESRGAN et licences ; détail `notes/release.md`
- Lancer le jeu : `build\bin\TopGearOverdriveRecomp.exe` (ROM lue dans `baserom/`, ou celle choisie dans le launcher, vérifiée par SHA-1) ; `--timing-log` affiche chaque seconde VI, display lists, échantillons audio et chronos de course lus en RDRAM

## Règles techniques acquises
- splat : toute frontière de subsegment .text doit être alignée sur 16 octets (sinon `as` insère du padding et la ROM ne matche plus).
- N64Recomp : `stubs`/`ignored` du TOML restent vides pour libultra, triée par les listes internes de N64Recomp (y répéter ces noms provoque l'erreur « does not exist »).
- N64ModernRuntime embarque son propre N64Recomp : garder le même commit que `external/N64Recomp`.
- Pas de microcode audio (MP3 décodé sur CPU, `osAiSetNextBuffer`) → RSPRecomp inutile. F3DEX2 fifo 2.06 géré par RT64. **L3DEX2 fifo 2.06** : reconnu et `line3D` dessiné par notre fork RT64 `tgo-fixes` (quad écran, épaisseur `lineWidthFromParameter` dans `src/hle/rt64_rsp.cpp`) ; le hook G_LOAD_UCODE de `src/renderer_rt64.cpp` est retiré, seul le garde-fou contre les microcodes inconnus reste (sans lui, `hleGBI` nul → crash).
- Aucun overlay de code : tout le code est dans le segment `main`.

## Tests en jeu (à faire par l'utilisateur)
Règle : à chaque correctif ou nouvelle fonctionnalité, ajouter ici le test que l'utilisateur doit faire en jeu ; cocher avec la date quand il le confirme (ne jamais cocher sur la seule foi d'un test automatique). Lancement : `build\bin\TopGearOverdriveRecomp.exe` (`--timing-log` pour les mesures).

### À faire
(aucun test en attente)

### Validés
- ✅ 17/12/2026 : course complète à la manette, avec collisions, sans crash (après correctif L3DEX2 étape 10).
- ✅ 17/12/2026 : vitesse PAL (chrono du jeu = temps réel, étape 11).
- ✅ 18/12/2026 : course au clavier.
- ✅ 18/12/2026 : sauvegarde du championnat conservée.
- ✅ 18/12/2026 : lancement des courses depuis Track Select et menus 640x480 (étape 12).
- ✅ 19/12/2026 : son en course normale (statut AI du fork, sans hooks).
- ✅ 19/12/2026 : étincelles visibles en course : orange au contact du sol et des adversaires, parfois bleues avec les adversaires.
- ✅ 19/12/2026 : fermeture du jeu propre (arrêt/join des threads du fork ; moment exact de la fermeture non précisé).
- ✅ 19/12/2026 : Car Select et Track Select sans ligne blanche en haut.
- ✅ 19/12/2026 : flèche des menus, plus de retour en arrière.
- ✅ 19/12/2026 : transitions entre écrans (glissement, plus de voiture incomplète à l'entrée de Car Select).
- ✅ 19/12/2026 : plusieurs courses d'affilée, sans crash ni ralentissement progressif.
- ✅ 19/12/2026 : pluie visible pendant une course complète (vérifiée par Claude, à la demande de l'utilisateur, sur sa vidéo et le journal de la même session : 80 à 100 lignes par image, 25 display lists/s et 50 VI/s stables). Non comparée à ares.
- ✅ 19/12/2026 : bords des textures en course (halo rond, pastille « 1 » entière, jauge continue, plus de trait fin à droite des chiffres et de la flèche), sans défaut nouveau.
- ✅ 19/12/2026 : couleurs des étincelles selon le terrain (bleu-blanc sur neige, brun/vert sur terre et herbe).
- ✅ 19/12/2026 : haute résolution + MSAA x4 (réglages par défaut).
- ✅ 19/12/2026 : fenêtre agrandie ou maximisée, sans ralentissement.
- ✅ 19/12/2026 : épaisseur des lignes (étincelles et pluie).
- ✅ 19/12/2026 : netteté des textures, textures par IA et voiture repeinte (avis global : « ça a l'air tout bon »).
- ✅ 20/12/2026 : écran large à 1 joueur : compteurs aux bords, pause et résultats au centre, étincelles et neige sur les côtés, conduite des adversaires (« semble OK »), 21:9 et fenêtre redimensionnée en course.
- ✅ 20/12/2026 : écran large : aucun décor qui apparaît ou disparaît sur les côtés en roulant.
- ✅ 20/12/2026 : flèche du compteur, plus de petit trait dessous (pack IA).
- ✅ 20/12/2026 : menu principal sans points sur le fond (pack IA).
- ✅ 20/12/2026 : démo automatique en plein écran.
- ✅ 20/12/2026 : 60 et 240 images/s : course complète, vue arrière maintenue puis relâchée, vitesse et son.
- ✅ 20/12/2026 : 120 images/s : vue arrière maintenue puis relâchée, vitesse et son ; course complète sans sensation de saut (après correction).
- ✅ 20/12/2026 : images intermédiaires : rétroviseur, pluie et étincelles sans clignotement ni déformation, commandes aussi réactives qu'en `original`, menus et démo sans image fausse ni saccade gênante.
- ✅ 21/12/2026 : option « Hi-Res » du jeu (Setup, Half et Full) : course affichée normalement, pas écrasée.
- ✅ 21/12/2026 : écran large à 2 joueurs sur images (course forcée en mémoire, joueur 2 sans pilote, 16:9 et 21:9) : deux vues pleine largeur, compteurs et minicarte aux bords, pause et arrivée correctes. Captures `notes/screens/2joueurs/`.
- ✅ 21/12/2026 : fluidité après le plafond du suréchantillonnage (Car Select et course, en fenêtre et en plein écran).
- ✅ 21/12/2026 : launcher à la souris (options, Jouer, réglages retrouvés au lancement suivant, « Choisir la ROM… », « Autre pack… », F11, Entrée/Start, Échap, Maj au lancement).
- ✅ 21/12/2026 : résolutions fixes x3 à x8 choisies dans le launcher.
- ✅ 21/12/2026 : pack HD fabriqué par le launcher jusqu'au bout, vérifié en jeu, et « Arrêter ».
- ✅ 21/12/2026 : plusieurs manettes (Versus avec une manette par joueur, vibrations, débranchement et rebranchement).
- ✅ 21/12/2026 : écran large à 2 joueurs en jouant.
- ✅ 21/12/2026 : 3 et 4 joueurs, côtés de l'écran noirs : validé à la demande de l'utilisateur (pas assez de manettes pour jouer à 3-4) sur la foi du test de Claude avec des manettes virtuelles (écran large et `--aspect original`).
- ✅ 21/12/2026 : release 0.1.0 (`TopGearOverdriveRecomp.exe`) décompressée dans un dossier neuf : launcher sans console, choix de la ROM, course. Sur le PC de l'utilisateur ; pas encore essayée sur un autre PC.
- ✅ 21/12/2026 : launcher en 9 langues (changement immédiat, langue conservée).
- ✅ 21/12/2026 : commandes configurables (launcher et menu en jeu) et menu en jeu (pause, réglages en direct).
- ✅ 21/12/2026 : particules à 60 i/s (fumée, étincelles, neige, halos des feux fluides ; pluie inchangée ; vue arrière, rétroviseur, caméras) : « c'est ok ».
- ✅ 21/12/2026 : latence « Réduite » et « Minimale » (courses à 60 i/s et à la fréquence de l'écran, menus, transitions, démo) : « tout est ok ».
- ✅ 21/12/2026 : pluie à 60 i/s (gouttes qui glissent entre deux tirages) : « c'est ok ».
- ✅ 22/12/2026 : fermeture normale du jeu après le correctif d'arrêt des threads (confirmé par l'utilisateur, testé auparavant).
- ✅ 26/12/2026 : ROM US puis JP (launcher : la région s'affiche) : championnat, une course complète de 3 tours, vitesse (chrono = temps réel), son, écran large, sauvegarde conservée et distincte de l'EU. (« tout est ok »)
- ✅ 26/12/2026 : ROM US ou JP : Versus à 2 joueurs ou plus, vibrations. (« tout est ok »)
- ✅ 26/12/2026 : ROM EU : une course, pour vérifier que rien n'a changé avec l'exe à trois régions (sauvegarde existante retrouvée). (« tout est ok »)
- ✅ 26/12/2026 : Pack HD : « Compléter le pack HD… » avec une ROM US ou JP, « Arrêter » à la souris, relancer, puis jouer une course avec les textures HD. (« tout est ok »)

## Avancement
Version de travail : **Europe (NRCP rev 0)** ; US et JP prises en charge depuis le 22/12/2026. Aucun projet de décompilation de référence n'existe : la décompilation est la nôtre (`decomp/`).

### Terminé
1. **Mise en place du dépôt** : git local (branche `main`, aucun remote ; premier commit 42418f8 le 17/12/2026), `.gitignore`, arborescence multi-versions, sous-modules `external/N64Recomp` (598ce20), `external/N64ModernRuntime`, `external/RT64` (d9817c6). Identité git locale au projet : `Wakiry <17006868+Wakiry@users.noreply.github.com>` (config globale vide, ne pas la modifier).
2. **Split splat EU** : `decomp/versions/eu/splat.yaml`. Code principal ROM 0x1050-0x622E0, VRAM 0x80000450, bss 0x800616E0 (0xC82D0). Rapport `notes/splat-eu-pass1.md`.
3. **Séparation libultra / jeu** : jeu 0x80000450-0x80044B80 (492 fonctions), libultra 2.0I 0x80044B80-0x8004DE10, libm/libc/libgcc 0x8004DE10-0x8004F4B0 ; 131 subsegments .text ; 176 fonctions nommées dans `decomp/versions/eu/symbols/symbol_addrs.txt`. Compilateur GCC (provisoire). Rapport `notes/libultra-split-eu.md`.
4. **Compression** : LZ77 + 2 arbres de Huffman (`decompress` 0x8003CF18, c/compress.c). Outil `decomp/tools/tgo_decompress.py`, 53/53 ressources validées. MP3 brut 0x70AF20-0xBC8330, banque SFX 0xBC8330. Rapport `notes/decompress-eu.md`.
5. **ELF + ROM identique** : `decomp/build.py` → `decomp/versions/eu/build/tgo_eu.elf` (5105 symboles), SHA-1 de la ROM reconstruite identique. Toolchain binutils 2.45 `mips64-elf-*` (libdragon, hors dépôt). Rapport `notes/elf-build-eu.md`.
6. **Recompilation** : `recomp/versions/eu/tgo_eu.toml` → `recomp/versions/eu/generated/` (551 fonctions, 0 erreur ; renommages anti-conflit libc, 7 hooks d'attente active, 2 hooks AI). Rapport `notes/recomp-eu-pass1.md`.
7. **Build PC** : `CMakeLists.txt` + `src/` → `build/bin/TopGearOverdriveRecomp.exe` (cible CMake `tgo_game`, ex-`tgo_eu` ; exe unique EU/US/JP depuis le 22/12/2026) (clang-cl 23, RT64 D3D12, SDL2 fourni par RT64 contrib, ROM identifiée par SHA-1). Démarre à ~60 i/s, dépasse l'écran KEMCO jusqu'à l'écran Snowblind. Rapport `notes/pc-build-eu.md`.
8. **Fork N64ModernRuntime** : branche locale `tgo-fixes`, commit c4dab91 (`thread_queue_remove` + arrêt/join du thread timer avant libération de la RDRAM ; 13/13 arrêts en code 0). Diff `notes/patches/n64modernruntime-tgo-fixes.diff`, rapport `notes/ultramodern-fixes.md`. Option `TGO_ULTRAMODERN_THREADQUEUE_FIX` à OFF (fichier `src/runtime_fixes/thread_queue.cpp` conservé, inutilisé).
9. **Symbole audio corrigé** : 0x80046210 renommé `osAiGetLength` → `osAiGetStatus` (subsegment `libultra/aigetstat`). ROM toujours identique, audio en temps réel. Hooks AI retirés à l'étape 13.
10. **Crash à la première collision corrigé** : bascule de microcode vers L3DEX2 fifo 2.06 (`func_8000E638`) → RT64 `hleGBI` nul → violation d'accès dans `Interpreter::processDisplayLists`. Hook G_LOAD_UCODE + garde-fou microcode inconnu dans `src/renderer_rt64.cpp` (sous-module RT64 intact). Reproductible sans entrée : la démo automatique bascule vers 54 s. Rapport `notes/crash-collision-eu.md`.
11. **Cadence PAL 50 Hz** : le jeu calcule son pas de temps à partir des VI (`func_800018D4`) ; ultramodern envoyait 60 VI/s en dur → jeu 1,2× trop rapide (mesuré par l'utilisateur : 55 s réelles ≈ 66 s jeu). Fork `tgo-fixes` : API `ultramodern::set_native_vi_rate()` (défaut 60), commit 0eab2e2 (diff `notes/patches/n64modernruntime-native-vi-rate.diff`). Hôte : `vi_rate_hz` par version (EU 50, US/JP 60). Mesuré : 50,00 VI/s, temps jeu / temps réel = 1,000, audio temps réel. Rapport `notes/pal-50hz-eu.md`. ✅ Validé en course par l'utilisateur le 17/12/2026 avec `--timing-log` : `race_b` avance de 88 s en 88 s réelles. Vitesse confirmée le 19/12/2026 par la vidéo d'une course complète (chrono affiché = temps réel). `race_a`/`race_b` n'étaient pas des chronos de course, renommés `since_finish` (D_8011D7E4, temps depuis l'arrivée) et `scene_timer` (D_80118490, minuterie de scène) ; le HUD n'affiche que le temps du tour.

12. **Échelle VI (osViSetYScale)** : en course, le jeu affiche du 320x240 en mode PAL LAN1 (285 lignes) étiré par `osViSetYScale(0.8333)` (`func_80006AC0`) ; ultramodern l'ignorait → RT64 lisait 320x288 : 3 images de RDRAM parasite au départ de course et image non étirée (bande noire en bas). Fork `tgo-fixes` (commit 3be4c6d, diff `notes/patches/n64modernruntime-vi-scale.diff`) : `osViSetX/YScale` comme libultra 2.0I (yScale 0x355 en course), `osViSetMode` remet l'état VI, `update_vi` sous `message_mutex`. Journal `[vi]` sous `--timing-log` (`src/platform_sdl.*`, `src/renderer_rt64.cpp`). ✅ Validé par l'utilisateur le 18/12/2026 (départs de course et menus). Rapports `notes/vi-race-transition-eu.md`, `notes/vi-runtime-eu.md`, `notes/vi-scale-fix-eu.md`.
13. **Statut AI et arrêt des threads** (fork N64ModernRuntime `tgo-fixes`) :
    - Commit 3befe19 : file AI simulée comme la console (2 tampons, bits FULL/BUSY ; événement AI au début de lecture d'un tampon, plus à chaque VI). Les 2 hooks AI du TOML et l'ancien code hôte (`tgo_ai_status`) sont retirés. Mesuré : 44 098 éch./s, 50,0 VI/s, file SDL ≤ 52 ms.
    - Commit 0bb5710 : à la fermeture, tous les threads du jeu sont réveillés, arrêtés et joints avant la libération de la RDRAM (garde 5 s ; 15/15 arrêts en code 0).
    - Diagnostic : hook sur l'assert du jeu (0x800093E0, `tgo_game_assert`), champs `sdlq=`/`ai=` sous `--timing-log`.
    - ✅ Son et fermeture validés par l'utilisateur le 19/12/2026. Rapport `notes/runtime-fixes-ai-threads.md`, diffs `notes/patches/n64modernruntime-ai-status.diff` et `-thread-join.diff`.

14. **Versions US et JP** (22/12/2026) : splat et ELF identiques aux trois ROMs (`decomp/versions/{us,jp}`), TOML et C généré avec 0 erreur, exe unique choisissant la région par SHA-1 (50 VI/s en EU, 60 en US/JP ; sauvegardes `tgo.eu`, `tgo.us`, `tgo.jp`), pack HD universel et incrémental (13 080 → 13 255 entrées après US et JP). Mesuré : 50,00 / 60,00 / 60,00 VI/s. ✅ Validé par l'utilisateur le 26/12/2026. Rapports `notes/splat-us-jp.md`, `notes/recomp-us-jp.md`, `notes/multi-region.md`, `notes/texture-pack-universal.md`.

### En cours
- 🔧 18/12/2026 : L3DEX2 fifo 2.06 + `line3D` dans le fork RT64 `tgo-fixes` (commit 67747c5, diff `notes/patches/rt64-l3dex2-line3d.diff`) : étincelles de collision visibles dans la démo (225/225 lignes dessinées, sortie code 0). Compteur `l3d=` sous `--timing-log`. À valider par l'utilisateur : collisions en course + piste pluvieuse (pluie non testée). Rapports `notes/l3dex2-usage-eu.md`, `notes/rt64-line3d-study.md`, `notes/rt64-line3d-impl.md`.
- 🔧 19/12/2026 : **Épaisseur des lignes L3DEX2** (fork RT64, commit d6e671e, diff `notes/patches/rt64-line-width.diff`) : formule lue dans le microcode, 1,5 + 0,5 × wd px sur l'axe mineur (wd = 1 → 2,0 px au lieu de 1,5), cohérente avec ares v148 (paraLLEl-RDP, installé dans `../tools/ares-v148/`, hors dépôt). Rapport `notes/rt64-line-width.md`.
- 🔧 19/12/2026 : **Haute résolution et MSAA** : fenêtre compatible DPI, réglages `graphics.json` et ligne de commande, MSAA x4 par défaut, suréchantillonnage (fork RT64, commit cec9e12, diff `notes/patches/rt64-window-scale-ssaa.diff`). Cadence pleine sur RTX 4080 dans toutes les configurations. Rapport `notes/graphics-settings.md`.
- 🔧 19/12/2026 : **Saut de la flèche des menus** : défaut du jeu d'origine (`func_8001F1DC` relance l'animation depuis la dernière ligne atteinte). Corrigé par un hook (0x8001F2AC, `tgo_menu_cursor_retarget` dans `src/platform_sdl.cpp`). Rapport `notes/menu-cursor-eu.md`. ✅ Validé par l'utilisateur le 19/12/2026.
- 🔧 19/12/2026 : **Ligne blanche en haut des menus 640x480** : en mode entrelacé, `VI::fbAddress()` de RT64 retranchait un pas VI (2 lignes) au lieu d'une ligne → image GPU jamais trouvée, affichage de la RDRAM en 640x480 (fin du tampon de profondeur visible en haut, menus hors haute résolution). Corrigé dans le fork RT64 (`src/hle/rt64_vi.cpp`), commit 49faf37, diff `notes/patches/rt64-vi-interlaced-address.diff`. Rapport `notes/menu-top-line-eu.md`. ✅ Validé par l'utilisateur le 19/12/2026.
- 🔧 19/12/2026 : **Transitions entre écrans** : le jeu fait glisser l'image (`hStart`, `func_800016BC`), effet ignoré par RT64, et change de mode vidéo pendant la sortie → deux premières images incomplètes de Car Select visibles (voiture seule, profondeur non effacée). Corrigé : glissement dans le fork RT64 (`src/hle/rt64_vi.cpp`, même diff que la ligne blanche) et image masquée jusqu'au début de l'entrée (hooks 0x800074D0 et 0x80001884, `tgo_transition_*`). Fork : commit 49faf37. Rapport `notes/screen-transition-eu.md`. ✅ Validé par l'utilisateur le 19/12/2026.
- 🔧 19/12/2026 : **Dernier texel des textures en clamp** : RT64 calculait une taille trop petite d'un texel (tuiles du jeu décalées d'un demi-texel) → halo du joueur carré, pastille coupée, marche dans la jauge. Corrigé dans le fork RT64 (`src/hle/rt64_state.cpp`, commit 4d867c2), diff `notes/patches/rt64-clamp-tile-size.diff`. Conforme à ares au départ de course. Rapport `notes/hud-seams-eu.md`. ✅ Validé par l'utilisateur le 19/12/2026.
- 🔧 19/12/2026 : **Trait fin à droite des chiffres et de la flèche de la jauge** : texture du jeu en répétition, le filtre mélangeait le bord opposé. Corrigé dans le fork RT64 (clamp des sprites dessinés sans profondeur, `rect.clampSpriteEdges`, commit cff8015), même diff et même rapport. ✅ Validé par l'utilisateur le 19/12/2026.
- 🔧 19/12/2026 : **Netteté des textures** : réglage `texture_detail` (`--texture-detail original|full`, `graphics.json`) → `textureLOD.scale` de RT64. `full` choisit les mipmaps selon la résolution de rendu. Défaut `full` (demande de l'utilisateur). Rapports `notes/graphics-settings.md`, `notes/hud-seams-eu.md`.
- 🔧 19/12/2026 : **Textures refaites par IA** : extraction automatique de tout le jeu (`tools/textures/extract_all.py`, 29 combinaisons piste/météo, voitures, menus), fabrication (`tools/textures/make_pack.py`, Real-ESRGAN dans `../tools/realesrgan-ncnn-vulkan/`, hors dépôt), chargement (`--texture-pack <dossier|.rtz>|off`, sinon `userdata/textures/`). Pack `build/textures-ia/` : 13 080 textures, cadence pleine mesurée sur six pistes. Voiture repeinte : le fork RT64 recolore les textures du pack à l'exécution (`rt64-recolor.json`, `src/render/rt64_texture_recolor.h`, commit 5ea3485, diff `notes/patches/rt64-texture-recolor.diff`). Rapport `notes/texture-pack-ai.md`. ✅ Validé par l'utilisateur le 19/12/2026.
- 🔧 20/12/2026 : **Trait sous la flèche du compteur** (signalé par l'utilisateur) : défaut du pack IA, pas du jeu. `make_pack.py` prolongeait la transparence avec le bord opposé de l'image, même pour un sprite qui ne se répète pas. Corrigé (`alpha_modes`), transparence recalculée sans relancer l'IA (chiffres, flèche, drapeaux, feuillages… ; les deux copies du pack sont à jour). Détail dans `notes/texture-pack-ai.md`.
- 🔧 19/12/2026 : **Écran large** : réglage `aspect` (défaut `expand` depuis le 20/12/2026 ; `--aspect original` pour le 4:3), `src/widescreen.cpp` + hooks `tgo_wide_*`. 1 et 2 joueurs : image, compteurs et particules jusqu'aux bords, IA au champ de vision d'origine ; 16:9 et 21:9, cadence inchangée. 3-4 joueurs et menus restent en 4:3. L'option « haute résolution » du jeu (course en 640x240, affichée écrasée) passe désormais par le mode normal. Rapport `notes/widescreen-eu.md`. ✅ Validé à 1 joueur par l'utilisateur le 20/12/2026, à 2 joueurs sur images le 21/12/2026 ; reste à jouer à deux (plusieurs manettes gérées depuis le 21/12/2026).
- 🔧 20/12/2026 : **Points dans le menu principal et démo en bande étroite** (signalés par l'utilisateur) : le premier venait du pack IA (`keep_solid`, `make_pack.py`), la seconde d'un mode vidéo 640x120 du jeu (hook 0x80006BE8, mode normal). Le damier qui dépasse sur les bords du menu est d'origine (identique dans ares). Notes `notes/texture-pack-ai.md` et `notes/widescreen-eu.md`.
- 🔧 20/12/2026 : **60 images/s** : images intermédiaires de RT64, réglage `framerate` (défaut 60 depuis l'essai de l'utilisateur : « pas mal » ; `original` = 25). Vitesse et son inchangés. `src/frame_interpolation.cpp` : suspension aux sauts de caméra, un identifiant par matrice (fork RT64, commit 083e3f3, diff `notes/patches/rt64-shared-transform-ids.diff`), cadence exacte du jeu transmise à RT64 (les pertes signalées venaient de sa détection automatique ; à revalider). Cadence exacte à 60, 120 et 240 en course : fork RT64, commit e5abb08, diff `notes/patches/rt64-frame-pacing.diff`. Sauts ressentis à 120 : images calées sur les rafraîchissements de l'écran et affichages en double corrigés (fork RT64, commit 7765c0e, diff `notes/patches/rt64-display-sync.diff` ; ✅ validé par l'utilisateur le 20/12/2026). Rapport `notes/60fps-eu.md`.
- 🔧 21/12/2026 : **Plusieurs manettes** : jusqu'à 4 manettes (joueurs dans l'ordre de branchement, vibration par joueur), les 4 ports toujours déclarés au jeu (il ne les interroge qu'au démarrage), clavier sur le joueur de son choix (`--keyboard-player`, F5 à F8). Manettes virtuelles de test (`TGO_TEST_PADS=<fichier>`) : Versus à 2, 3 et 4 joueurs, pause, vibrations, débranchement et rebranchement en course vérifiés automatiquement. Défaut trouvé au passage : à 3-4 joueurs, les côtés gardaient le texte de Track Select ; corrigé en activant l'effacement d'image prévu par le jeu (hook 0x80002498, `tgo_wide_frame_clear`). `src/platform_sdl.cpp`, `src/widescreen.cpp`, rapport `notes/multi-controller-eu.md`.
- 🔧 21/12/2026 : **Launcher** : fenêtre avant le jeu (`src/launcher.cpp`, ImGui de RT64 sur SDL_Renderer, police Segoe UI, sélecteurs de fichiers natifs). ROM (reconnue ou à choisir, vérifiée par SHA-1), mode fenêtre/plein écran (F11 en jeu), format, images/s, résolution, suréchantillonnage, MSAA, netteté, pack de textures (HD, d'origine ou autre dossier/.rtz), joueur au clavier, touches affichées selon la disposition du clavier. Tout est enregistré dans `graphics.json` (nouvelles clés `texture_pack`, `fullscreen`, `keyboard_player`, `launcher`, `rom`, `language`). 21/12/2026 : 9 langues au choix (`src/launcher_i18n.*`), changement immédiat ; captures vérifiées dans chaque langue. Vérifié automatiquement : Jouer au clavier, réglages enregistrés puis appliqués (ROM hors `baserom/` dans un dossier accentué, plein écran 3840x2160, 4:3, textures d'origine). Note `notes/launcher.md`.
- 🔧 21/12/2026 : **Pack HD fabriqué par l'exe** (demande de l'utilisateur : « comme un recomp, on laisse travailler le launcher ») : extraction en C++ (`src/texture_pack/extract.cpp`, le jeu se relance lui-même en fenêtres cachées avec `--extract-task`, entrées simulées et écritures en RDRAM comme l'ancien script) et assemblage en C++ (`src/texture_pack/make_pack.cpp`, sous-agent : pack identique au pixel près au Python, 8 à 10 s hors IA). Chaîne commune `src/texture_pack/build_pack.cpp` (bouton du launcher, `--make-texture-pack`). Extraction complète mesurée : 14 min 30, 48/48 tâches, 13 038 textures (≈ 99 % de la référence, comme le Python). Chaîne complète `--make-texture-pack` : 26 min sur RTX 4080 (extraction ~17 min, IA + assemblage ~9 min), pack de 13 002 textures, 124 Mo, chargé et affiché en jeu. Textures parasites de l'éclat du soleil (bruit chargé depuis une mémoire réutilisée, jusqu'à 839 par extraction) écartées à l'extraction. Notes `notes/launcher.md`, `notes/make-pack-cpp.md`.
- 🔧 21/12/2026 : **Release pour RecompLauncher** : exe fenêtré (plus de console au double-clic, sortie conservée depuis un terminal), `--game <ROM>` (le launcher s'ouvre aussi avec la ROM seule), données dans `RECOMPLAUNCHER_DATA` si présent, chemins Unicode (ROM et dossiers), fichiers temporaires de l'extraction et de l'IA rangés dans `userdata` (plus dans %TEMP%). Script `tools/release/package.py`, `tools/release/recomplauncher.json` (contrôle de la ROM par code NRCP/RC). Zip 0.1.0 testé dans un dossier vierge en mode RecompLauncher. Licence du projet : **GPL-3.0** (choix de l'utilisateur le 21/12/2026, imposée par N64ModernRuntime ; texte dans `LICENSE`). Dépôt et forks publiés le 21/12/2026. Licences vérifiées le 21/12/2026 : `dxil.dll` sous licence Microsoft redistribuable (texte du zip officiel DXC), poids Real-ESRGAN sans licence propre, livrés sur décision de l'utilisateur. Reste : release GitHub et soumission ; le zip 0.1.0 du 21/12/2026 précède les langues, les commandes et le menu en jeu : à refaire avant publication. Note `notes/release.md`.
- Tests utilisateur : voir la section « Tests en jeu ».

- 🔧 21/12/2026 : **Commandes configurables et menu en jeu** : `src/input_bindings.*` (deux touches et deux entrées de manette par commande N64, scancodes donc AZERTY par position, `controls` dans `graphics.json`), `src/settings_ui.*` (réglages ImGui communs au launcher et au menu), `src/game_menu.*` (ImGui D3D12/Vulkan dans les render hooks de RT64, comme l'inspecteur de RT64). Pause : fork N64ModernRuntime, `ultramodern::set_vi_paused` (plus de VI envoyés au jeu ; non commité, diff `notes/patches/n64modernruntime-vi-pause.diff`) + son SDL suspendu (plus d'événement AI) + vibrations coupées ; entrées bloquées jusqu'au relâchement après le menu. Volume (`volume`, 0-100). Vérifié par manettes virtuelles : ouverture/fermeture, pause, reprise, enregistrement. ✅ Validé par l'utilisateur le 21/12/2026. Note `notes/game-menu.md`.

- 🔧 21/12/2026 : **Latence d'entrée** : réglage `latency` (`graphics.json`, `--latency normal|reduced|minimal`, launcher et menu en jeu, 9 langues), défaut `reduced` = PresentEarly de RT64 + réserve d'interpolation ramenée de ½ image du jeu à 1 image intermédiaire (cause principale : notre cadencement e5abb08 gardait une image de retard) ; `minimal` = réserve nulle. Gains mesurés (médianes, 40 appuis) : menus −19 ms, course −14 ms en cadence d'origine, −13 à −16 ms à 60 i/s, −17 ms à 240 i/s. Sans gain : `presentWait` désactivé, plein écran. Fork RT64 commit c04a58d (diff `notes/patches/rt64-low-latency.diff`). Mesure : `TGO_LATENCY_LOG`, `src/latency_probe.*`, `tools/latency/`. 22/12/2026 : 3-4 joueurs, Vulkan et écran 60 Hz mesurés (jusqu'à `present()`) : réglage efficace partout, 60 i/s tenues. Rapport `notes/input-latency.md`. ✅ Validé par l'utilisateur le 21/12/2026.

- 🔧 21/12/2026 : **Particules à 60 i/s** : fumée, poussière, neige et halos des feux (rectangles placés par le CPU, sans matrice) reconnus d'une image à l'autre, position précédente transmise par `gEXSetRectPrevious` (nouvelle commande, fork RT64 commit 3dd59ec, diff `notes/patches/rt64-rect-previous.diff`) ; étincelles L3DEX2 par `gEXSetVertexSegment`. Part interpolée : étincelles 93-97 %, neige 88-93 %, halos 85-95 %, fumée 45-85 %. Pluie : gouttes sans identité (tirées au hasard à chaque image), donc non appariées ; elles glissent vers leur place pendant les images intermédiaires (vitesse = traînée / 3, `tgo_interpolation_line`, validé le 21/12/2026). `src/frame_interpolation.*`, `src/widescreen.cpp`, 8 hooks du TOML. Diagnostic `TGO_PARTICLE_LOG=1`, `TGO_PARTICLE_INTERP=0`. Rapport `notes/particles-interpolation.md`. ✅ Validé par l'utilisateur le 21/12/2026.

### À faire plus tard
- **Correctifs connus**
  - (corrigé le 21/12/2026, non commité) thread du jeu qui boucle sans appeler libultra : suspendu après 5 s, RDRAM libérée, sortie code 0 (`notes/runtime-fixes-ai-threads.md`, section C). Reste non testé : blocage du thread de démarrage lui-même.
- **Décompilation / symboles**
  - 🔧 21/12/2026 : **Noms de la décompilation** : voir `notes/decomp-names-eu.md` ; ROM identique, N64Recomp 0 erreur, exe reconstruit. 40 des 44 hooks du TOML portent les nouveaux noms de fonctions (`func =`).
  - (fait le 21/12/2026, `notes/decomp-names-eu.md`) noms libultra confirmés, `ldexp` corrigé en `modf`, données libultra nommées (dont `osViModeTable`), 26 fonctions du jeu nommées ; frontières displayobj et list confirmées.
  - (fait le 21/12/2026, `notes/decomp-names-eu.md`) frontière `game` = 0x80011C40 (tranchée) ; aucune frontière de plus entre shop et vehicle ; les 492 fonctions du jeu sont nommées (458 par 7 sous-agents, TSV dans `notes/names/` ; 183 haute, 275 moyenne, aucune faible depuis le 22/12/2026) ; ressources identifiées par traçage de `res_load` (hook `TGO_RES_LOG=1`) : types 0 = voitures, 1 = communes, 2 = décor, 3 = pistes.
  - (fait le 22/12/2026, `notes/decomp-names-eu.md` §8) numéros de pistes reliés aux noms affichés (0/5 Frigid Peaks, 1/6/11 Fertile Canyon, 2/7 Swampy Depot, 3/8 Down Town, 4/9 Sandy Beaches, 10 Space Truckin') ; les voitures n'ont pas de nom dans le jeu (modèles décrits).
  - Décompilation en C : abandonnée le 22/12/2026 (choix de l'utilisateur, non nécessaire au jeu PC).
- **Améliorations** (après validation du jeu de base ; RT64 = `external/RT64`, doc `README.md` et `TEXTURE-PACKS.md`)
  - **Packs de textures HD** : chargement d'un pack RT64 (dossier ou `.rtz` : PNG/DDS + `rt64.json`, hash XXH3 RT64 ou noms Rice) depuis `src/` ; accès au mode développeur RT64 pour extraire/identifier les textures ; test avec un pack (existant au format Rice ou créé).
  - **Écran large / ultrawide** : fait, activé par défaut ; voir « En cours ».
  - **60 FPS et plus (interpolation)** : fait, activé par défaut, particules comprises (pluie : glissement des gouttes, validé), voir « En cours ».
  - **Réduction de la latence d'entrée** : faite, voir « En cours ».
  - **Petit launcher** : fait, voir « En cours ».
  - Configuration des contrôles et menu en jeu : faits, voir « En cours ».
- **Publication** : dépôt et forks publiés le 21/12/2026 (`.gitmodules` pointe vers les forks, branche `tgo-fixes`). Zip 1.0.0 construit et testé le 26/12/2026 (trois ROMs, dossier neuf) ; restent la release GitHub (avec accord) et la soumission à RecompLauncher (`notes/release.md`). Partage avec les amis : par cette release (exe avec launcher intégré). Abandonnés le 22/12/2026 (choix de l'utilisateur) : PR en amont, mesure à 144 Hz.
