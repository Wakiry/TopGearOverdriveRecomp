# Étude : lignes L3DEX2 (G_LINE3D) dans RT64 — EU

Enquête en lecture seule (RT64 d9817c6, aucun fichier modifié hormis ce rapport). Date : 18/12/2026.

## 1. Constats dans external/RT64

### Base de microcodes (`src/gbi/rt64_gbi.cpp`)
- Instances L3DEX2 : l.152 `L3DEX2_FIFO_2_05` (GBIUCode::L3DEX2), l.153 `L3DEX2_FIFO_ACCLAIM` (Unknown), l.154 `L3DEX2_FIFO_2_08`. Pas de 2.06.
- Segments texte : tableau `std::array<GBISegment, 94> textSegments` (l.163) ; L3DEX2 l.254-256 (0x1190, 2.05 = `0xA2F9906594260FD4`).
- Segments data : `std::array<GBISegment, 105> dataSegments` (l.260) ; L3DEX2 l.362-364 (0x3F0).
- Résolution : `GBIManager::getGBIForUCode` (l.~395-520) hache texte et data (XXH3, préfixes cumulés par longueur),
  cherche l'instance commune aux deux segments ; `switch` l.499-500 → `GBI_L3DEX2::setup`.
- Ajout natif de L3DEX2 fifo 2.06 (≈ 4 lignes) :
  - nouvelle instance `L3DEX2_FIFO_2_06 = { "L3DEX2.fifo 2.06", GBIUCode::L3DEX2, {false x5} }` après l.152 ;
  - texte : ajouter `&L3DEX2_FIFO_2_06` à la liste de l.254 (`{ &L3DEX2_FIFO_2_05, &L3DEX2_FIFO_2_06 }`, même hash, comme S2DEX2 l.245) ;
  - data : `GBISegment{ 0x3F0, 0x56A837AB6D5BB446ULL, { &L3DEX2_FIFO_2_06 } }` et passer le tableau data de 105 à 106.
  - Hash data mesuré par notre hook (`src/renderer_rt64.cpp` l.50-53, même convention : XXH3 sur RDRAM hôte brute).
  - Effet : le hook G_LOAD_UCODE de `src/renderer_rt64.cpp` (l.38-120) devient inutile (le garde-fou « microcode inconnu » reste un plus défendable en amont : `Interpreter::processDisplayLists` déréférence `hleGBI` nul).

### État de line3D
- `src/gbi/rt64_gbi_l3dex2.cpp:11-13` : `line3D` = `assert(false)` ; `setup` (l.15-19) = F3DEX2 + map[0x08] (`L3DEX2_G_LINE3D`, `rt64_gbi_l3dex2.h:9`).
- `src/gbi/rt64_gbi_f3dex2.cpp:156-158` : `line3D` = `// TODO` (vide), mappé l.202 sur `F3DEX2_G_LINE3D` 0x08 (`rt64_gbi_f3dex2.h:46`).
- F3D/F3DEX : aucun handler de ligne (0xB5 est mappé en `F3D_G_QUAD`, `rt64_gbi_f3d.h:40`). Aucune ligne n'est dessinée nulle part dans RT64.

## 2. Pipeline de dessin RT64 et implémentation de line3D

### Triangles RSP (indexés)
- `GBI_F3DEX2::tri1/tri2` (`rt64_gbi_f3dex2.cpp:141-150`) → `RSP::drawIndexedTri` (`src/hle/rt64_rsp.cpp:1052-1165`).
- `RSP::setVertexCommon` (`rt64_rsp.cpp:505-735`) empile les sommets *non transformés* dans `workload.drawData`
  (posFloats, normColBytes, indices de matrices/lumières/brouillard) ; la transformation, l'éclairage et le brouillard
  sont faits sur GPU (`shaders/RSPProcessCS.hlsl`). Le CPU calcule seulement une copie `posScreen` (l.714 :
  `xyz/(w,-w,w) * viewport.scale + translate`, en pixels N64, z ≈ [0,1] car scale/translate z /1024 l.906-911) et
  `posTransformed` (clip space), pour le suivi des zones dessinées, le culling et `branchZ`.
- `drawIndexedTri` ajoute 3 index à `faceIndices`, gère culling (l.1131-1137), rect de dessin, `triangleCount++`.
  Flush : `state->flush()` à chaque changement de projection/état (`checkDrawState`/`loadDrawState`).
- `RSP::modifyVertex` (l.737-834) : `G_MWO_POINT_XYSCREEN` remplace X/Y écran (10.2) côté GPU (`RSPModifyCS.hlsl`,
  `modifyPosUints`), avec duplication automatique du sommet s'il a déjà servi (`used[]`).

### Triangles en espace écran (réutilisables)
- `RDP::drawTris(triCount, pos(float4 x,y,z,w), tc(float2), col(float4 0..1), tile, levels)` (`src/hle/rt64_rdp.cpp:1093-1162`) :
  projection `Projection::Type::Triangle`, coordonnées en pixels N64, utilisée par les triangles RDP bruts
  (`src/gbi/rt64_gbi_rdp.cpp:329-587`, z = profondeur RDP normalisée, w = 1 sans perspective). Pas de rect dédié
  réutilisable (`drawRect`/`fillRect` = rectangles alignés, inutilisables pour une ligne oblique).
- Mise à l'échelle haute résolution : les deux chemins sont en pixels N64 et suivent automatiquement le facteur de
  résolution → épaisseur proportionnelle (rendu fidèle à l'aspect N64). Une épaisseur « fine » à haute résolution
  demanderait de diviser par le facteur de résolution (non exposé à ce niveau ; non souhaitable par défaut).

### Implémentation proposée de line3D (quad écran)
- Décodage F3DEX2/L3DEX2 (gbi.h `__gsSPLine3D_w1f`) : v0 = `p0(17,7)`, v1 = `p0(9,7)`, wd = `p0(0,8)` ; le flag
  n'échange que l'ordre (sans effet pour une ligne).
- Épaisseur : aucune référence dans le dépôt (ni RT64 ni ailleurs, `grep LineW3D` vide). Hypothèse standard
  (doc SDK gSPLineW3D, comportement GLideN64/Angrylion à vérifier) : largeur ≈ 1,5 + wd × 0,5 pixel N64
  (gSPLine3D = wd 0 ≈ 1,5 px). À valider visuellement contre Ares/ParaLLEl-RDP (LLE) sur la même scène.
- Calcul : p0/p1 = posScreen des sommets globaux `indices[v0/v1]` ; d = normalize(p1-p0) ; n = (-d.y, d.x) × w/2 ;
  quad (p0±n, p1±n) = 2 triangles ; Z = z de chaque extrémité ; couleur par sommet.
- Clipping : si `posTransformed.w <= 0` à une extrémité, couper le segment contre le plan proche en clip space
  (interpolation des positions/couleurs) avant projection ; ignorer la ligne si les deux sont derrière.
- Culling : désactiver pour la ligne (ou ordonner les sommets selon le signe du produit vectoriel).

Deux variantes :
- **(V1) via `RDP::drawTris`** : simple, autonome. Limites : couleur = `normColBytes` brute (pas d'éclairage ni de
  brouillard GPU ; acceptable si l'effet est non éclairé — probable pour des lignes), texture forcée `textureOn=1`
  (sans effet si le combiner n'utilise pas TEXEL), convention de Z à vérifier (posScreen.z vs Z RDP), pas
  d'interpolation HFR (matrices 0).
- **(V2) via sommets dupliqués + `modifyVertex(XYSCREEN)` + `drawIndexedTri`** : 4 emplacements libres du tampon RSP
  (256 slots, L3DEX2 n'en utilise que 32/64) reçoivent `indices[v0/v1]`, `used=true`, puis XYSCREEN décalé de ±n.
  Conserve Z, couleur, éclairage, brouillard et le flux normal des drawcalls. Limites : précision XY 0,25 px N64,
  dépend du comportement de `RSPModifyCS`, slots « cachés » à réserver.
- Recommandé pour RT64 : V1 ou V2 dans une fonction commune `RSP::drawLine(v0, v1, width)` appelée par
  `GBI_L3DEX2::line3D` et `GBI_F3DEX2::line3D`.

## 3. Alternative sans toucher RT64

- **Réécrire la display list en RDRAM : à rejeter.** Le thread de rendu écrirait dans la mémoire du jeu (course avec
  le CPU N64 recompilé), il faut de la place pour de nouveaux sommets/commandes, la liste est relue par le jeu, et
  une ligne ne se traduit pas en G_TRI sans sommets supplémentaires.
- **Handler de remplacement dans notre code (recommandé à court terme)** : dans `get_l3dex2_gbi`
  (`src/renderer_rt64.cpp` l.~74-84), poser `gbi.map[0x08] = &tgo_line3d` (même technique que le hook
  G_LOAD_UCODE déjà en place). `RSP` est une `struct` publique (`rt64_rsp.h:35`, `indices`/`used` l.160-162) et
  `RDP::drawTris`/`RSP::modifyVertex`/`drawIndexedTri` sont publics → V1 ou V2 implémentables entièrement dans `src/`.
  Avantages : sous-module intact, itération rapide, code directement transposable en PR. Risques : couplage aux
  internes de RT64 (`workload.drawData`, `posScreen`, signatures) → à revoir à chaque mise à jour du sous-module ;
  le build Debug ne bute plus sur l'assert.

## 4. Effort / risque

| Option | Effort | Risque | Amont |
|---|---|---|---|
| A. Entrée base 2.06 dans RT64 | 15 min | Très faible | Oui (PR triviale, à accompagner du hash et du jeu) |
| B. line3D V1 (drawTris) dans `src/` | 0,5-1 j | Moyen (Z, couleurs non éclairées) | Code transposable |
| C. line3D V2 (modifyVertex) dans `src/` | 1-1,5 j | Moyen (slots, RSPModifyCS) | Plus proche du pipeline RT64 |
| D. line3D dans RT64 (B ou C déplacé) | +0,5 j | Faible une fois B/C validé | Oui (comble aussi le TODO F3DEX2) |
| E. Réécriture DL en RDRAM | 2 j+ | Élevé | Non |

Recommandation : implémenter d'abord line3D dans `src/renderer_rt64.cpp` (B, V1 pour démarrer, V2 si l'effet est
éclairé/brumeux), valider visuellement en course (collision) et dans la démo (~54 s), puis proposer en amont A + D.

Points bloquants / à vérifier :
- Identifier quel effet de jeu utilise les lignes (pour comparer avec un émulateur LLE) : sémantique exacte de wd.
- Convention de Z entre `posScreen.z` et le chemin `Projection::Type::Triangle` (lire `RasterVS.hlsl`).
- Toute modification de `external/RT64` (A, D) nécessite l'accord de l'utilisateur (règle CLAUDE.md).
