# osViSetXScale / osViSetYScale dans ultramodern (EU) — build-engineer, 18/12/2026

## Correctif (fork N64ModernRuntime, branche tgo-fixes, non commité)
Fichier : `external/N64ModernRuntime/ultramodern/src/events.cpp` — diff : `notes/patches/n64modernruntime-vi-scale.diff`.
Référence : libultra 2.0I désassemblée (`decomp/versions/eu/asm/libultra/visetmode.s`, `visetyscale.s`, `viswapcontext.s`).

- `ViState` : `x_factor`, `y_factor`, `x_scale` ; drapeaux `VI_STATE_MODE_UPDATED 0x01`, `XSCALE_UPDATED 0x02`, `YSCALE_UPDATED 0x04`, `VI_SCALE_MASK 0xFFF`.
- `osViSetYScale` (0x80046850) : `y_factor = f ; state |= 4` (sous `message_mutex`). Assert retiré.
- `osViSetXScale` (absent de la ROM, d'après les sources libultra 2.0I) : `x_scale = (u32)(f * (mode.xScale & 0xFFF)) & 0xFFF ; state |= 2`. Assert retiré.
- `update_vi` (= `__osViSwapContext` 0x80048640) :
  - X : si état & 2, `xScale = x_scale | (comRegs.xScale & ~0xFFF)`, sinon `comRegs.xScale`.
  - Y : si état & 4, `yScale = (u32)(y_factor * (float)(fldRegs[field].yScale & 0xFFF)) | (fldRegs[field].yScale & ~0xFFF)`, champ courant.
    Désassemblage : `andi 0xFFF` -> `cvt.d.w` -> `cvt.s.d` -> `mul.s` (simple précision) -> troncature (`trunc.w.s`, chemin >= 2^31 inatteignable). 0,8333 x 1024 = 853,3 -> 0x355.
  - REPEATLINE garde la priorité (yScale = 0), comme libultra.
- `osViSetMode` (0x80046690) : `state = 1` (`sh 1, 0(next)`), efface BLACK/REPEATLINE/XSCALE/YSCALE, comme libultra.
  Compatible avec le jeu : func_80006AC0 fait osViBlack(1), ..., osViSetMode (noir levé, fb0 déjà rempli de noir par le CPU), osViSetYScale(0,8333) ; osViBlack(0) ensuite ne fait que confirmer.
- `update_vi()` est maintenant appelé sous `message_mutex` (auparavant sans verrou alors que les setters osVi* modifient l'état « next » sous ce verrou).
- Facteur 1.0 : comportement identique à avant (yScale = (u32)(1.0 * s) | haut = brut).

## Hôte (src/) — journal VI sous --timing-log (permanent, inactif sans l'option)
- `tgo::platform::log_vi_regs_if_changed()` (src/platform_sdl.cpp/.hpp), appelé par `update_screen()` de src/renderer_rt64.cpp :
  ligne `[vi] t=... origin width xScale yScale hStart vStart status` à chaque changement des registres transmis à RT64.
  Remarque : origin alterne à chaque image (double buffer), donc ~1 ligne par image (3061 lignes en 80 s). À filtrer par awk en excluant origin.

## Mesure (build/bin/tgo_eu.exe --timing-log --quit-after 80000, sans entrée) — log brut : notes/vi-scale-run.log
Changements de registres (origin exclu) :
```
 0.413 width=320 xScale=200 yScale=400 vStart=002501FF status=311E   (mode VI factice ultramodern)
 0.514 width=320 xScale=200 yScale=355 vStart=002F0269 status=13016  (func_80006AC0 : 320x240 + YScale 0.8333)
32.934 yScale=400 hStart=0 (1 VI, noir)  -> 32.974 yScale=355        (func_80006AC0 rappelé)
43.314 yScale=400 hStart=0 (1 VI, noir)  -> 43.354 yScale=355        (func_80006AC0 au départ de la course démo)
```
- La démo passe bien par func_80006AC0 + osViSetYScale(0,8333) : 3 fois (0,5 s, 32,9 s, 43,3 s). Course démo à 43,3 s (race_b démarre à t=44 s), pas 54 s.
- La seule image yScale=0x400 de chaque transition a hStart=0 (osViBlack(1) actif, osViSetYScale(1.0) avant osViSetMode) : image noire, conforme à la console.
- Aucun mode 640x480 en 80 s de démo : le menu (D_8005E280) n'est pas atteint sans entrée -> non-régression menus non vérifiée ici (par construction : pas d'osViSetYScale après osViSetMode en 640x480, donc yScale brut).
- Cadence : vi=3952 à t=79,01 s (50,0 VI/s) ; échantillons 3 482 496 / 79 s ≈ 44 080/s (inchangé).
- Sortie : arrêt contrôlé --quit-after, code 0.

## Captures (notes/screens/, supprimées depuis)
- `vi-scale-t060,0.png`, `t065,0`, `t075,0` : course démo, l'image 4:3 remplit toute la hauteur (plus de bande noire en bas).
- `t025,0` à `t058,0` : fenêtre du jeu masquée par une autre fenêtre (CopyFromScreen capture l'écran) -> inutilisables, contiennent la fenêtre de conversation. À supprimer sur confirmation.

## Reste à faire
- Vérification utilisateur en course réelle (Track Select -> course) : 3 images parasites au départ, menus 640x480.
- Commit du fork (sur demande).
