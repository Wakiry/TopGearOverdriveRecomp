# Particules à 60 images/s (21/12/2026)

Suite de `notes/60fps-eu.md` (point 2). Avant : fumée, poussière, neige, halos et étincelles restaient à 25 images/s
pendant que le décor glissait à 60 (ou plus) : saccade des particules par rapport au décor.

## Comment le jeu les produit (désassemblage `decomp/versions/eu/asm/game/particle.s`, `ren_n64.s`)
Tout part de `func_8003F178` (une fois par vue, depuis `func_80001FE4` 0x8000370C).

| Effet | Code | Coordonnées | Identité stable |
|---|---|---|---|
| Fumée, poussière, gerbes (liste `D_800EAF44`) | `D_8010217C` = `func_8000D7F8` / `func_8000E188` → rectangle texturé | monde, projeté par le CPU (`func_80039620` + `D_800F90C8`), rectangle écran + `G_SETPRIMDEPTH` | nœud du pool (0x24 octets : position 0x0, vitesse 0xC, suivant 0x18, type 0x1C, durée de vie 0x20 croissante). Pool de course : tableau fixe `D_800F9110`..`0x800FC92C` (399 nœuds, `func_8003E5F8`) ; autre pool : `func_8003E58C` |
| Neige (`D_8005B5E4` = 1) | `func_8003E3A0` → même rectangle | monde : `caméra + ((2·graine + décalage − caméra) mod 2048) − 1024` | graine LFSR remise à 0x18A92 à chaque image → rang dans la boucle. Recyclage = saut de 2048 unités |
| Halos des feux (`D_8005B5EC`, table `D_800EB110`, 64 × 0x18) | `func_8003E9DC` → `func_8000D7F8` | monde | table remplie à chaque vue pendant le dessin des objets (`func_8003E938` appelé en 0x8000C5B8) : rang instable → identité = objet (sp+0xFAC de `func_8000C1D4`) + numéro du feu (s1) |
| Étincelles (liste `D_800EAF48`) | `func_8000E638` (préparation L3DEX2, matrice 0x8000E704), `func_8000E940` (2 sommets par ligne dans `D_800CFF90`, 2 × 400 sommets), `func_8000E7F8` (G_VTX + line3D), `func_8000ECA8` (fin) | monde, sous la matrice de vue | nœud du pool (départ = position de la particule) |
| Pluie (`D_8005B5E4` = 2) | `func_8003EF38` → mêmes lignes | monde | **aucune** : le LFSR `D_8005B5F4` n'est jamais remis à zéro, chaque goutte est tirée au hasard à chaque image |

Météo : octet 0xA de la course (`D_801185B8`) : 0 rien, 1 neige, 2 pluie (courses 18 et 23 de la liste des démos = neige).

## Solution
- **Rectangles** (fumée, neige, halos) : RT64 n'interpole pas les rectangles. Fork RT64 (`tgo-fixes`, non commité, diff
  `notes/patches/rt64-rect-previous.diff`) : commande étendue `gEXSetRectPrevious(ulx, uly, lrx, lry)` (G_EX 0x35), qui
  donne la position du rectangle suivant à l'image précédente. Gardée comme décalage de chaque coin (les ajustements de
  RT64 s'appliquent aux deux), consommée par ce seul rectangle. Au rendu (`rt64_framebuffer_renderer.cpp`), la zone
  écran est interpolée entre les deux positions selon `curFrameWeight` (nouveau champ de `DrawParams`, 1 si l'image
  précédente n'est pas appariée). Les coordonnées de texture ne changent pas : le sprite est déplacé et mis à l'échelle.
- **Hôte** (`src/frame_interpolation.cpp`) : hook à l'entrée de `func_8000D7F8`/`func_8000E188` (identité),
  puis après l'écriture du rectangle (hooks existants 0x8000E16C/0x8000E61C, via `tgo_wide_particle_rect`) :
  la commande (16 octets) est insérée devant le rectangle, le registre a0 du jeu est décalé (le dernier mot est écrit
  après le hook), `D_8011DCCC` avance. Refus : particule absente à l'image précédente du jeu, durée de vie plus petite
  (nœud réutilisé), déplacement monde > 400 (neige recyclée), coin déplacé de plus de 128 px, coupure de caméra de la
  vue, moins de 4 Ko libres dans la display list (2 × 40 000 octets à `0x80103300`). Clés par vue et par passe.
- **Lignes** (étincelles) : RT64 sait déjà lire une vitesse par sommet (`gEXSetVertexSegment`, appliquée dans
  `RSPProcessCS.hlsl` : `pos − vel·(1 − poids)`). Activée avec la matrice des lignes (0x8000E704), coupée en fin de
  lignes (0x8000ECB8). Vitesses (3 floats par sommet) dans `0x80C00000`, hors des 8 Mo du jeu (RDRAM hôte de 512 Mo,
  RT64 masque à 16 Mo). Hook 0x8000EC70 : vitesse = sommets actuels − sommets de l'image précédente pour une étincelle
  continue, 0 sinon (pluie).
- Rien n'est ajouté en `--framerate original` (vérifié : 25 images/s, aucun hook actif).
- Nouveaux hooks TOML : 0x8003E58C, 0x8003F178, 0x8003E3A0, 0x8000D7F8, 0x8000E188, 0x8000C5A4, 0x8000EC70,
  0x8000ECB8 ; 0x8000E16C/0x8000E61C passent `&ctx->r4`.
- Diagnostic : `TGO_PARTICLE_LOG=1` (toutes les 125 images : rectangles/lignes, part interpolée, causes de refus,
  météo) ; `TGO_PARTICLE_INTERP=0` coupe la partie particules seule (comparaisons).

## Mesures (RTX 4080, `--framerate 60`, démos forcées par `--extract-task demoN`)
| Démo | Interpolés |
|---|---|
| 10 (pluie) | fumée 50-85 %, étincelles 93-97 %, halos 85-95 % ; pluie 0 % (voulu) |
| 18 (neige) | neige 88-93 % (≈ 9 500 flocons dessinés / 5 s), fumée 50-80 %, étincelles 95 % |
| 11 (sec) | fumée 45-67 %, étincelles 93-97 % |
Refus surtout « nouveau » (particule qui vient de naître ou d'entrer dans le champ : affichée à sa vraie place),
« saut » = neige recyclée, « écran » = > 128 px (flocons tout près de la caméra) : ces cas restent à 25/s, sans défaut.
Aucune durée de vie refusée, aucune particule sans identité.

Cadence : 60 images affichées/s dans tous les essais ; l'écart maximal entre deux images dessinées varie de 21 à 35 ms
d'un essai à l'autre **avec ou sans** les particules (essais alternés : sans 35,0 / 22,7 ms, avec 26,8 / 30,8 ms) :
bruit de la machine (l'écran est passé de 240 à 60 Hz pendant la session), pas d'écart attribuable. La latence
(`latency`) n'est pas touchée (aucune modification de la présentation).

Contrôle visuel (captures de la seule fenêtre du jeu, `tools/latency/window_capture.py`) : neige, pluie, démo 10,
`visual_check.py` à 1 joueur (démo, départ, conduite, vue arrière, 3 caméras, pause) et 2 joueurs (écran large) :
aucune particule déplacée, dédoublée ou étirée. Le mouvement lui-même ne se juge pas sur des images fixes : test en
jeu à faire par l'utilisateur (CLAUDE.md).

## Limites
- Première image d'une particule et flocons très proches (> 128 px par image) : non interpolés.
- Interpolation linéaire à l'écran (pas en 3D) : légère approximation pour un objet très proche qui traverse l'écran.
- Variante « haute résolution » de `func_8000D7F8` (0x8000DC94, `D_80054D40`) non raccordée : mode désactivé par le
  hook 0x80006BE8.
- Pluie (21/12/2026, après coup) : voir « Pluie » ci-dessous.
- Un arrêt en code 0xC0000005 après la jonction des threads, vu une fois (build intermédiaire, fermeture par taskkill),
  non reproduit sur une quinzaine d'arrêts suivants.

## Essais
Démo forcée : `TopGearOverdriveRecomp.exe --no-launcher --windowed --timing-log --framerate 60 --extract-task demo18`
(liste des courses : `tools/textures/extract_all.py` / `src/texture_pack/extract.cpp`, ordre trié).

## Pluie (21/12/2026)
Les gouttes n'ont pas d'identité (tirage au hasard à chaque image du jeu), donc pas de position précédente. Mais chaque
goutte est une ligne tête → queue : `func_8003EF38` la trace de `p` à `p + 3·v` (`v` = `a1` + 100 en y). La goutte avance
donc d'un tiers de sa traînée par image du jeu, vers le bas du monde (mesuré : y de fin − y de début ≈ +300 en moyenne,
queue en haut, y vers le haut). Le hook de ligne (`tgo_interpolation_line`, branche pluie : météo = 2 et départ hors du
pool) donne aux deux sommets la vitesse `−(fin − début)/3` : pendant les images intermédiaires, chaque goutte glisse vers
sa place finale (`pos − vel·(1 − poids)`), au lieu de rester figée 2 à 3 images. Chaque tirage reste un nouvel ensemble de
gouttes (comme à l'origine : renouvellement à 25/s) ; seul le mouvement à l'intérieur d'une image du jeu est lissé.
Même interrupteur que les autres particules (`TGO_PARTICLE_INTERP=0`). Diagnostic : ligne `[particules] pluie : N gouttes,
dy moyen`. Mesuré (démo 10) : ≈ 9 300 gouttes / 125 images, dy moyen +290 à +310. Captures `notes/screens/pluie/` : aucune
goutte déformée. Le mouvement ne se juge pas sur une image fixe : test en jeu à faire (CLAUDE.md).
