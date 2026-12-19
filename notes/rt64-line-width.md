# Épaisseur des lignes L3DEX2 (19/12/2026)

Fork `external/RT64`, branche `tgo-fixes`, commit d6e671e. Diff : `notes/patches/rt64-line-width.diff`.

## Source : microcode de la ROM
L3DEX2 fifo 2.06, texte ROM 0x51510 (0x1190 octets), désassemblé avec rabbitizer (catégorie RSP).
Décalages ci-dessous : 0x1000 + position dans le texte (ajouter 0x80 pour l'adresse IMEM).
- 0x1590 (G_LINE3D) : `lb $4, wd` puis `addi $4, $4, 3` → w = wd + 3, en s10.2 (wd signé).
- 0x1844 : compare |dx| et |dy|.
  - |dx| <= |dy| : bords à x ± w (décalage horizontal).
  - |dx| > |dy| : bords à y ± w (décalage vertical).
- Épaisseur totale sur l'axe mineur : 2 * (wd + 3) / 4 = **1,5 + 0,5 * wd px** ; wd = 1 → **2,0 px**
  (même constante que GLideN64). L'ancienne valeur provisoire donnait 1,5 px.

## Modification (`src/hle/rt64_rsp.cpp`)
- `lineWidthFromParameter` : `(int8_t(wd) + 3) * 0.5`.
- `drawLine` : décalage sur l'axe mineur et non plus suivant la normale du trait.

## Vérification (démo automatique)
- Référence : ares v148 (paraLLEl-RDP), hors dépôt, dans `../tools/ares-v148/`.
- Épaisseur équivalente des étincelles (intégrale du profil vertical / pic, médiane) :
  - ares : 4,6 à 5,5 px de sortie à environ 2,2 px par pixel N64 → 2,1 à 2,5 px N64 ;
  - notre build : 5,9 px à environ 2,75 → 2,15 px N64.
- Limites : la démo n'est pas identique dans les deux (angle et collision différents), les étincelles d'ares sont très
  courtes et le filtrage vidéo les élargit. La mesure appuie la formule ; la preuve vient du microcode.
- Notre build : 225/225 lignes dessinées, sortie en code 0. Pluie non testée (absente de la démo).
