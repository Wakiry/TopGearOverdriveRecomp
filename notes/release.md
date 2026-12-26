# Release Windows et RecompLauncher (21/12/2026)

## RecompLauncher (recomplauncher.com, elripalda/RecompLauncher)
- Listage : soumettre le dépôt GitHub public sur https://recomplauncher.com/submit?platform=pc (compte développeur
  gratuit https://recomplauncher.com/developers?signup=1). Ensuite, chaque release GitHub portant un
  `recomplauncher.json` à la racine du zip est prise en compte. Doc : docs/DEVELOPERS.md, schéma
  docs/recomplauncher.schema.json.
- Règles appliquées : zip portable `<Nom>-v<ver>-Windows-x64.zip` (un dossier racine, déballé), pas d'installeur,
  pas de ROM ni de données, écritures seulement dans le dossier du jeu et `{data}` (`{install}/recompdata`,
  variable `RECOMPLAUNCHER_DATA`), option `--game <ROM>`, réglages lisibles (JSON), pas d'admin, pas de
  téléchargement au premier lancement. Fichiers avec `pdb`/`symbols` dans le nom ignorés par le launcher.
- `tools/release/recomplauncher.json` : entrée `game` (z64/n64/v64), contrôle `ids: ["NRCP"]`, `n64_id: "RC"`
  (en-tête 0x3B), démarrage `tgo_eu.exe --game {input:game}`, sauvegardes `{data}/saves`. Pas de champ `repo`
  (dépôt non publié) ni de `dumps` (valeurs à prendre dans No-Intro, jamais inventées).
- Vérification : dans RecompLauncher, Paramètres > Developers > Developer tools, « Add a build » sur le dossier
  décompressé (rouge = erreur, jaune = avertissement). Non fait : nécessite d'installer RecompLauncher.

## Changements du jeu
- `/SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup` (CMakeLists) + `attach_parent_console()` (main.cpp) : pas de console
  au double-clic ; depuis un terminal la sortie s'affiche, et une redirection (`> log`) fonctionne comme avant.
- `--game <ROM>` ; le launcher s'ouvre si seule la ROM est donnée (`only_rom`).
- `RECOMPLAUNCHER_DATA` remplace `userdata/` à côté de l'exe (sauf `--userdata`).
- Chemins Unicode : ROM et `--userdata` relus en UTF-16 (`CommandLineToArgvW`) ; messages via `path_text()`
  (`path::string()` levait une exception → sortie silencieuse avec un chemin non latin, ex. `jeu_ж`).
- Extraction : instances dans `<extraction>/tmp/<tâche>` (supprimé à la fin) ; IA dans `userdata/tgo_make_pack_*`.

## Contenu du zip 0.1.0 (48,2 Mo ; symboles 14,3 Mo à part)
tgo_eu.exe, SDL2.dll, dxcompiler.dll, dxil.dll, runtime VC app-local (msvcp140*, vcruntime140*), realesrgan/
(exe, vcomp140.dll, modèle realesrgan-x4plus seul), recomplauncher.json, README.txt, LICENSES/ (22 fichiers).
Testé : décompressé dans un dossier vierge, lancé comme RecompLauncher (`RECOMPLAUNCHER_DATA`, `--game`) 60 s,
code 0, données créées dans `recompdata/`. Garde-fou du script : arrêt si ROM, .pdb, .tmem ou userdata dans le zip.
Non testé : PC sans Visual Studio, cartes AMD/Intel, validateur de RecompLauncher.

## Bloquants avant publication (décisions de l'utilisateur)
1. Licence : ✅ GPL-3.0 adoptée le 21/12/2026 (`LICENSE` à la racine, texte officiel identique au COPYING de
   N64ModernRuntime). Rappel : N64ModernRuntime est GPL-3.0 et lié statiquement → l'exe est distribué sous GPL-3.0 ; le dépôt
   doit avoir une licence compatible (GPL-3.0) et le source correspondant doit être publié (dépôt + forks
   N64ModernRuntime/RT64 `tgo-fixes`). README.txt contient `{SOURCE_URL}` (`--source-url`).
2. dxil.dll : ✅ vérifié le 21/12/2026 dans le zip officiel de DXC v1.10.2611 (dxc_2026_11_26.zip, téléchargé avec
   l'accord de l'utilisateur, lu puis supprimé). dxil.dll relève de LICENSE-MS.txt (« Microsoft Software License
   Terms - DirectX Shader Compiler ») : section DISTRIBUTABLE CODE, redistribution du code objet avec une
   application qui ajoute une fonction principale importante, à condition d'imposer aux utilisateurs des termes
   qui protègent Microsoft au moins autant, d'indemniser Microsoft et de ne pas utiliser ses marques. Le zip ne
   contient pas de « distributables file list » séparée. dxcompiler.dll : LLVM (NCSA) + MIT. Les trois textes sont
   dans tools/release/licenses/ et le README de la release précise que dxil.dll n'est pas sous GPL.
3. Poids realesrgan-x4plus : aucune licence propre (issue #677 sans réponse de l'auteur depuis 2023). Choix de
   l'utilisateur le 21/12/2026 : livrés, avec mention de leur origine dans LICENSES/Real-ESRGAN.txt.
4. Anciens dossiers %TEMP%\tgo_extract_hgheney2 et _poftd521 (19/12, script Python, copies de la ROM) :
   supprimés le 21/12/2026 avec l'accord de l'utilisateur.

## Zip 1.0.0 (26/12/2026, 49,0 Mo)
- `py tools/release/package.py 1.0.0` : exe unique EU/US/JP, mêmes fichiers que ci-dessous, `recomplauncher.json` avec
  les codes NRCP, NRCE et NRCJ. Testé décompressé dans un dossier neuf avec les trois ROMs (60 s chacune, code 0,
  50 / 60 / 60 VI/s).
- Aucun chemin de la machine dans les binaires : `-ffile-prefix-map` et `/PDBALTPATH` (CMakeLists) ; le script
  refuse tout fichier contenant le nom de session Windows.
- Le zip de symboles n'est plus produit par défaut (`--symbols`) : le `.pdb` contient des chemins locaux, à ne pas
  publier.
