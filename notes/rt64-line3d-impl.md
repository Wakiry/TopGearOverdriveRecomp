# RT64 : L3DEX2 fifo 2.06 natif + G_LINE3D (build-engineer, 18/12/2026)

Fork local `external/RT64`, branche `tgo-fixes` (base d9817c6), **non commité**. Diff complet :
`notes/patches/rt64-l3dex2-line3d.diff`. Build `cmake --build build` : 0 erreur, 0 avertissement, aucun avertissement désactivé.
CMake inchangé.

## 1. Base de microcodes (`src/gbi/rt64_gbi.cpp`)
- Instance `L3DEX2_FIFO_2_06` (`"L3DEX2.fifo 2.06"`, `GBIUCode::L3DEX2`).
- Texte 0x1190 `0xA2F9906594260FD4` : partagé avec 2.05 → `{ &L3DEX2_FIFO_2_05, &L3DEX2_FIFO_2_06 }` (même schéma que S2DEX2).
- Data 0x3F0 `0x56A837AB6D5BB446` → `L3DEX2_FIFO_2_06` ; tableau `dataSegments` 105 → 106.
- Valeurs reprises de l'ancien hook (`kL3dex2TextHash`/`kL3dex2Fifo206DataHash`, même convention XXH3 que `getGBIForUCode`).
- Vérifié : aucune sortie « Unable to find a matching GBI » ni « microcode inconnu » sur 3 courses de démo.

## 2. G_LINE3D (`src/gbi/rt64_gbi_l3dex2.cpp`, `src/hle/rt64_rsp.{h,cpp}`)
- `GBI_L3DEX2::line3D` : `rsp->drawLine(p0(17,7), p0(9,7), p0(0,8))` (v0, v1, wd ; le flag ne change que l'ordre).
- `RSP::drawLine(a, b, widthParam)` :
  1. clipping au plan proche en espace clip (`z + w >= 0`, convention des triangles côté GPU) ; segment rejeté si les
     deux extrémités sont derrière, sinon extrémité recalculée par `RSP::lerpVertex` ; rejet si un `w <= 0` subsiste ;
  2. quad en espace écran : normale à (B−A) × demi-épaisseur, 4 copies (`RSP::copyVertex`) des extrémités dont X/Y écran
     est remplacé (`RSP::setVertexScreenXY`, même encodage 10.2 et même passe GPU `RSPModifyCS` que G_MWO_POINT_XYSCREEN) ;
  3. 2 × `drawIndexedTri(..., rawGlobalIndices = true)`, ordre des sommets choisi pour passer le culling
     (le microcode ne cull pas les lignes ; inversion si seul CULL_FRONT est actif, comme le fait `drawIndexedTri`).
- Épaisseur : **un seul endroit**, `static float lineWidthFromParameter(uint8_t)` dans `rt64_rsp.cpp` :
  `1.0 + 0.5 × wd` px N64 (wd = 1 → 1,5 px), commentée « TODO … à valider contre un émulateur LLE (ares / ParaLLEl-RDP) » ;
  GLideN64 utilise `1.5 + 0.5 × wd` (2,0 px pour wd = 1), cité dans le commentaire. En pixels N64 : suit automatiquement
  la résolution de sortie (≈ 4 px à l'échelle 2,7 de la fenêtre de test).
- Refactorisation : la copie de sommet de `modifyVertex` est extraite dans `copyVertex` (comportement inchangé).
- `GBI_F3DEX2::line3D` (TODO) **laissé tel quel** : F3DEX2 ne dessine pas de lignes (opcode 0x08 propre à L3DEX2) ;
  l'implémenter ferait apparaître des lignes que le matériel ne dessine pas.

### Choix V2 (sommets dupliqués + XY écran + drawIndexedTri) plutôt que V1 (RDP::drawTris)
- Z : calculé par le même shader que les triangles (`RSPProcessCS`), donc même convention de profondeur, même
  Z_CMP sans Z_UPD (G_RM_AA_ZB_XLU_LINE2) ou sans Z (G_RM_AA_XLU_LINE2) ; V1 imposait de reconstituer un Z RDP.
- Couleur/alpha par sommet, brouillard, éclairage, othermode 2 cycles (G_RM_PASS + XLU), combineur G_CC_SHADE et état
  de dessin passent par le chemin normal des triangles RSP (pas de `textureOn` forcé comme dans V1).
- Limites connues : X/Y quantifiés à 0,25 px N64 (précision du RSP) ; X/Y écran figés → pas d'interpolation HFR des
  lignes (comme G_MWO_POINT_XYSCREEN) ; avec CULL_BOTH, `drawIndexedTri` rejette tout (lignes comprises, cas non utilisé
  par le jeu) ; pas de capuchons aux extrémités ; coverage AA approchée comme pour les triangles.

## 3. `src/renderer_rt64.cpp`
- Supprimé : reconnaissance L3DEX2 2.06 par hash, `get_l3dex2_gbi`, routage manuel (devenus inutiles).
- Conservé (garde-fou, `load_ucode_guard`) : pour un microcode absent de la base, `loadUCodeGBI` laisse `hleGBI` nul et
  `processDisplayLists` le déréférence → on garde le GBI courant et on journalise une fois. Garde-fou de tâche dans `send_dl` conservé.
- Ajouté : compteur `--timing-log` en enveloppant `map[0x08]` du GBI L3DEX2 (installé après la 1re bascule) ; une ligne
  est « dessinée » si `faceIndices` du workload a grossi de ≥ 6 index.
- `src/platform_sdl.{hpp,cpp}` : `count_l3d_line(bool)` ; la ligne `[timing]` affiche `l3d=dessinées/reçues` (cumuls) et
  `l3d_max=` (maximum dessiné par display list depuis la ligne précédente).

## 4. Mesures (démo automatique, sans entrée, `--timing-log --quit-after 80000`, 5 exécutions)
- Bascule L3DEX2 : collision de la voiture contre la paroi du canyon (étincelles jaune-orange), **pas de pluie** sur
  cette piste. Instant : sonde t ≈ 65-66 s (4 exécutions) ; une exécution à t ≈ 58-59 s avec 31 lignes (démo non
  strictement déterministe).
- Lignes : 225 reçues / 225 dessinées (aucune rejetée), maximum 10 par image (= 10 particules par impact, durée de vie 30).
- Exécution finale : code de sortie 0, aucun message stderr, VI (502→3952 entre t = 10,02 et 79,02 s) = **50,0 VI/s**,
  échantillons (413 568→3 457 152) = **44 110 /s** (22 050 Hz stéréo).
- Captures : `PrintWindow(PW_RENDERFULLCONTENT)` sur le HWND du processus, titre vérifié
  (`Top Gear Overdrive (Europe) - Recomp`), fenêtre ramenée au premier plan et `GetForegroundWindow() == hwnd` vérifié pour
  chaque capture (401/401 sur les exécutions 2 à 6). Script : scratchpad, non versionné.

## 5. Captures (`notes/screens/`, supprimées le 19/12/2026 à la demande de l'utilisateur)
- `l3d_sparks_t066.6.png` + `l3d_sparks_t066.6_zoom3x.png` : rendu final, étincelles = traits jaune-orange courts et
  horizontaux sur le muret (épaisseur ≈ 4 px de sortie).
- `l3d_debug_magenta_x4_t066.7.png` : build de diagnostic temporaire (épaisseur × 4, couleur magenta opaque) → position
  des 10 quads ; `l3d_debug_width_x4_t066.7_zoom3x.png` : épaisseur × 4, couleurs du jeu (orange translucide, alpha OK).
  Code de diagnostic retiré ensuite (le diff ne le contient pas).
- `l3d_t060.png`, `l3d_t065.png`, `l3d_t070.png` : jeu en course, sans ligne (1re exécution, captures mal synchronisées).
  Les autres captures de cette 1re exécution (t010-t057) ont été supprimées par moi (créées dans cette session, sans ligne).

## 6. Incident
- Lors du retrait du code de diagnostic, `rt64_rsp.cpp` a été écrasé (fins de ligne converties par `sed -i`) ; restauré
  par `git checkout` du fichier d'origine puis réapplication du même script d'édition. Diff final vérifié (CRLF conservées).

## 7. Reste à faire
- Valider l'épaisseur (1,5 vs 2,0 px) contre ares/ParaLLEl-RDP sur la même collision.
- Tester la pluie (météo D_8005B5E4 == 2, jusqu'à ~150 lignes/image, sans Z) : non couverte par la démo.
- Validation visuelle par l'utilisateur en course (collision), puis commit dans le fork + PR amont (A + D de l'étude).
