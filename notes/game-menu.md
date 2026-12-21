# Commandes configurables et menu en jeu (21/12/2026)

## Commandes (`src/input_bindings.*`)
- 18 commandes N64 (stick 4 directions, A, B, Z, Start, L, R, C 4 directions, croix 4 directions), chacune avec 2 touches du clavier et 2 entrées de manette (bouton, ou axe dans un sens).
- Clavier lu par scancode SDL : la touche physique compte, le nom affiché suit la disposition (AZERTY : la touche Z par défaut s'affiche « W »).
- Stick : une touche ou un bouton donne la valeur maximale, un axe donne sa valeur réelle (zone morte 0,15). Axe utilisé comme bouton : enfoncé au-delà de 0,5.
- Valeurs par défaut identiques aux anciennes commandes fixes (`default_bindings()`).
- Réservés : Échap, F5 à F8, F11, Suppr/Retour arrière (effacer) ; Back et Guide de la manette (menu).
- Une entrée attribuée à une commande est retirée des autres commandes du même appareil.
- `graphics.json` :
  ```json
  "controls": { "keyboard": { "a": ["key:X"], ... }, "controller": { "b": ["button:b", "button:x"], "z": ["axis:+lefttrigger"], ... } }
  ```
  Noms SDL (`SDL_GetScancodeName`, `SDL_GameControllerGetStringForButton/Axis`). Commande absente : valeur par défaut ; liste vide : aucune entrée.
- `volume` : 0 à 100, appliqué aux échantillons envoyés à SDL.

## Interface commune (`src/settings_ui.*`)
- Listes de réglages, style, police et tableau des commandes, partagés par le launcher et le menu en jeu.
- Saisie : clic sur une case, puis touche (clavier) ou bouton/stick poussé à fond (manette). Échap ou Back annule, Suppr efface. Les événements passent d'abord par `feed_capture`, qui les garde pour lui pendant la saisie.

## Menu en jeu (`src/game_menu.*`)
- Échap ou Back/Guide (pas pendant l'extraction des textures). Onglets Graphismes, Son, Contrôles ; langue ; Reprendre ; Quitter le jeu (confirmation).
- Dessin : ImGui dans les render hooks de RT64 (`RT64::SetRenderHooks`), après l'image du jeu, avec le backend D3D12 ou Vulkan initialisé comme l'inspecteur de RT64 (`src/gui/rt64_inspector.cpp`). Contexte ImGui propre, créé à la première ouverture, détruit par le hook de fin.
- Fils d'exécution : événements SDL depuis le thread principal (`update_gfx`), dessin sur le thread de présentation de RT64 ; tout sous un même mutex.
- Pause :
  - fork N64ModernRuntime, `ultramodern::set_vi_paused` : le thread VI continue d'afficher mais n'envoie plus de VI au jeu, qui attend ;
  - son SDL suspendu : la file ne se vide plus, donc plus d'événement AI ;
  - vibrations coupées ;
  - après la fermeture, les entrées restent bloquées jusqu'au relâchement de tout (l'appui qui ferme le menu n'arrive pas au jeu).
- Réglages appliqués en direct : `apply_graphics` (`src/main.cpp`, même chemin qu'au démarrage), plein écran par le thread principal, volume, commandes, joueur au clavier. Le renderer refait sa configuration si seul le multiple de résolution ou la netteté change (`renderer_rt64.cpp`, `update_config`).
- Enregistrement à la fermeture : seuls les réglages du menu sont écrits ; ROM, pack de textures et option du launcher restent ceux du fichier.

## Vérifications
- Compilation sans avertissement dans nos sources.
- Manette virtuelle (`TGO_TEST_PADS`, bouton `back`) : « Pause (menu) », « Menu : reglages enregistres », « Reprise » dans le journal ; `graphics.json` écrit avec `volume` et `controls`.
- Pas de capture à l'écran : la copie d'écran prenait la fenêtre au premier plan (l'utilisateur jouait à un autre jeu). Captures supprimées. Affichage du menu à vérifier par l'utilisateur.

## Limites connues
- Les minuteries libultra (`osSetTimer`) continuent pendant la pause ; le jeu ne s'en sert pas pour son pas de temps (calculé sur les VI).
- Changer de pack de textures demande toujours de relancer le jeu (launcher).
