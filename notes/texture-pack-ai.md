# Textures refaites par IA

But (demande de l'utilisateur, 19/12/2026) : remplacer les textures du jeu par des versions agrandies par IA, fabriquées
chez chacun à partir de sa propre ROM.

## Chaîne
1. `tgo_eu.exe --dump-textures <dossier>` : RT64 enregistre chaque texture rencontrée (PNG, TMEM, paramètres de tuile).
2. `tools/textures/make_pack.py <dossier> <pack> [--upscaler <exe>]` : agrandit x4 et écrit `rt64.json`. Sans
   `--upscaler`, filtre Lanczos. Bords prolongés selon le mode de la tuile (répétition, miroir, clamp), couleur gardée
   sous les pixels d'alpha nul (le jeu l'affiche parfois : cadre du panneau START), alpha en Lanczos, textures de moins de 8 pixels en Lanczos.
3. `tgo_eu.exe --texture-pack <dossier|.rtz>|off`. Sans option : `userdata/textures/` ou `userdata/textures.rtz`.

Aucune modification du fork RT64 : `State::dumpingTexturesDirectory` et `TextureCache::loadReplacementDirectory`.

## Essais (19/12/2026, Frigid Peaks)
- Extraction sur un lancement : 9 621 images, dont 8 469 bandes 320x12 et 320x6 de l'intro Snowblind (générées à chaque
  image, écartées) et 1 152 textures, niveaux de mipmaps compris (chaque niveau a sa propre empreinte).
- Pack teinté : ciel, montagnes, route, voiture et affichage remplacés ; certains sapins et la pastille de rapport ne
  changent pas nettement de teinte, à vérifier.
- Pack Lanczos chargé en course, sortie en code 0.
- Luminosité du panneau START : animation du jeu (57 à 101 sans pack). Séries de 10 images avec et sans pack : 9 valeurs
  identiques sur 10, la dixième (32) étant attribuée à une autre phase du clignotement.

## Outil d'agrandissement
Real-ESRGAN ncnn/Vulkan v0.2.5.0, `realesrgan-ncnn-vulkan-20220424-windows.zip` (45 474 481 octets, SHA-256
`abc02804e17982a3be33675e4d471e91ea374e65b70167abc09e31acb412802d`), dépôt officiel
https://github.com/xinntao/Real-ESRGAN (BSD-3-Clause). Téléchargé le 19/12/2026 avec l'accord de l'utilisateur dans
`../tools/realesrgan-ncnn-vulkan/` (hors dépôt). Modèle `realesrgan-x4plus`. Licence des modèles à vérifier avant de les
redistribuer.

## Essai par IA (19/12/2026)
Défauts du premier pack et corrections dans `make_pack.py` :
- Niveaux de mipmaps agrandis séparément, donc motifs différents : chaque niveau est relié par son contenu au niveau
  supérieur (écart moyen < 8) puis réduit depuis celui-ci (646 textures).
- Billes du plan devenues carrées : pas d'IA sous 1024 pixels (32x32).
- Raccords des menus : bords complétés par la tuile voisine, reconnue par ses bords (paires réciproques et sans
  ambiguïté, 197). Atténués, encore visibles par endroits sur les panneaux gris.
- Route sans grain : mélange 65 % IA, 35 % Lanczos (`--strength`), remplacé dans la deuxième version.

### Deuxième version (même jour)
- Fidélité (`--fidelity`, 1 par défaut) : l'image agrandie est corrigée pour redonner la texture d'origine quand on la
  réduit ; chaque pixel reste entre le minimum et le maximum de son voisinage 3x3 d'origine (sinon liseré pointillé autour
  des feux). Rend le grain de la route et les teintes d'origine des panneaux.
- IA moyennée sur 8 orientations (option `-x` de l'outil ; `--fast` pour une seule passe) : quadrillage de la falaise
  presque effacé. Part de l'IA portée à 85 % (`--strength`).
- Coupures restantes dans les menus (« Season ») : présentes aussi sans pack. Les morceaux sont des tuiles CI4 de 16
  couleurs, sans doute avec une palette chacune ; assemblage non tenté.
- Flou avant l'IA (0,5 et 0,8 pixel) : sans effet sur la falaise, abîme le panneau START. Non retenu.

Pack : `build/textures-ia/` (1 152 textures dont 373 par IA), fabriqué en 95 s sur RTX 4080. Mesuré en roulant environ
20 s, lancements séparés (fenêtre 1920x1080) : 25,0 display lists/s avec et sans pack, VI/s minimum 49,9 avec et 50,0 sans.
Images fixes prises pendant la conduite ; scintillement non évalué. Le pack ne contient que les textures vues entre
l'intro et le départ : le reste de la piste reste d'origine.

## Tout le jeu (19/12/2026)
`py tools/textures/extract_all.py <dump>` lance le jeu plusieurs fois en parallèle et visite tout sans intervention.
Il écrit dans la mémoire du jeu lancé (ni la ROM ni l'exécutable ne changent) :
- Table des courses : `D_80055194` = 6 saisons {pointeur, nombre}, 8 courses de 28 octets. Octet 0 : modèles adverses
  (nombre), 8 : piste (0-11), 9 : musique (supposé), 10 : moment/ambiance, 11 : météo, 12 : miroir, flottant 0x14 : brouillard
  (supposé). 29 combinaisons distinctes.
- Démo automatique (`func_8001A754`, après 300 unités d'inactivité dans `D_800E9EAC`) : table `D_80054D84`, 3 entrées
  {saison, course, voiture, durée}. En la modifiant, la démo roule seule sur n'importe quelle piste, avec 12 voitures de
  6 modèles ; l'outil l'arrête au début du tour 2.
- Fin de course : compteur de tours `D_800F5934` porté à `D_80118E20` ; fin de saison : résultats `D_80102A69`.
- Visités : 29 combinaisons, 15 voitures, menus, son, manette, aperçus de Track Select, affichage du joueur sur les 12
  pistes, pause, arrivée, boutique, victoire de saison, fin du jeu, générique.

Pack : 13 080 textures (3 164 par IA, 8 943 niveaux réduits, 987 raccords), 6 min sur RTX 4080, 125 Mo sur disque.
Le calcul des raccords et des niveaux a été accéléré dans `make_pack.py` (résultat identique sur l'ancienne extraction).

Contrôles, sur six pistes :
- Courses rejouées avec d'autres voitures que lors de l'extraction : 1 texture absente du pack sur environ 9 000 vues (ajoutée depuis).
- Avec le pack, un lancement à la fois : 50,0 VI/s et 25 display lists/s en moyenne (minimum 49,9 et 24,4).
- Images comparées avec et sans pack : aucune texture fausse ni manquante remarquée. Scintillement en mouvement non évalué.

Limites :
- Écran partagé (2 à 4 joueurs) et codes de triche non visités.

- Extraction seule par `extract_all.py` : environ 15 min avec 6 instances, 99 % des textures du pack (le reste vient des essais
  précédents : les adversaires et caméras varient d'un lancement à l'autre).

## Voitures repeintes (19/12/2026)
Le jeu recalcule les palettes pour la couleur choisie, donc de nouvelles empreintes : aucun pack ne peut toutes les contenir.
Le fork RT64 recolore donc les textures du pack pendant le jeu.
- Pack : `rt64-recolor.json`, écrit par `make_pack.py`, associe l'empreinte des pixels sans palette (FNV-1a) à une texture de
  référence (3 197 dessins). `make_pack.py` a besoin des `.tmem`, que `extract_all.py` garde maintenant.
- Moteur (`rt64_texture_recolor.h`, `TextureCache::recolorReplacement`) : texture à palette absente du pack → chaque pixel agrandi
  mélange les 9 pixels d'origine voisins (nouvelles couleurs), pondérés par leur ressemblance à la référence ; le détail
  restant est ajouté en luminosité. Référence : la version dont les couleurs sont les plus distinctes.
- Vaut pour toute texture à palette connue, pas seulement les voitures.

Contrôles :
- 929 textures de 10 couleurs testées : toutes ont une référence dans le pack.
- Prototype Python, 155 textures : contours proches d'un passage direct par l'IA à l'oeil. L'écart moyen (1,03 sur 255) n'est
  pas meilleur que celui d'un simple agrandissement (0,80) : cette mesure ne départage pas les méthodes. Le C++ utilise une
  pondération approchée, jugée sur les images du jeu seulement.
- En jeu, une voiture (Car Select puis course, couleur rouge) : logo, feux et ligne du coffre nets, en escalier sans recoloration.
- Cadence identique avec et sans : 16-17 display lists/s pendant le choix de couleur dans les deux cas, 25 ensuite.
- Non testés : les autres voitures repeintes en course, un PC moins puissant, le mode multijoueur.

## À faire
- Avis de l'utilisateur en jeu.
- PNG → DDS BC7 (mémoire, temps de chargement), puis `.rtz`.
- Version à partager : intégrer l'extraction et la fabrication au lancement (aujourd'hui : Python, Pillow et numpy).

## Trait pâle au bord des sprites (corrigé le 20/12/2026)
- Symptôme : trait fin sous la flèche du compteur quand elle tourne. Absent avec `--texture-pack off`, présent en 4:3 et en 16:9.
- Cause : la flèche (`830eb8319bad32a2`, 16x16) est déclarée en répétition. Avant l'agrandissement Lanczos, `pad` prolongeait
  donc sa transparence avec le bord opposé : la base de la flèche débordait du côté de la pointe.
- Correction : `alpha_modes` dans `tools/textures/make_pack.py`. Pour la transparence seulement, la répétition est remplacée
  par un prolongement du bord si un seul des deux bords opposés est vide, ou si leur écart dépasse 1,8 fois le plus grand
  écart entre rangées voisines (flèche 1,91 ; textures d'eau 1,0 à 1,78, laissées en répétition).
- Pack existant : seule la transparence a été recalculée, avec les mêmes fonctions (couleurs de l'IA intactes). 37 textures
  touchées et leurs niveaux de mipmap. Avant correction, le recalcul redonnait le pack actuel à l'identique.
- Vérifié sur deux pistes (0 et 9) : plus de trait, rien d'autre de changé à l'oeil. Un pack entièrement refabriqué avec
  l'outil corrigé n'a pas été testé.

## Points alignés en colonnes dans le menu principal (corrigé le 20/12/2026)
- Symptôme : petits points gris régulièrement espacés sur le fond du menu. Absents sans le pack.
- Cause : les niveaux de mipmap sont tirés de la grande texture agrandie. Pour une tuile de texte vide à ce niveau, il
  restait quelques pixels opaques.
- Correction : `keep_solid` dans `make_pack.py`. Là où l'original est entièrement transparent (ou opaque), voisins compris,
  le pack l'est aussi. Transparence recalculée sur le pack existant : 1 945 textures touchées, dont 300 nettement (écart
  supérieur à 25 sur 255), toutes des niveaux de mipmap.
- Vérifié : menu, démo, pistes 0 et 14. Les deux copies du pack sont à jour.
- Damier qui dépasse du fond sur les bords du menu : d'origine, identique dans ares v148.
