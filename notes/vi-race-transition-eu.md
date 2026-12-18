# Transition VI menu -> course (EU) — analyse statique (re-analyst, 18/12/2026)

## Appels VI du jeu (tous dans decomp/versions/eu/asm/game/main.s)
- osCreateViManager : 0x800005E8 (init)
- osViBlack : 0x80000820 (func_800007F8 cas 0 : black=1), 0x80000848 (cas 1 : black=0),
  0x80000904 (cas 3 : black=0), 0x80007260 (func_80006AC0 : black=1)
- osViSetYScale : 0x800015B8 (func_80001520, chemin fatal, 1.0), 0x80007270 (1.0), 0x80007508 (0x3F555555=0.8333 si largeur 320)
- osViSwapBuffer : 0x800019F8 (boucle par image func_800018D4 : D_800525B8[D_8006B344] + D_800525F0 ; D_800525F0 jamais écrit = 0)
                   0x800074A8 (func_80006AC0 : fb0)
- osViSetMode : 0x800074D0 (D_8005E8C0 si hauteur <= 240, sinon D_8005E280)
- osViSetSpecialFeatures : 0x800074D8 (0x40 DITHER_FILTER_ON), 0x800074E0 (0x10 DIVOT_ON), 0x8000755C (func_8000753C : gamma 1 ou 2 selon D_80102AC3)
- osViSetEvent : 0x80001CA8. Aucun appel à osViSetXScale, osViGet*Framebuffer, osViRepeatLine.
- Aucun accès direct 0xA440xxxx dans le code du jeu (seulement libultra vi.s / viswapcontext.s).

## func_80006AC0(mode 0..6) = configuration vidéo (main.s:7030)
Choisit largeur (D_80118494) / hauteur (D_8011DCD8) via jtbl_8005FC80 :
- mode 0 = 640x480 (menus) ; modes 1-6 = 320x240, ou 640x240 si hi-res (D_80102AC4==1 et osMemSize>8 Mo), ou 640x120.
Séquence (0x80007204-0x80007514) :
 1. osViBlack(1) ; osViSetYScale(1.0) ; D_800525C0=0 ; attente de 2 VI (D_800525C0 incrémenté par le thread VI func_800016BC).
 2. Framebuffers : D_800525B8=fb0, D_800525BC=fb1, D_8006B350=Z (hypothèse zbuffer).
    - 320x240 / 640x480 : fb0=0x801D6100, fb1=fb0+L*H*2, Z=0x80140000.
      Patch de D_8005E8C0 : width 0x140, xScale 0x200, origin 0x280, vStart 0x2F0269 (2 champs).
      Remplissage CPU de fb0 et fb1 avec 0x0001 (RGBA5551 noir) : 0x801D6100..0x80221100.
    - 640x240 : fb0=0x80400000, fb1=0x80500000, Z=0x80600000 ; width 0x280, xScale 0x400, origin 0x500, vStart 0x5F0239.
    - 640x120 : fb0=0x801D6100 ; vStart 0xD701C1 ; effacement par func_80012848.
 3. osWritebackDCacheAll ; osViSwapBuffer(fb0) ; osViSetMode(mode) ; SetSpecialFeatures(0x40), (0x10) ;
    si largeur 320 : osViSetYScale(0.8333) ; func_8000753C (gamma).
Menu 640x480 : D_8005E280 = osViModeTable[24] (type 0x18) ; fb0=0x801D6100, fb1=0x8026C100.
Course : D_8005E8C0 = osViModeTable[44] (type 0x2C, LAN1 PAL, ctrl 0x311E, vSync 0x271, yScale brut 0x400, vStart 0x2F0269 = 285 lignes).
240 lignes de fb + YScale 0.8333 = plein écran PAL.

## Ordre au lancement d'une course (func_800009CC, cas .L80000D2C)
func_800007F8(0) [osViBlack(1)] -> chargement -> func_80006AC0(1) -> func_800007F8(1)
= func_80001658(0,0) (reset glissement hStart) + osViBlack(0) : écran visible AVANT la première image de course.

## Effet volontaire (thread VI func_800016BC, main.s:1314)
Interpolation de Hermite du bord gauche (hStart écrit dans D_8005E8DC et D_8005E29C). Horizontal uniquement.

## Écarts du runtime (N64ModernRuntime ultramodern/src/events.cpp)
- osViSetYScale (l.566) : no-op -> yScale VI = 0x400 brut (l.91). Console : si state&4, yScale = factor * (yScale&0xFFF).
- osViSetMode (l.482) ne touche pas state ; libultra (visetmode.s 0x800466B8) : state = 1, efface BLACK (0x20) et YSCALE (0x4).
- update_vi() (l.250) appelé sans message_mutex.
- RT64 VI::fbSize (rt64_vi.cpp:110) : hauteur 288 avec yScale 0x400 (240 avec 0x355).
  Sans cible de rendu RT64 pour l'origine, present_queue.cpp:221 copie 320x288 depuis la RDRAM.

## Explication proposée (hypothèse forte)
- Étape 1 (noir + bande basse ~17 %) : fb1 (0x801FB900, noir) affiché en RDRAM, lignes 240-287 = 0x80221100-0x80228900 (hors fb).
- Étape 2 (image « décalée vers le bas ») : fb0 (noir) affiché, lignes 240-287 = haut de fb1, déjà rendu.
- Étape 3 : RT64 a une cible de rendu pour l'adresse, plus de lecture RDRAM.

## Correctif proposé (fork tgo-fixes)
1. ViState : y_factor (et x_factor) ; osViSetYScale : y_factor = scale ; state |= 0x4.
2. update_vi : si state&4, yScale = (u32)(y_factor * (fld.yScale & 0xFFF)) | (fld.yScale & ~0xFFF) ; idem xScale (0x2).
3. osViSetMode : state = VI_STATE_MODE_UPDATED (efface BLACK, REPEATLINE, YSCALE).
4. Retirer l'assert de osViSetYScale.

## À vérifier
- Journaliser VI_ORIGIN / Y_SCALE / H_START par VI pendant la transition.
- En course : l'image remplit-elle la hauteur ?
- Contenu de 0x80221100+ ; nommer func_80006AC0 (vi_set_video_mode ?), func_800007F8 (screen_transition ?), func_800016BC (vi_thread ?).
