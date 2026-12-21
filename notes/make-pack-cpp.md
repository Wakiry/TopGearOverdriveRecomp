# Fabrication du pack IA en C++ (portage de make_pack.py), 21/12/2026

## Fichiers
- `src/texture_pack/make_pack.hpp/.cpp` : `tgo::texture_pack::make_pack(options, progress, cancel, error)` + `find_upscaler()`
  (`<dossier de l'exe>/realesrgan/realesrgan-ncnn-vulkan.exe`). Champ en plus dans `MakePackOptions` : `ai_outputs`
  (essais : sorties de l'IA réutilisées si toutes présentes, sinon produites et gardées dans ce dossier).
- `src/texture_pack/make_pack_main.cpp` : cible console `tgo_make_pack` (`build/bin/`).
  `tgo_make_pack <dump> <pack> [--upscaler <exe>|off] [--model m] [--fast] [--strength x] [--fidelity x] [--ai-outputs d] [--cancel-after s]`.
  Sans `--upscaler` : Real-ESRGAN de `bin/realesrgan/` s'il existe. Ctrl+C annule proprement.
- `CMakeLists.txt` : bloc « Fabrication du pack de textures IA » : `tgo_make_pack_deps` (stb de RT64, json de
  N64ModernRuntime/thirdparty, miniz), `make_pack.cpp` ajouté à `tgo_host`, cible `tgo_make_pack`, copie de
  `../tools/realesrgan-ncnn-vulkan/extracted/` (exe, DLL, models/) vers `build/bin/realesrgan/` (cible `tgo_realesrgan`,
  ALL, seulement si le dossier existe ; chemin réglable par `TGO_REALESRGAN_DIR`). `/clang:-ffp-contract=off` sur
  `make_pack.cpp` (arrondis de `Image.blend`). Aucun avertissement désactivé.
- `tools/textures/make_pack.py` inchangé.

## Mise en œuvre
- Redimensionnements : algorithme de Pillow (`Resample.c`) recopié : mêmes noyaux (Lanczos support 3, bilinéaire,
  bicubique a = -0,5), mêmes bornes, coefficients entiers 22 bits pour les images 8 bits, doubles pour le mode `F`.
  Min/MaxFilter(3) par composante, bords prolongés. `Image.blend` en float avec troncature.
- Seuils en float32 comme numpy 2 (NEP 50) ; sommes entières exactes ; moyenne 4x4 de `make_faithful` sommée en
  float32 dans l'ordre mémoire (avec une somme en double : 382 images différaient de 1 sur quelques pixels) ;
  `color_contrast` reproduit la somme par paires de numpy.
- Recherche des mipmaps : abandon anticipé d'un candidat dès que sa somme dépasse le meilleur (résultat inchangé).
- JSON écrits à la main, CRLF comme `Path.write_text` sous Windows → octet pour octet identiques.
- PNG : stb_image_write avec la compression zlib de miniz niveau 6 (comme Pillow) ; entrées de l'IA au niveau 1.
- Real-ESRGAN : `CreateProcessW`, `CREATE_NO_WINDOW`, dossier de travail = celui de l'exe, mêmes arguments que le
  Python (`-i -o -n -s 4 -f png` + `-x` sauf `fast`), sortie dans `realesrgan.log` du dossier temporaire (fin du
  journal dans le message d'erreur si code ≠ 0). Progression = nombre de PNG produits. Annulation : `TerminateProcess`.
- Temporaires : `%TEMP%/tgo_make_pack_<pid>_<horloge>/` supprimé à la fin (succès, erreur ou annulation).
- Calculs sur tous les cœurs (32 ici), progression appelée depuis le thread appelant.

## Vérification (extraction `build/textures-extraites/`, 13 080 textures)
| Essai | Fichiers | rt64.json | rt64-recolor.json | Pixels |
|---|---|---|---|---|
| C++ sans IA vs Python sans IA (venv numpy 2.5.5, Pillow 13.0.0) | identiques | identique | identique | 13 080/13 080 identiques |
| C++ vs Python, mêmes sorties d'IA (Python avec `subprocess.run` remplacé par une copie) | identiques | identique | identique | 13 080/13 080 identiques |
| C++ avec l'IA vs `build/textures-ia/` (référence) | identiques | identique | identique | 13 080/13 080 identiques (écart moyen 0, max 0) |

Real-ESRGAN est déterministe ici : relancé, il redonne les mêmes images que la référence.
Résumé du C++ : 13 080 textures (3 164 par IA, 8 943 niveaux réduits, 987 raccords), 3 197 dessins recolorables,
comme le Python.

## Durées et taille
- Hors IA : C++ 8 à 10 s (lecture 0,6 ; analyse 0,4 ; préparation 1,3 ; assemblage 2,7 ; niveaux réduits 4,3 ;
  index 0,6) contre 55 s (Python sans IA) et 97 s (Python, assemblage avec les sorties d'IA).
- IA : 589 s pour 3 164 images, mesurées alors que 6 `tgo_eu.exe` tournaient en même temps (extraction lancée par
  ailleurs) : non comparable aux ~6 min du Python ; à remesurer machine au repos.
- Taille : 102 046 637 octets (C++) contre 102 002 512 (référence Python), +0,04 %.
- Annulation : `--cancel-after 8` pendant l'IA → arrêt en < 1 s, code 1, plus de processus Real-ESRGAN, temporaires
  effacés.

## Build
- `ninja tgo_make_pack`, objet `make_pack.cpp` de `tgo_host`, puis build complet (`tgo_eu.exe` lié) : 0 erreur,
  0 avertissement.

## Reste
- Le launcher doit appeler `make_pack` (avec `find_upscaler()`) ; `tgo_make_pack` n'est pas copié ailleurs que `build/bin/`.
- Real-ESRGAN n'est lancé que sous Windows (erreur explicite ailleurs).
