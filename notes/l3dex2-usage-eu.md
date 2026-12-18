# Usage de L3DEX2 fifo 2.06 dans Top Gear Overdrive (EU) — analyse statique (re-analyst, 18/12/2026)

## Sites de bascule (uniques)
- func_8000E638 (ren_n64.s l.5951, « début lignes ») : E7000000 00000000 (pipesync) ;
  E1000000 0005F6A0 (RDPHALF_1 = data L3DEX2) ; DD0007FF 00050910 (G_LOAD_UCODE texte L3DEX2, dsize 0x7FF) ;
  D940F9FA 00000000 (géométrie : tout effacer) ; D9FFFFFF 00A00405 (CLIPPING|SHADING_SMOOTH|CULL_BACK|SHADE|ZBUFFER) ;
  DA380003 <Mtx> (G_MTX MODELVIEW|LOAD|NOPUSH ; matrice = guMtxF2L(D_800F90C8), vue) ;
  func_8000B4E4(0x30000000) (cache d'état de rendu, othermode) ;
  E200001C 0C187858 (G_RM_PASS, G_RM_AA_ZB_XLU_LINE2) ; FCFFFFFF FFFE7838 (G_CC_SHADE, G_CC_PASS2).
  Init : D_800D3198=1 (mode Z), compteurs D_800D3190/D_800D3194, budget D_800D319C = 200/D_80100160 (nb de vues, hypothèse).
- func_8000ECA8 (l.6393, « fin lignes ») : flush, pipesync, E1000000 0005F280, DD0007FF 0004F580 (retour F3DEX2) ;
  géométrie 0x00A20405 (+LIGHTING) ou 0x00A20205 si D_80052620 != 0, +G_FOG si D_800CFD40&2 ;
  brouillard selon D_8005B5E8 (2 ou 3) ; NUMLIGHT ; restauration des lumières (D_800536F8, D_800536F0).
- Pointeurs (main.s 0x80001F30-0x80001F5C) : D_80102184=début, D_80102188=func_8000E940 (ajout d'une ligne), D_8010218C=fin.
- Seul appelant : func_8003F178 (particle.s), appelé par main.s 0x8000370C (une fois par vue, hypothèse).
  Début/fin émis seulement si pluie (D_8005B5E4==2) ou si la liste D_800EAF48 (particules lignes) est non vide.

## Construction des lignes
- func_8000E940(p0, p1, rgba, flags) (l.6161) :
  - rejet si budget dépassé ou si p0 derrière la caméra (func_800395E8, seul p0 testé) ;
  - flags bit0=0 : alpha = a - trunc(profondeur)*0.1 (rejet si <0) ; bit0=1 : alpha fixe ;
  - flags bit6=1 : sans Z -> E200001C 0C187048 (G_RM_PASS, G_RM_AA_XLU_LINE2) ; bit6=0 -> 0C187858 (ZB) ;
  - 2 Vtx de 16 o dans D_800CFF90 + (D_80052648&1)*0x1900 (double tampon, 400 sommets max) : x,y,z s16 monde, RGBA en 0xC.
- func_8000E7F8 (flush, l.6070) : 16 lignes max par lot :
  G_VTX w0 = 0x01000000 | (2n)<<12 | (2n)<<1, w1 = tampon ; puis n x G_LINE3D w0 = 0x08000001 | (4i)<<16 | (4i+2)<<8, w1 = 0.
  Exemple : 01 02 00 40 | 800Dxxxx ; 08 00 02 01 | 0 ; 08 04 06 01 | 0 ; ... ; wd = 1 partout.

## Contenu dessiné
1) Particules « ligne » (descripteur +0x36 & 0x2 -> liste D_800EAF48, func_8003DF34).
   p0 = pos, p1 = pos + 0.5*(a1 - vel) (traînée ; a1 = vitesse caméra/joueur, hypothèse). Durée de vie 30, gravité -0.4.
   - D_800EA4B8 : jaune -> orange (étincelles), par défaut.
   - D_800EA4F8 : bleu-blanc, surface 0x20000000, neige (D_801185B8==1) ou pistes D_801026F8 5..8.
   - D_800EA538 : brun/vert (terre/herbe, hypothèse), piste D_801026F8==2.
   Émission : func_800263F0 (impact, |Δvitesse| > 5.0) -> 10 particules via func_80024E28.
2) Pluie : func_8003EF38 si météo D_8005B5E4==2 ; N = trunc(intensité*150) (/ nb de joueurs) ;
   positions LFSR dans un cube de 2048 autour de la caméra, défilement -200 par appel ; p1 = p0 + 3*(a1.x, a1.y+100, a1.z).
   Couleur C8 C8 D2 20, flags 0x41 (sans Z, sans atténuation). Bascule L3DEX2 à chaque image sur piste pluvieuse.
   Neige (météo 1) : sprites F3DEX2, hors L3DEX2.

## Exigences RT64
- Entrée L3DEX2 fifo 2.06 (data 0x56A837AB6D5BB446) ; G_LINE3D (0x08) : v0 = b1/2, v1 = b2/2, wd = b3 ;
  quad écran, couleurs interpolées, clipping au plan proche.
- Commandes partagées F3DEX2 (VTX 32, GEOMETRYMODE, MTX, OTHERMODE, SETCOMBINE, MOVEWORD/MOVEMEM).
- Blend XLU 2 cycles (G_RM_PASS + AA_[ZB_]XLU_LINE2), Z_CMP sans Z_UPD.
- Projection, viewport, othermode conservés au travers de G_LOAD_UCODE (seule la MODELVIEW est rechargée).
- Pas de TRI1/TRI2/QUAD/MODIFYVTX/CULLDL dans ce bloc. <= 200 lignes par image.

## Incertain
- Sens de a1 ; pistes D_801026F8 (2, 5..8) ; D_80100160 / D_801008C0 = vues/joueurs.
- Cause de la bascule dans la démo (~54 s) : collision ou pluie.
- Contenu de func_8000B4E4(0x30000000).
