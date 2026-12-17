# Compression des ressources - Top Gear Overdrive (Europe, NRCP rev 0)

Outil : `decomp/tools/tgo_decompress.py` (Python 3, aucune dependance).
Analyse faite sur une copie de `decomp/versions/eu/asm/` (snapshot), sans modifier splat.yaml ni symbol_addrs.txt.

## 1. Routines (adresses VRAM EU)

| Adresse | Nom propose | Role |
|---|---|---|
| 0x8003CF18 | `decompress` (compress.c) | `void decompress(u8 *dst, u32 romSrc)` ; dst et src alignes sur 8 (asserts l.0x12B/0x12C) |
| 0x8003C868 | `huff_build_tree` | lit les frequences dans le flux et construit l'arbre de Huffman (tas binaire) |
| 0x8003C784 | `huff_init_tree` | `(tree, min, max, escBits, freqBits, nodeBuf)` -> renvoie nodeBuf + (max-min)*4+4 |
| 0x8003C7B4 | `huff_heap_siftdown` | `(heap, i, n, freq)` tas min sur freq[] |
| 0x8003C6EC | `huff_build_lut` | table de prefixes 6 bits (noeud + profondeur) |
| 0x8003C6D0 | `bit_length` | nombre de bits significatifs de n |
| 0x80007570 | `rom_dma_copy` | `(dst, rom, len)` DMA PI synchrone (utilise au boot pour les 4 tables) |
| 0x80006xxx (fonction contenant 0x800061B4-0x800065A4) | `res_load` | chargeur de ressources (type 0..3), appelle decompress puis reloge |
| 0x80046E00 | osPiStartDma (probable) | args (mb, pri, dir, devAddr, vAddr, size, mq) |
| 0x80045800 | osRecvMesg (probable) | |
| 0x800454F0 | osCreateMesgQueue (probable) | |
| 0x80045330 | osInvalDCache | cache 0x11/0x15 |
| 0x80045440 | osWritebackDCache | cache 0x19 |
| 0x80049400 | osInvalICache | cache 0x10/0x00, appele uniquement depuis osInitialize (0x8004570C) |
| 0x800093E0 | assert / `__assert(file, "EX", line)` | chaines "EX" + "c/compress.c" (0x80060ED0/D4) |

Variables : D_800EAD78[2] = 2 tampons DMA de 0x200 o (pile, alignes 64), D_8005B5B0 = tampon courant,
D_800EAD80 = position bit dans le tampon (0..0x1000), D_800EAD84 = prochaine adresse ROM,
D_800EAD88 = arbre longueurs, D_800EAE60 = arbre distances, D_800EAD40/D_800EAD60 = file/IO msg DMA.
D_8005DA4C != 0 -> appel de func_80001520 a chaque symbole (yield/callback, sans effet sur les donnees).

Structure arbre (0xD4 o) : `+0 nodes* (decale de -n*4) ; +4 max ; +8 min ; +C escBits(s16) ; +E freqBits(s16) ;
+10 root(s16) ; +12 lut_node[64](s16) ; +92 lut_len[64](s8)`.

## 2. Format

Pas d'en-tete magic. Le flux est une suite de bits **MSB first**, lu par blocs DMA de 0x200 octets
(double buffering) a partir de l'adresse ROM de la ressource : c'est un flux contigu.

```
u22  size                      // taille decompressee
tree L = huff(min=0, max=0x200, escBits=0, freqBits=9)    // n = 0x202 symboles
tree D = huff(min=0, max=0x800, escBits=0, freqBits=9)    // n = 0x802 symboles
corps : jusqu'a out == size
```

Lecture d'un arbre (func_8003C868), n = max - min + 2 (le symbole n-1 = echappement) :
```c
count = getbits(bit_length(n));          // 10 bits pour L, 12 bits pour D
for (i = 0; i < count; i++) { freq[i] = getbits(freqBits); if (freq[i]) heap[hn++] = i; }
for (; i < n; i++) freq[i] = 0;
for (i = 0; hn < 2; i++) if (!freq[i]) { heap[hn++] = i; freq[i] = 1; }
for (i = hn/2; i >= 0; i--) siftdown(heap, i, hn, freq);
k = 0;
while (hn >= 2) {                         // Huffman classique, departage par le tas
    a = heap[0]; heap[0] = heap[--hn]; siftdown(heap, 0, hn, freq);
    b = heap[0];
    node[n+k] = { left = a /*bit 0*/, right = b /*bit 1*/ };
    freq[n+k] = freq[a] + freq[b]; freq[a] = freq[b] = 0;
    heap[0] = n+k; k++; siftdown(heap, 0, hn, freq);
}
root = n + k - 1;
// siftdown : enfant c=2i+1 ; si c<n-1 && freq[heap[c+1]] < freq[heap[c]] alors c++ ;
//            descend tant que freq[heap[c]] < freq[x] (strict).
```
Le departage des egalites doit etre reproduit a l'identique (sinon arbre different) : c'est le cas dans l'outil.

Corps (func_8003CF18) :
```c
while (out < size) {
    len = decode(L);                       // symbole n-1 -> getbits(escBits)=0 -> litteral
    if (len == 0) { *dst++ = getbits(8); out++; continue; }
    dist = decode(D) + 1;                  // 1..0x801 (echappement -> 1)
    if (dist != 0x800) for (i = 0; i < len; i++, dst++) *dst = dst[-dist];   // recouvrement autorise
    /* dist == 0x800 : AUCUNE ecriture, dst += len (octets existants conserves) */
    dst += (dist == 0x800) ? len : 0; out += len;
}
```
LZ77 : longueurs 1..0x200, fenetre 0x7FF octets, litteraux bruts sur 8 bits (non codes Huffman).

Decodage d'un symbole : si position dans le bloc < 0xFC0 bits, chemin rapide (fenetre de 24 bits lue en 4 octets,
LUT 6 bits puis descente bit a bit dans la fenetre ; codes > 24 bits impossibles sur ce chemin) ;
sinon descente bit a bit avec rechargement DMA. L'outil reproduit les deux chemins (bloc = 0x1000 bits depuis le
debut de la ressource).

### Ressources "delta" (table 3)
Le chargeur type 3 (0x80006490) lit `link` (+4 de l'entree) : si != -1, il decompresse d'abord l'entree `link`
dans le meme tampon (D_801021CC), puis l'entree courante par-dessus. Les references dist == 0x800 servent alors
de "saut" (on garde la base). Concerne t3[9] (link 4) et t3[11] (link 1) : 2350 / 2400 sauts. L'outil
initialise la sortie avec la base dans ce cas (`_base_of`).

## 3. Tables de fichiers

Entrees 16 o `{u32 0, s32 link, u32 offset, u32 size}` ; offset relatif a la base de banque, size = taille decompressee.

| Table ROM | RAM | Base | Type chargeur | Entrees | Assert taille max |
|---|---|---|---|---|---|
| 0x622E0 | 0x800FD8C0 | 0x062630 | 1 | 7 | 0x8B28F / 0xBDF0F |
| 0x62350 | 0x80101FC0 | 0x15F210 | 0 | 16 | 0x18510 |
| 0x62450 | 0x80116CC0 | 0x1DA4C0 | 2 | 18 | 0x2722B |
| 0x62570 | 0x80129880 | 0x284730 | 3 | 12 | 0x108163 |

Correction de la note splat : table3 n'a pas d'offsets absolus ; ils sont relatifs a 0x284730 comme les autres
(0x443A98 + 0x284730 = 0x6C81C8).

Hors tables :
- 0x70AF20-0xBC8330 : musique MP3 brute (non compressee), table d'offsets en .data a 0x8005CF3C
  (0x70AF20, 0x7D2940, 0x8991F0, 0x960C60, 0xA2E470, 0xB24710, ...), streamee par func_8003F7FC/F904.
- 0xBC8330 : banque d'effets sonores, en-tete 0x1A4 o lu en DMA direct (func_80044AB8), echantillons streames
  par func_80043F20. Non compressee.

## 4. Validation (53/53 entrees)

`py decomp/tools/tgo_decompress.py "baserom/Top Gear Overdrive (Europe).z64" --all` (~10 s) :
- taille decodee (22 bits) == taille de la table pour les 53 entrees ;
- fin du flux compresse + padding (< 8 o) == debut de l'entree suivante pour toutes les entrees (flux contigus
  0x62630 -> 0x70AF14) : le decodeur consomme exactement le bon nombre de bits ;
- asserts du jeu respectes (freq != 0, freq[b] >= freq[a]) ; aucune distance hors fenetre ;
- tables 0/1/2 : chaque ressource commence par un tableau de descripteurs de 0x1C o (octet 0 = type 0..4,
  u16 +2 = nombre, +0x18 = offset reloge par res_load) ; 41/41 fichiers coherents (types < 5, offsets < taille).
  Les descripteurs contiennent des flottants (spheres englobantes probables).
- Pas de display lists F3DEX2 precompilees (0 G_ENDDL) : les DL sont construites a l'execution (ren_n64.c).

| Entree | ROM | csize | dsize | Contenu (provisoire) |
|---|---|---|---|---|
| t0[0..6] | 0x062630.. | 0x5CA5-0x5566D | 0xBF58-0x96078 | type 3/1/4, textures + modeles (0x858 0200 recurrent) ; t0[2] = 594 descripteurs |
| t1[0..15] | 0x15F210.. | 0x26E8-0xB1B1 | 0x6940-0x18510 | 3 descripteurs (1 type1 + 2 type2) : vehicules probables ; t1[15] = 67 descripteurs |
| t2[0..17] | 0x1DA4C0.. | 0xD25-0xEE45 | 0x728-0x27218 | 1 descripteur, ~0x26000 o : donnees de piste/decor probables (t2[12] : 0x728 o, csize > dsize) |
| t3[0..11] | 0x284730.. | 0x12172-0x9051A | 0x421F8-0x1077C8 | grosses ressources (~1 Mo) chargees en D_801021CC puis func_80033FD0 (+0x4014/+0x4018) : pistes ; t3[9], t3[11] = deltas de t3[4], t3[1] |

Inventaire complet (sortie de l'outil) : relancer avec `--all --list`.

## 5. Overlays de code : NON

- Scan de toutes les ressources decompressees (12,4 Mo) : **0 `jr $ra` (0x03E00008)**, 0 paire
  `addiu sp,sp,-X` + `sw ra` (le .text principal contient 675 `jr ra` sur 0x4F060 o). Les quelques mots
  0xAFBFxxxx / 0x27BDxxxx trouves sont isoles (donnees).
- osInvalICache (0x80049400) n'est appele que par osInitialize (0x8004570C) : aucun chargement dynamique de code.
- Appelants de osPiStartDma (0x80046E00) : rom_dma_copy (boot, tables), decompress/huff (ressources),
  MP3 (0x8003F7FC/F904), SFX (0x80043F20/0x80044AB8). Aucun ne charge du code.
- MP3 et banque SFX : donnees audio.

Conclusion pour N64Recomp : tout le code CPU est dans le segment statique `main` (0x80000450-0x8004F4B0) ;
aucune section relocatable/overlay a declarer.

## 6. Noms de fonctions proposes (non ecrits dans symbol_addrs.txt)
decompress 0x8003CF18, huff_build_tree 0x8003C868, huff_init_tree 0x8003C784, huff_heap_siftdown 0x8003C7B4,
huff_build_lut 0x8003C6EC, bit_length 0x8003C6D0, rom_dma_copy 0x80007570, osInvalICache 0x80049400,
osInvalDCache 0x80045330, osWritebackDCache 0x80045440, osPiStartDma? 0x80046E00, osRecvMesg? 0x80045800,
osCreateMesgQueue? 0x800454F0, assert 0x800093E0, mp3_stream? 0x8003F7FC/0x8003F904, sfx_init? 0x80044AB8.
