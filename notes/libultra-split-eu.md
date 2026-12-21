# Separation libultra / code jeu - Top Gear Overdrive (Europe) NRCP rev 0

## Resultat
- splat 0.50.1 relance avec la nouvelle configuration : **0 erreur, 0 avertissement**, `undefined_funcs_auto` vide,
  68 symboles non definis (registres materiels, adresses physiques, offsets ROM : identique passe 1).
  Log brut : `notes/libultra-split-eu.log` (37 messages d'information « Rodata segment ... may belong to ... »).
- .text decoupe en **132 subsegments** : 20 code jeu (`asm/game/*.s`), 98 libultra (`asm/libultra/*.s`),
  14 libm/libc/libgcc (`asm/libm`, `asm/libc`, `asm/libgcc`).
- .data decoupee en game / libultra / libm + data F3DEX2 et L3DEX2 isolees en `bin` ; .rodata en game / libultra / libm.
- 670 fonctions (668 + 2 points d'entree separes a la main : `__osCleanupThread`, `__moddi3`) :
  **492 fonctions jeu** (0x80000450-0x80044B80), **178 fonctions bibliotheque** dont 167 nommees.

## Methode
1. `decomp/tools/func_features.py` : par fonction, callees (jal), registres materiels (lui 0xA4xx, 0x1FC0),
   instructions COP0/cache/eret/tlb, nombre d'operations FPU. Lecture seule.
2. Identification manuelle par comportement contre libultra 2.0I : acces MI/PI/SI/VI/AI/SP, graphe d'appels
   (`__osDisableInt`/`__osRestoreInt` autour des files de messages, `__osSiGetAccess` -> `__osSiRawStartDma`
   -> `osRecvMesg` -> `__osSiRelAccess`, etc.), constantes (0x47800000 = 65536.0 dans guMtxF2L, PI/180 dans
   guPerspectiveF, commandes PIF EEPROM 0x04/0x05, 0xA5000000 + latences 64DD dans osLeoDiskInit),
   references croisees (osCreateThread charge l'adresse de `__osCleanupThread` = 0x800493E0, sprintf charge
   l'adresse de `proutSprintf`), chaines (assert `sirawread.c`, `pow`, `sqrt`, `exp`, chaines ucode).
   Aucun outil de signature (n64sym etc.) n'est installe ; pas de binaire libultra de reference utilise.
3. **Frontieres de fichiers** : chaque objet a sa .text alignee sur 16 octets ; les `nop` de bourrage
   entre la fin d'une fonction et une adresse alignee sur 16 marquent une frontiere certaine
   (101 occurrences). Une fin d'objet deja alignee ne laisse pas de bourrage : dans ce cas la frontiere est
   l'un des debuts de fonction alignes sur 16.
4. Code jeu : `decomp/tools/file_boundaries.py` + script ad hoc : les fonctions qui passent la chaine
   d'assert de leur fichier (`c/main.c`, `../c/game.c`, ...) donnent des ancres ; l'ordre des fichiers est
   strictement monotone en .text comme en .rodata. Frontiere = bourrage nop dans l'intervalle, sinon seul
   debut aligne possible, sinon dernier candidat avant l'ancre suivante (signale INCERTAIN).
5. .data/.rodata : plages referencees par region de code (jeu < 0x80044B80 <= libultra < 0x8004DE10 <= libm).

## Frontieres
| Zone | VRAM | ROM |
|---|---|---|
| .text jeu | 0x80000450-0x80044B80 | 0x01050-0x45780 |
| .text libultra 2.0I | 0x80044B80-0x8004DE10 | 0x45780-0x4EA10 |
| .text libm/libc/libgcc | 0x8004DE10-0x8004F4B0 | 0x4EA10-0x500B0 |
| .data jeu | 0x80051AA0-0x8005DA40 | 0x526A0-0x5E640 |
| .data libultra | 0x8005DA40-0x8005EEC0 | 0x5E640-0x5FAC0 |
| .data libm (table 2/pi, table exp/log) | 0x8005EEC0-0x8005F280 | 0x5FAC0-0x5FE80 |
| data F3DEX2 2.06 (0x420) | 0x8005F280 | 0x5FE80 |
| data L3DEX2 2.06 (0x3F0) | 0x8005F6A0 | 0x602A0 |
| .rodata jeu | 0x8005FA90-0x80061110 | 0x60690-0x61D10 |
| .rodata libultra | 0x80061110-0x80061580 | 0x61D10-0x62180 |
| .rodata libm | 0x80061580-0x800616E0 | 0x62180-0x622E0 |

- Limite .data/.rodata 0x60690 **confirmee** : elle tombe exactement a la fin de la data L3DEX2
  (chaines ucode a +0x138 dans les deux blocs data, coherent avec la taille 0x420 de F3DEX2).
- Le jeu reference des donnees libultra (0x8005E8C0-0x8005E904 = osViModeTable, plus 0x8005DA4C) :
  normal, ce ne sont pas des donnees jeu.

## Code jeu : subsegments
| VRAM | Fichier | Justification |
|---|---|---|
| 0x80000450 | main | ancres c/main.c |
| 0x80008030 | pad | seul candidat aligne compatible (0x80007EF0 reference la .data de main) |
| 0x80009150 | ren_n64 | bourrage nop |
| 0x80011DB0 | game | reste incertain : 0x80011870 et 0x80011898 sont de ren_n64 (D_80052648 n y est lue que par ren_n64) ; reste 0x80011C40 ou 0x80011DB0 (seuls candidats alignes sur 16) |
| 0x80013F60 | camera | seul candidat aligne |
| 0x80017BD0 | displayobj | confirme le 21/12/2026 (0x80017B80 n est appelee que par camera.s et est la seule a lire D_80100522 : elle reste dans camera) |
| 0x80018110 | logos | seul candidat aligne |
| 0x8001A0F0 | menu | bourrage ; un fichier sans assert peut occuper 0x8001A0F0-0x8001AC10 |
| 0x8001FDD0 | shop | bourrage |
| 0x80022C10 | game_80022C10 | bourrage, fichier inconnu (sans assert) |
| 0x80023970 | vehicle | bourrage ; 38 fonctions entre shop et vehicle, probablement plusieurs fichiers sans assert |
| 0x8002B1E0 | ai | bourrage |
| 0x8002C8B0 | race_main | bourrage ; confirme par splat (jtbl_80060BE0 utilisee par 0x8002CB44) |
| 0x80033FD0 | track | bourrage |
| 0x80038550 | math3d | bourrage ; 0x80037C90 pourrait debuter un fichier intermediaire |
| 0x8003C240 | list | confirme le 21/12/2026 (les constantes 0x80060E88-0x80060EA0 prolongent sans trou celles de math3d ; celles de list commencent a 0x80060EC0) |
| 0x8003C6D0 | compress | bourrage |
| 0x8003DD60 | particle | seul candidat aligne |
| 0x8003F7D0 | smallmp3 | bourrage |
| 0x80043F20 | sndmix | bourrage (inclut 0x800446FC-0x80044B80, wrappers DMA/cache) |

## Fonctions identifiees (167)
Tailles et confiance aussi dans `decomp/versions/eu/symbols/symbol_addrs.txt`.

| Adresse | Nom | Objet presume | Confiance |
|---|---|---|---|
| 0x80044B80 | `guMtxF2L` | mtxutil.o | haute |
| 0x80044C18 | `guMtxL2F` | mtxutil.o | haute |
| 0x80044CC0 | `guMtxIdentF` | mtxutil.o | haute |
| 0x80044D10 | `guMtxIdent` | mtxutil.o | haute |
| 0x80044E00 | `guPerspectiveF` | perspective.o | haute |
| 0x80044FB0 | `guPerspective` | perspective.o | haute |
| 0x80045180 | `sinf` | sinf.o | haute |
| 0x80045320 | `osGetCount` | getcount.o | haute |
| 0x80045330 | `osInvalDCache` | invaldcache.o | haute |
| 0x80045440 | `osWritebackDCache` | writebackdcache.o | haute |
| 0x800454C0 | `osWritebackDCacheAll` | writebackdcacheall.o | moyenne |
| 0x800454F0 | `osCreateMesgQueue` | createmesgqueue.o | haute |
| 0x80045520 | `osCreateThread` | createthread.o | haute |
| 0x800455F0 | `osInitialize` | initialize.o | haute |
| 0x80045800 | `osRecvMesg` | recvmesg.o | haute |
| 0x80045930 | `osSendMesg` | sendmesg.o | haute |
| 0x80045A60 | `osSetEventMesg` | seteventmesg.o | moyenne |
| 0x80045AC0 | `osSetThreadPri` | setthreadpri.o | moyenne |
| 0x80045B90 | `osSetTimer` | settimer.o | haute |
| 0x80045C30 | `osStartThread` | startthread.o | moyenne |
| 0x80045D50 | `osStopThread` | stopthread.o | moyenne |
| 0x80045E10 | `osStopTimer` | stoptimer.o | haute |
| 0x80045ED0 | `__osDequeueThread` | thread.o | moyenne |
| 0x80045F10 | `__osTimerServicesInit` | timerintr.o | haute |
| 0x80045F64 | `__osTimerInterrupt` | timerintr.o | moyenne |
| 0x800460A0 | `__osSetTimerIntr` | timerintr.o | moyenne |
| 0x80046100 | `__osInsertTimer` | timerintr.o | moyenne |
| 0x80046210 | `osAiGetLength` | aigetlen.o | haute |
| 0x80046220 | `osAiSetFrequency` | aisetfreq.o | haute |
| 0x80046350 | `osAiSetNextBuffer` | aisetnextbuf.o | haute |
| 0x800463F0 | `osSpTaskLoad` | sptask.o | haute |
| 0x800465FC | `osSpTaskStartGo` | sptask.o | haute |
| 0x80046630 | `osViSetEvent` | visetevent.o | haute |
| 0x80046690 | `osViSetMode` | visetmode.o | haute |
| 0x800466E0 | `osViSetSpecialFeatures` | visetspecial.o | haute |
| 0x80046850 | `osViSetYScale` | visetyscale.o | haute |
| 0x800468A0 | `osViSwapBuffer` | viswapbuf.o | haute |
| 0x800468F0 | `osViBlack` | viblack.o | haute |
| 0x80046950 | `__osSiRawReadIo` | sirawread.o | haute |
| 0x800469E0 | `__osSiRawWriteIo` | sirawwrite.o | haute |
| 0x80046A50 | `osContInit` | controller.o | haute |
| 0x80046BEC | `__osContGetInitData` | controller.o | moyenne |
| 0x80046CA0 | `__osPackRequestData` | controller.o | moyenne |
| 0x80046D60 | `osPiRawReadIo` | pirawread.o | haute |
| 0x80046E00 | `osPiStartDma` | pidma.o | haute |
| 0x80046EB0 | `bcopy` | bcopy.o | haute |
| 0x800471D0 | `bzero` | bzero.o | haute |
| 0x80047270 | `strchr` | string.o | haute |
| 0x800472A8 | `strlen` | string.o | haute |
| 0x800472CC | `memcpy` | string.o | haute |
| 0x80047300 | `sprintf` | sprintf.o | haute |
| 0x80047358 | `proutSprintf` | sprintf.o | haute |
| 0x80047390 | `osSyncPrintf` | syncprintf.o | moyenne |
| 0x800473A4 | `rmonPrintf` | syncprintf.o | faible |
| 0x800473C0 | `osEepromProbe` | eepromprobe.o | haute |
| 0x80047440 | `osEepromRead` | eepromread.o | haute |
| 0x800475D8 | `__osPackEepReadData` | eepromread.o | haute |
| 0x80047660 | `osEepromWrite` | eepromwrite.o | moyenne |
| 0x800477C8 | `__osPackEepWriteData` | eepromwrite.o | moyenne |
| 0x80047870 | `__osEepStatus` | eepromwrite.o | haute |
| 0x80047A10 | `osCreatePiManager` | pimgr.o | haute |
| 0x80047C70 | `osContStartReadData` | contreaddata.o | haute |
| 0x80047CF8 | `osContGetReadData` | contreaddata.o | haute |
| 0x80047D94 | `__osPackReadData` | contreaddata.o | moyenne |
| 0x80047E50 | `__osMotorAccess` | motor.o | moyenne |
| 0x80047F94 | `osMotorInit` | motor.o | moyenne |
| 0x800481E0 | `__osPfsSelectBank` | pfsselectbank.o | moyenne |
| 0x80048250 | `__osSiRawStartDma` | sirawdma.o | haute |
| 0x80048300 | `osCreateViManager` | vimgr.o | haute |
| 0x800484A0 | `viMgrMain` | vimgr.o | moyenne |
| 0x80048640 | `__osViSwapContext` | viswapcontext.o | haute |
| 0x80048950 | `cosf` | cosf.o | haute |
| 0x80048AA0 | `__osException` | exceptasm.o | haute |
| 0x80049014 | `send_mesg` | exceptasm.o | moyenne |
| 0x80049104 | `__osEnqueueAndYield` | exceptasm.o | haute |
| 0x8004920C | `__osEnqueueThread` | exceptasm.o | moyenne |
| 0x80049254 | `__osPopThread` | exceptasm.o | haute |
| 0x80049264 | `__osDispatchThread` | exceptasm.o | haute |
| 0x800493E0 | `__osCleanupThread` | exceptasm.o | haute |
| 0x800493F0 | `__osGetSR` | getsr.o | haute |
| 0x80049400 | `osInvalICache` | invalicache.o | haute |
| 0x80049480 | `__osDisableInt` | interrupt.o | haute |
| 0x800494A0 | `__osRestoreInt` | interrupt.o | haute |
| 0x800494C0 | `osSetIntMask` | setintmask.o | haute |
| 0x80049560 | `__osSetCompare` | setcompare.o | haute |
| 0x80049570 | `__osSetFpcCsr` | setfpccsr.o | haute |
| 0x80049580 | `__osSetSR` | setsr.o | haute |
| 0x80049590 | `osMapTLBRdb` | maptlbrdb.o | moyenne |
| 0x800495F0 | `osDestroyThread` | destroythread.o | haute |
| 0x800496C0 | `osGetThreadPri` | getthreadpri.o | haute |
| 0x800496E0 | `osGetTime` | gettime.o | moyenne |
| 0x80049770 | `osJamMesg` | jammesg.o | haute |
| 0x800498B0 | `osVirtualToPhysical` | virtualtophysical.o | haute |
| 0x80049910 | `__osAiDeviceBusy` | ai.o | moyenne |
| 0x80049930 | `__osSpDeviceBusy` | sp.o | moyenne |
| 0x80049950 | `__osSpSetStatus` | spsetstat.o | moyenne |
| 0x80049960 | `__osSpSetPc` | spsetpc.o | moyenne |
| 0x80049990 | `__osSpRawStartDma` | sprawdma.o | haute |
| 0x80049A90 | `__osViInit` | vi.o | haute |
| 0x80049BA0 | `__osViGetCurrentContext` | vigetcurrcontext.o | moyenne |
| 0x80049BB0 | `__osSiDeviceBusy` | si.o | moyenne |
| 0x80049BD0 | `__osSiCreateAccessQueue` | siacs.o | moyenne |
| 0x80049C24 | `__osSiGetAccess` | siacs.o | haute |
| 0x80049C90 | `__osSiRelAccess` | siacs.o | haute |
| 0x80049CC0 | `osPiRawStartDma` | pirawdma.o | moyenne |
| 0x80049D90 | `osPiGetCmdQueue` | pigetcmdq.o | moyenne |
| 0x80049DB0 | `osEPiRawStartDma` | epirawdma.o | moyenne |
| 0x80049F80 | `__osDevMgrMain` | devmgr.o | haute |
| 0x8004A340 | `__osPiCreateAccessQueue` | piacs.o | moyenne |
| 0x8004A394 | `__osPiGetAccess` | piacs.o | moyenne |
| 0x8004A400 | `__osPiRelAccess` | piacs.o | moyenne |
| 0x8004A430 | `_Printf` | xprintf.o | haute |
| 0x8004A9A0 | `_Putfld` | xprintf.o | moyenne |
| 0x8004AE60 | `__osLeoInterrupt` | leointerrupt.o | moyenne |
| 0x8004B36C | `__osLeoAbnormalResume` | leointerrupt.o | faible |
| 0x8004B43C | `__osLeoResume` | leointerrupt.o | faible |
| 0x8004B4F0 | `__osContRamRead` | contramread.o | moyenne |
| 0x8004B6D0 | `__osContRamWrite` | contramwrite.o | moyenne |
| 0x8004B8D0 | `__osContAddressCrc` | crc.o | moyenne |
| 0x8004B93C | `__osContDataCrc` | crc.o | moyenne |
| 0x8004B9C0 | `__osPfsGetStatus` | pfsgetstatus.o | moyenne |
| 0x8004BAAC | `__osPfsRequestOneChannel` | pfsgetstatus.o | faible |
| 0x8004BB3C | `__osPfsGetOneChannelData` | pfsgetstatus.o | faible |
| 0x8004BBC0 | `__osProbeTLB` | probetlb.o | haute |
| 0x8004BC80 | `__osResetGlobalIntMask` | resetglobalintmask.o | moyenne |
| 0x8004BCD0 | `__osSetGlobalIntMask` | setglobalintmask.o | moyenne |
| 0x8004BD10 | `osYieldThread` | yieldthread.o | moyenne |
| 0x8004BD60 | `osPfsIsPlug` | pfsisplug.o | moyenne |
| 0x8004BEDC | `__osPfsRequestData` | pfsisplug.o | faible |
| 0x8004BF80 | `__osPfsGetInitData` | pfsisplug.o | faible |
| 0x8004C040 | `osEPiRawReadIo` | epirawread.o | haute |
| 0x8004C1D0 | `osEPiRawWriteIo` | epirawwrite.o | moyenne |
| 0x8004C320 | `_Litob` | xlitob.o | haute |
| 0x8004C570 | `_Ldtob` | xldtob.o | haute |
| 0x8004C9B0 | `_Ldunscale` | xldtob.o | moyenne |
| 0x8004CA48 | `_Genld` | xldtob.o | moyenne |
| 0x8004CFF0 | `osLeoDiskInit` | leodiskinit.o | moyenne |
| 0x8004D0B0 | `__osSumcalc` | contpfs.o | moyenne |
| 0x8004D0E4 | `__osIdCheckSum` | contpfs.o | moyenne |
| 0x8004D128 | `__osRepairPackId` | contpfs.o | faible |
| 0x8004D414 | `__osCheckPackId` | contpfs.o | faible |
| 0x8004D578 | `__osGetId` | contpfs.o | faible |
| 0x8004D744 | `__osCheckId` | contpfs.o | faible |
| 0x8004D7FC | `__osPfsRWInode` | contpfs.o | faible |
| 0x8004DB40 | `bcmp` | bcmp.o | moyenne |
| 0x8004DC50 | `ldiv` | ldiv.o | haute |
| 0x8004DCD4 | `lldiv` | ldiv.o | haute |
| 0x8004DE98 | `fmod` | fmod.o | moyenne |
| 0x8004DEF4 | `ceil` | fmod.o | moyenne |
| 0x8004DF70 | `floor` | fmod.o | moyenne |
| 0x8004DFF0 | `memset` | memset.o | haute |
| 0x8004E0C0 | `pow` | pow.o | haute |
| 0x8004E430 | `sin` | pow.o | moyenne |
| 0x8004E510 | `cos` | pow.o | moyenne |
| 0x8004E5A8 | `tan` | pow.o | moyenne |
| 0x8004E680 | `sqrt` | sqrt.o | haute |
| 0x8004E914 | `__muldi3` | muldi3.o | moyenne |
| 0x8004EB10 | `__divdi3` | divdi3.o | moyenne |
| 0x8004EBC0 | `__moddi3` | divdi3.o | moyenne |
| 0x8004EC80 | `__udivdi3` | udivdi3.o | moyenne |
| 0x8004ECA0 | `__umoddi3` | umoddi3.o | moyenne |
| 0x8004F000 | `exp` | exp.o | moyenne |
| 0x8004F280 | `log` | log.o | moyenne |
| 0x8004F368 | `log10` | log.o | faible |
| 0x8004F390 | `matherr` | log.o | moyenne |
| 0x8004F3A0 | `ldexp` | ldexp.o | faible |
| 0x8004F450 | `frexp` | frexp.o | moyenne |

Non nommees dans les zones bibliotheque (11) : `func_80047BB0` (pimgr.o, lit PI_BSD_DOM1/2 0xA4600014-0x30
et remplit deux OSPiHandle ; absent du 2.0I standard), `func_8004DE10` (troncature double, utilisee par
fmod/ceil/floor), `func_8004E090` (memset(dst, val, len) avec arguments permutes), `func_8004E210`
(reduction d'argument trig, table 2/pi 0x8005EEC0), `func_8004E8A0` (construit la struct exception, appelle
matherr, positionne errno 33/34 a 0x800F8390), `func_8004E948` / `func_8004EA44` (division 64 bits non
signee, diviseur 64 / 32 bits), `func_8004ECE0` / `func_8004EE00` / `func_8004EF00` / `func_8004F190`
(aides flottantes de exp/log/trig, constante 2^60).

## Remarques libultra
- Presence de libultra **sans** assert classique mais avec appels a `func_800093E0` (assert du jeu, ren_n64)
  dans les fonctions *Raw* : variante debug/assert de la lib (ou lib reconstruite par l'editeur).
- Modules hors 2.0I strict : motor (`__osMotorAccess`, `osMotorInit`), `pfsselectbank` dans un objet separe,
  64DD (`osLeoDiskInit`, `__osLeoInterrupt`) tire par devmgr. Le noyau correspond a 2.0I (en-tete 0x1449).
- Ordre d'objets non alphabetique : ordre d'extraction de l'archive par ld (normal).
- Le runtime 64 bits (`__divdi3`...) et la libm sont en assembleur style SN Systems (`$t9` comme temporaire,
  `xor r,r,r`) : libsn probable plutot que libgcc GCC. Compilateur SN64/GCC a confirmer.

## Limites
- Identification sans binaire de reference : les noms « moyenne/faible » (surtout contpfs, leointerrupt,
  pfsisplug, sin/cos/tan, ldexp/log10) sont a confirmer par comparaison avec une libgultra 2.0I.
- Frontieres jeu marquees INCERTAIN ; fichiers sans assert non separes (shop->vehicle, logos->menu,
  track->math3d).
- Fichiers perimes laisses en place (non supprimes, regle CLAUDE.md) : `decomp/versions/eu/asm/1050.s`,
  `asm/data/526A0.data.s`, `asm/data/60690.rodata.s` (sorties de la passe 1, plus referencees par le script ld).
- Sauvegarde de l'ancienne config dans le scratchpad de session uniquement (pas dans le depot).

## Prochaines etapes
1. Confirmer les noms par signature (n64sym ou comparaison avec une libgultra 2.0I extraite d'un SDK possede).
2. Nommer les donnees libultra (`osViModeTable`, `__osRunQueue`, `__osActiveQueue`, `__osContPifRam`...)
   et les variables bss associees.
3. Generer l'ELF (build splat + ld) pour N64Recomp ; lister les fonctions libultra a remplacer par le runtime
   (N64ModernRuntime) dans le TOML.
