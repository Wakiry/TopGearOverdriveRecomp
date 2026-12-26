# Launcher (21/12/2026)

## Comportement
- `tgo_eu.exe` lancé sans argument (double-clic) : launcher si `"launcher": true` dans `userdata/graphics.json` (défaut),
  ou si Maj est enfoncée au lancement. Toujours affiché si aucune ROM n'est trouvée. `--launcher` le force,
  `--no-launcher` l'empêche. Les scripts de test passent des arguments : pas de launcher.
- Jouer (bouton, Entrée, Start de la manette) : enregistre `graphics.json`, ferme la fenêtre (ImGui détruit, `SDL_Quit`),
  puis démarrage normal. Quitter (bouton, Échap, fermeture de la fenêtre) : sortie code 0 sans rien enregistrer.
- Les options de la ligne de commande restent prioritaires sur le fichier.

## graphics.json (clés ajoutées)
| Clé | Valeurs | Rôle |
|---|---|---|
| `texture_pack` | `auto`, `off`, chemin (UTF-8) | `auto` = `userdata/textures/` ou `userdata/textures.rtz` |
| `fullscreen` | bool | plein écran bureau ; F11 bascule en jeu |
| `keyboard_player` | 1-4 | joueur commandé par le clavier |
| `launcher` | bool | afficher le launcher au démarrage |
| `rom` | chemin (UTF-8) ou vide | vide = recherche dans `baserom/` |
| `language` | `fr`, `en`, `de`, `es`, `it`, `pt-BR`, `nl`, `pl`, `ru` ou vide | vide = langue de Windows (anglais si absente) |
| `volume` | 0 à 100 | volume général |
| `controls` | objet `keyboard` / `controller` | commandes, voir `notes/game-menu.md` |

## Technique
- `src/launcher.cpp` : SDL_Window + SDL_Renderer, ImGui de RT64 (coeur dans la cible `rt64`, plateforme
  `src/imgui/imgui_impl_sdl2_custom.cpp`, rendu `contrib/imgui/backends/imgui_impl_sdlrenderer2.cpp` ajouté à `tgo_host`).
  Ne pas ajouter `imgui_impl_sdl2.cpp` standard (symboles en double).
- Sélecteurs de fichiers : nativefiledialog-extended, déjà lié par RT64.
- Police `C:\Windows\Fonts\segoeui.ttf` (accents) ; police ImGui par défaut sinon.
- Écrans mis à l'échelle (150 %) : ImGui en points, `SDL_RenderSetScale` au rendu.
- Entrée/Échap/Start traités dans la boucle d'événements SDL : `ImGui::IsKeyPressed(ImGuiKey_Enter)` ne voyait pas la
  touche (prise par la navigation clavier d'ImGui).
- clang-cl : `SDL_endian.h` (SDL 2.26) redéfinit `_m_prefetch` → `/FIintrin.h` sur `launcher.cpp` et
  `imgui_impl_sdlrenderer2.cpp` (CMakeLists.txt).
- Touches : lues par position (scancodes) dans `platform_sdl.cpp` ; le launcher affiche leur nom selon la disposition
  (AZERTY : W = Z, Q = L).
- Désactivé si `TGO_WITH_RT64` est OFF.

## Vérifications
- Jouer au clavier → `graphics.json` écrit, jeu démarré (RT64 D3D12, fenêtre 1920x1080, rendu x5, MSAA x4).
- Réglages non standard relus et appliqués : ROM dans `scratchpad/rôm test/` (UTF-8 correct dans le fichier),
  plein écran 3840x2160, 4:3, 320x240, textures d'origine, joueur 2 au clavier.
- Non vérifié automatiquement : clics souris (messages postés ignorés par SDL), sélecteurs de fichiers, manette, Maj.

## Pack HD fabriqué par le launcher (21/12/2026)
**Depuis le 25/12/2026, le pack est commun aux trois régions et complété au lieu d'être remplacé : voir
`notes/texture-pack-universal.md` (il prévaut sur les points 1 à 3 ci-dessous).**
- Bouton « Créer le pack HD… » (ou « Refaire… ») dans la section Textures, actif si une ROM est reconnue. Fenêtre de
  confirmation (durée, PC sollicité, outil d'IA absent, pack actuel remplacé), puis barre de progression, temps écoulé
  et « Arrêter ». Jouer est bloqué pendant la fabrication ; fermer le launcher l'arrête.
- Chaîne (`src/texture_pack/build_pack.cpp`, aussi `tgo_eu.exe --make-texture-pack`) :
  1. extraction dans `userdata/textures-extraites/` (sautée si `complete.txt` existe) : `extract_all` relance
     `tgo_eu.exe --extract-task <tâche> --hidden` (2 à 6 en parallèle selon le processeur, sans son, priorité basse,
     journal `parts/<tâche>/log.txt`, 8 min max, 2 essais par tâche ; `userdata` temporaire effacé : il contient une copie
     de la ROM) ; 70 % de la barre ;
  2. `make_pack` dans `userdata/textures.nouveau` (Real-ESRGAN de `realesrgan/` à côté de l'exe, sinon Lanczos seul) ;
  3. remplacement de `userdata/textures`.
- Pilotage d'une tâche (`extract.cpp`) : thread du jeu, entrées du joueur 1 ajoutées par `platform::set_scripted_input`,
  arrêt par `platform::request_quit`, code de sortie 0/3. Mêmes adresses et étapes que `tools/textures/extract_all.py`.
- Fenêtre cachée (`SDL_WINDOW_HIDDEN`) : textures toujours extraites (menus : 809 contre 786 en fenêtre réduite, écarts
  = variations d'un lancement à l'autre).
- Extraction complète : 14 min 30, 48/48 tâches, 13 038 textures ; par rapport à `build/textures-extraites/` (13 080,
  dont des essais plus anciens) : 210 absentes, 168 nouvelles (dont 85 bandes d'intro ignorées).
- Non vérifié automatiquement : le bouton et sa fenêtre (clics souris impossibles à simuler : ImGui lit la position réelle
  du curseur).
- Chaîne complète (`--make-texture-pack`, userdata d'essai) : 26 min (extraction ~17 min avec 6 instances cachées,
  IA + assemblage ~9 min). Premier essai : 13 841 textures, 219 Mo, dont 839 parasites.
- Parasites : emplacement de l'éclat du soleil (64x64, I8, clamp, shift 13, uls 0) chargé depuis une mémoire déjà
  réutilisée → bruit gris différent à chaque image (aussi 51 en fenêtre réduite, 5 vraies textures de ce format dans la
  référence, dont l'éclat `ca2ccb31f1a6b045`). Écartés à la réunion des textures (`transient_texture`, extract.cpp),
  sauf l'éclat. Après filtrage : 13 002 textures, 124 Mo (référence : 13 082, 124 Mo), pack chargé, logo Snowblind et
  démo en HD vérifiés à l'image.

## Langues (21/12/2026)
- `src/launcher_i18n.cpp` : table de 95 textes x 9 langues, clé = texte français ; `tr()` / `trf()` (`{0}`, `{1}`) ; un texte absent s'affiche en français avec un message `texte non traduit` dans la console.
- Liste des langues en haut à droite (noms dans leur propre langue) : changement immédiat, enregistré même si l'on quitte ; « Réglages par défaut » garde la langue.
- Identifiants ImGui stables (`###pack_popup`, `###keys`, `###show_launcher`, combos sur la clé française) : changer de langue ne referme ni la fenêtre du pack ni l'arbre des touches.
- Colonne des libellés calculée sur le plus long libellé traduit (Kantenglättung (MSAA), Сглаживание (MSAA)).
- Étapes et résultat du pack HD transmis sous forme structurée (`BuildStep`, `BuildPackResult::Outcome`) et traduits à l'affichage ; `--make-texture-pack` en console reste en français.
- Vérifié : captures des 9 langues (`PrintWindow`, données dans un dossier temporaire), aucun texte manquant, glyphes cyrilliques et polonais présents dans Segoe UI.
- Pour ajouter une langue : une colonne dans chaque ligne de la table, une entrée dans `Lang`, `kInfo` et `system_language()`. Les langues asiatiques demanderont une autre police (Segoe UI n'a pas les CJK).

## Commandes et son (21/12/2026)
- Section Contrôles : tableau « Commandes » (repliable) commun avec le menu en jeu (`src/settings_ui.*`) ; section Son : volume.
- Les manettes sont ouvertes par le launcher pour la saisie des boutons.
- Détail : `notes/game-menu.md`.
