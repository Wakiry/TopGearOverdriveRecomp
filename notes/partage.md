# Partager le jeu avec des personnes qui ont leur propre ROM

But (demande de l'utilisateur, 19/12/2026) : les améliorations graphiques doivent être utilisables par ses amis.

## Vérifié
Exécutable + 3 DLL copiés dans un dossier vide, ROM passée en argument : démarrage, rendu, arrêt en code 0. Les réglages
par défaut (`graphics.json` créé au premier lancement) donnent la haute résolution, le MSAA x4 et `texture_detail = full`.
Testé seulement sur la machine de développement (RTX 4080).

## Fichiers à donner
`tgo_eu.exe`, `SDL2.dll`, `dxcompiler.dll`, `dxil.dll`.
Ne jamais donner : `baserom/`, `*.pdb`, et surtout **`userdata/`** : il contient une copie de la ROM (`tgo.eu.z64`) et les
sauvegardes.

## À faire avant un partage
1. Dépendance au Visual C++ Redistributable x64 (MSVCP140, VCRUNTIME140, MSVCP140_ATOMIC_WAIT) : l'indiquer ou lier
   statiquement.
2. L'exécutable contient des chemins de compilation avec le nom d'utilisateur Windows : `/pdbaltpath` et
   `-ffile-prefix-map` (ou équivalent clang-cl).
3. ROM : recherche dans `baserom/` ou en argument. Prévoir un choix de fichier au premier lancement, dans le petit launcher
   demandé par l'utilisateur (options graphiques, pack IA ; voir `CLAUDE.md`, Améliorations).
4. Licences des composants (N64ModernRuntime, RT64, N64Recomp, SDL2) à joindre, et sources à fournir selon leurs termes.
5. L'exécutable contient le code du jeu recompilé, donc dérivé de la ROM : point à décider par l'utilisateur. Autre
   possibilité : donner les sources et laisser chacun recompiler avec sa ROM.
6. Script qui assemble l'archive à partir d'une liste fermée de fichiers.
7. Essai sur un autre PC, si possible avec une carte graphique modeste.

## Textures refaites par IA
Ne pas donner le pack (images dérivées de la ROM) mais un outil qui le fabrique chez chacun à partir de sa propre ROM :
extraction, agrandissement par un modèle local, assemblage du pack RT64. Contraintes : modèle dont la licence permet la
redistribution, fonctionnement hors GPU NVIDIA, résultat identique d'un PC à l'autre (mêmes empreintes de textures).
État au 19/12/2026 : les deux étapes existent (`tools/textures/extract_all.py` puis `make_pack.py`) et couvrent tout le jeu,
mais demandent Python, Pillow, numpy et Real-ESRGAN. À intégrer pour la version partagée.
21/12/2026 : intégré à l'exe (bouton « Créer le pack HD… » du launcher, `--make-texture-pack`), sans Python. À livrer avec
la release : le dossier `realesrgan/` à côté de `tgo_eu.exe` (exe, DLL, `models/`). Reste à vérifier la licence du modèle
`realesrgan-x4plus` avant de le distribuer, et le fonctionnement sur une carte AMD ou Intel.
