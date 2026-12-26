# Pack HD commun aux trois régions (25/12/2026)

Un seul pack (`userdata/textures/`) sert à l'EU, aux US et au JP. Relancer la fabrication avec une autre ROM ajoute les textures
qui manquent ; seules celles-là passent à Real-ESRGAN. Build : 0 erreur, aucun avertissement désactivé.

## Fonctionnement
- **Extraction** (`extract.cpp`), avec toute ROM reconnue (`.z64`, `.n64`, `.v64`, convertie par `normalize_to_z64`) :
  - chemins rendus absolus (les instances démarrent dans le dossier de l'exe : un chemin de ROM relatif échouait) ;
  - tâche lancée sous la forme `--extract-task tgo.us:demo5` : l'instance refuse de jouer (code 2) si sa ROM est d'une autre région ;
  - tâches dans `parts/<région>/<tâche>/`, marquées `termine.txt` : une extraction arrêtée reprend où elle en était ;
  - rien n'est ajouté à `textures-extraites/` avant la fin des 48 tâches ; un fichier déjà présent n'est jamais remplacé ;
  - `region-<id>.txt` : liste des textures vues dans la région. Un ancien `complete.txt` sans liste vaut extraction EU.
- **Assemblage** (`make_pack.cpp`, option `merge`) :
  - `rt64.json` du pack existant fait foi : entrées et images gardées telles quelles ; entrée dont l'image manque : refaite ;
  - images fabriquées dans un dossier provisoire, puis déplacées ; `rt64.json` et `rt64-recolor.json` écrits à côté puis renommés.
    Arrêt avant ce moment : pack intact. Arrêt brutal pendant : images sans entrée, ignorées par le jeu et refaites ensuite ;
  - niveau réduit nouveau dont le grand niveau est déjà dans le pack : couleurs lues dans le pack, pas d'IA ;
  - `rt64-recolor.json` : références existantes gardées, nouvelles ajoutées ;
  - pack illisible ou d'une autre version d'empreintes : erreur claire, rien n'est effacé.
- **Chaîne** (`build_pack.cpp`) : extraction de la région si elle manque, puis assemblage de chaque région extraite (EU, US, JP).
- **Résultat déterministe** :
  - une même empreinte peut avoir plusieurs modes de répétition (113 cas relevés en US, extraction en cours) : la première tâche dans
    l'ordre fixe l'emporte, pas la première arrivée ; ensuite, ce qui est déjà extrait ou déjà dans le pack l'emporte ;
  - raccords et mipmaps sont analysés région par région (sinon deux tuiles EU et US presque identiques se gênent).
  - Limite : les textures vues varient un peu d'une extraction à l'autre (parties jouées en temps réel), comme avant.
- **Launcher** : « Compléter le pack HD… », texte de confirmation, « Pack HD complété… », « contient déjà toutes les textures… » en
  9 langues. Corrigé au passage : les deux puces de la confirmation étaient coupées à droite.
- `tgo_make_pack` : options `--merge` et `--region tgo.us`.
- Aussi corrigé : `--dump-textures` et `--extract-all` acceptent les dossiers à caractères hors de la page de code Windows.

## Mesures (RTX 4080, `RECOMPLAUNCHER_DATA=build/multi-test/pack`)
Départ : copie du pack EU de `build/bin/userdata/textures`, sans extraction.

| | US (ROM `.v64`) | JP (ROM `.n64`) |
|---|---|---|
| Textures de la région (hors bandes d'intro) | 12 968 | 13 020 |
| Déjà dans le pack | 12 845 | 12 968 |
| Nouvelles | 123 | 52 |
| Passées à l'IA | 22 | 4 |
| Entrées du pack | 13 080 → 13 203 | 13 203 → 13 255 |
| Entrées perdues ou modifiées, PNG existants changés | 0 | 0 |
| Durée | 15 min 37 | 14 min 53, plus 2 min 40 avant l'arrêt forcé (5 tâches reprises) |

- Pack final : 13 255 textures, 102 572 297 octets ; 3 197 → 3 207 références de recoloration, 0 perdue.
- Nouveautés reconnues : « MPH » (US), « Km/H » (JP), tuiles de Track Select (US), morceaux de carrosserie (JP), et de petites images
  peu lisibles non identifiées. Logos et écran titre : déjà couverts par le pack EU.
- Relance sur une région déjà faite : 3 s, aucun fichier du pack modifié.

## Vérifications
- 600 textures retirées au hasard du pack de référence puis complétées : 13 080 images identiques au pixel près, `rt64.json` identique
  à l'octet près. `--merge` vers un dossier vide = fabrication normale (sans IA).
- Annulation pendant l'IA (`--cancel-after`) : aucun fichier provisoire laissé, 0 entrée ajoutée.
- Arrêt forcé de la chaîne JP pendant l'extraction : pack identique, puis reprise à 5/48.
- Ancienne extraction (`complete.txt`) avec la ROM EU : reconnue, 0 nouvelle, pack intact.
- Launcher au clavier : confirmation (fr ; de et ru avant la correction des puces), départ, fermeture pendant l'extraction (plus aucune
  instance, pack intact), messages « déjà complet » (en) et « complété » (pl).
- En jeu avec le pack (US et JP, un à la fois, sortie code 0, 60 VI/s) : logos, menu, Car Select, Track Select, course. Aucun défaut vu.
  Le filet gris en haut à gauche de Track Select en US existe aussi avec `--texture-pack off`.

## Non vérifié
- Bouton « Arrêter » cliqué à la souris (même signal d'annulation que la fermeture du launcher, essayée).
- Pack supprimé puis refait d'un coup à partir de plusieurs régions extraites, avec l'IA.
- Course entière, 2 à 4 joueurs et autres pistes avec ce pack en US et JP. Les autres langues n'ont pas été vues à l'écran.
- `tools/textures/*.py` (anciens scripts) : EU seulement, ne complètent pas un pack.

Le pack complété est dans `build/multi-test/pack/textures/` ; `build/bin/userdata/textures/` n'a pas été modifié.
