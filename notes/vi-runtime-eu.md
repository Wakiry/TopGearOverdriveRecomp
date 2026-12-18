# VI : du jeu à l'écran (EU) — défaut visuel au lancement d'une course

Enquête statique, aucun fichier de code modifié. Date : 18/12/2026.

## 1. Ce que fait le jeu (func_80006AC0, bloc 0x80007240-0x80007518, funcs_5.c:12596-13032)
Changement de mode vidéo au lancement d'une course :
1. attente de drapeaux, `osViBlack(1)`, `osViSetYScale(1.0)` ; remise à 0 de D_800525C0 puis attente de 2 VI ;
2. **modification en place** de l'OSViMode `0x8005E8C0` (= osViModeTable PAL **LAN1**, type 0x2C ; ROM : width 0x140,
   xScale 0x200, origin 0x280, yScale 0x400, vStart 0x2F0269) : width, xScale, origin, vStart des 2 champs, selon
   largeur D_80118494 / hauteur D_8011DCD8 :
   - 320 de large (cas courant) : FB1 = 0x801D6100, FB2 = FB1 + 320*h*2, Z = 0x80140000 ; FB1 rempli par le CPU de 0x0001 (noir) ;
   - 640x240 : FB 0x80400000/0x80500000 (memset), vStart 0x5F0239 ; h = 120 : vStart 0xD701C1 ;
3. `osWritebackDCacheAll`, `osViSwapBuffer(FB1)`, `osViSetMode(h<=240 ? 0x8005E8C0 : 0x8005E280)`,
   `osViSetSpecialFeatures(0x40)`, `(0x10)` ;
4. **si largeur == 320 : `osViSetYScale(0.8333)` (0x3F555555 = 5/6)** ; puis func_8000753C.
5. `osViBlack(0)` plus tard, dans func_800007F8 (cas 1 et 3, funcs_9.c:9742/9865).

Sens : LAN1 PAL affiche 285 lignes (vStart 0x2F..0x269 = 570 demi-lignes) ; le jeu a des FB de 240 lignes et
les étire avec un facteur 5/6 → VI_Y_SCALE = 0x400*5/6 = **0x355**.

Sémantique libultra 2.0I de la ROM (désassemblage de tgo_eu.elf) :
- `osViSetMode` (0x80046690) : `__osViNext->state = 1` → **efface BLACK (0x20) et YSCALE (0x04)** ;
- `osViSetYScale` (0x80046850) : stocke le facteur (+0x24), `state |= 4` ;
- `__osViSwapContext` (0x80048640), à chaque retrace : `Y_SCALE = trunc(facteur * (fld.yScale & 0xFFF)) | (fld.yScale & ~0xFFF)`
  si state&4 ; `hStart = 0` si state&0x20 ; vStart = fld.vStart corrigé de `__additional_scanline` (0x8005DAFC) ;
  origin = phys(framep) + fld.origin ; mode relu par pointeur (`modep`) à chaque retrace.

## 2. Chemin ultramodern (fork tgo-fixes, external/N64ModernRuntime)
- `librecomp/src/vi.cpp:5-42` : wrappers `_recomp` → fonctions C d'ultramodern.
- `ultramodern/src/events.cpp` :
  - `ViState` (44-52) : mode (pointeur RDRAM), framebuffer, state, control ; double tampon `states[2]`.
  - `osViSwapBuffer` (477-480), `osViSetMode` (482-488), `osViSetSpecialFeatures` (499-536), `osViBlack` (538-547) :
    écrivent dans `next_state` sous `message_mutex`. **`osViSetMode` ne réinitialise pas `state`** (BLACK conservé,
    contrairement à libultra).
  - **`osViSetXScale` / `osViSetYScale` (560-570) : ignorés** (`assert(false)` si ≠ 1.0 → no-op en Release,
    abandon en Debug). TODO explicites lignes 110-111.
  - `update_vi` (72-117), appelé par le thread VI à chaque VI (250) : relit `next_mode` par pointeur (donc les
    écritures en place du jeu sont prises immédiatement, comme sur console), BLACK → hStart = 0 (86-89),
    REPEATLINE → yScale 0 (91-95), `VI_Y_SCALE = fld.yScale` brut (111). `field` jamais basculé (0). Pas de verrou
    `message_mutex` pendant la lecture de `next_state` (course possible, mineure).
  - Le thread VI pousse `ScreenUpdateAction{regs}` **avant** `update_vi` (247) : l'écran affiche l'état du VI
    précédent (1 VI de latence, équivalent à un retrace console). Le thread gfx copie dans `update_screen_regs`
    puis `renderer_context->update_screen()` (402-404).
  - `osViGetNextFramebuffer`/`Current` (572-578) : lisent `next_state`/`cur_state`.
  - Changements de mode : appliqués au VI suivant (pas immédiats), comme sur console.
- `src/renderer_rt64.cpp:192-226` : les registres VI d'RT64 pointent sur `get_vi_regs()` (= `update_screen_regs`) ;
  `update_screen()` (301) → `RT64::Application::updateScreen()`.

## 3. Chemin RT64 (external/RT64, non modifié)
- `hle/rt64_application.cpp:45-62` `decodeVI` : lit les 14 registres.
- `hle/rt64_vi.cpp` :
  - `visible()` (44-46) : `type != BLANK && hStart > 0` → **osViBlack fonctionne** (hStart=0 → rien présenté, noir).
  - `fbAddress()` (78-93) : origin − 1 ligne.
  - `fbSize()` (95-125) : `h = (vEnd − vStart) / (2·1024/yScale)` + 2, arrondi à 4. **vStart ne sert qu'à la
    hauteur**, jamais à la position (`viewRectangle()` fixe 0,0,1,1 ligne 18-20 ; `rt64_vi_renderer.cpp:103-108`).
- LAN1 sans facteur : (0x269−0x2F)/2 = 285 → **fbSize = 320x288** ; avec 0x355 : 237,4 → **320x240**.
- `rt64_workload_queue.cpp:131-134` : hauteur de référence et **ratio source = 320/288 = 1,11** au lieu de 4:3.
- `rt64_present_queue.cpp:141-257` : FB trouvé à l'adresse exacte (`find`, 146) → cible rendue ; sinon (221-257)
  **lecture brute de la RDRAM** sur fbSize (288 lignes) à partir de l'origine.
- `shaders/VideoInterfacePS.hlsl:13-21` : échantillonne `videoResolution`(=fbSize) texels ; au-delà de la cible → noir.

## 4. Explication du défaut (vidéo, notes/screens/defaut-depart-36-37-39-40.png)
Cause racine : **osViSetYScale(5/6) ignoré par ultramodern** → RT64 croit le FB haut de 288 lignes au lieu de 240.
- Image 1 (37) : VI visible sur FB1 (rempli par CPU, pas de FB RT64) → chemin RDRAM brute, 288 lignes : 0-239 =
  noir 0x0001, **240-287 = début de FB2 (FB1 + 0x25800)**, ancien contenu (texture répétée + bruit). Bande = 48/288 =
  16,7 % (mesuré ≈ 60/360 px), largeur 400 px pour 360 de haut = ratio 1,11 = 320/288. Concordant.
- Image 2 (39) : même fenêtre de 288 lignes, lignes ≥ 240 montrant l'image de course (début de FB2), d'où une image
  « décalée vers le bas » qui démarre près du bas. Décalage exact non mesurable sur la mosaïque (≈ ligne 250-260).
- Image 3 (40) « normale » : **aussi affectée** : image 362x275 en haut d'une zone ≈ 362x326 (ratio 1,11), bande
  noire ≈ 17 % en bas, image non centrée verticalement (haut à +12 px, bas à −73 px de la zone client).
  Probablement visible aussi dans les menus si ceux-ci utilisent LAN1 + 5/6 (à confirmer).
- Écart secondaire : `osViSetMode` ultramodern garde BLACK → l'écran reste noir jusqu'à `osViBlack(0)` (sur console
  il se rallume dès SetMode, sur FB1 noir) : sans effet visible ici, mais divergence à corriger.

## 5. Correctifs proposés
A. **Fork ultramodern (tgo-fixes, recommandé)**, `ultramodern/src/events.cpp` :
   - `ViState` : ajouter `float x_factor = 1, y_factor = 1` et flags `VI_STATE_XSCALE_UPDATED 0x02`,
     `VI_STATE_YSCALE_UPDATED 0x04` ;
   - `osViSetYScale/XScale` : sous `message_mutex`, `next_state->y_factor = scale; state |= 0x04` (supprimer l'assert) ;
   - `update_vi` : si state&0x04, `yScale = (uint32_t)(y_factor * (fld.yScale & 0xFFF)) | (fld.yScale & ~0xFFF)` ;
     idem X (`xScale` avec masque 0xFFF) ; appliquer REPEATLINE ensuite ;
   - `osViSetMode` : `next_state->state = 0` (≙ MODE_UPDATED, efface BLACK/SCALE) comme libultra 2.0I ;
   - optionnel : prendre `message_mutex` dans `update_vi`.
   Effet attendu : fbSize 320x240, ratio 4:3, plus de bande ; transition = 240 lignes noires. Proposable en amont.
B. **Contournement dans src/ (sans fork)**, `src/renderer_rt64.cpp` `update_screen()` : avant `app_->updateScreen()`,
   si `VI_WIDTH==0x140 && VI_V_START==0x2F0269 && (VI_Y_SCALE&0xFFF)==0x400` → `VI_Y_SCALE = 0x355`.
   Spécifique au jeu/version (à mettre dans `version_eu.cpp`), ne corrige pas la divergence BLACK. Temporaire.
C. RT64 : aucune modification nécessaire (il gère déjà yScale ; la lecture RDRAM brute est le comportement attendu).

## 6. Points ouverts
- Non mesuré à l'exécution (aucune instrumentation autorisée). Vérification possible sans saisie : la démo
  automatique (~54 s) lance une course ; journaliser VI_Y_SCALE/fbSize après correctif.
- Confirmer les valeurs D_80118494/D_8011DCD8 en course (320x240 supposé, cohérent avec les mesures).
- Vérifier si les menus passent aussi par ce chemin (bande noire basse permanente ?).
