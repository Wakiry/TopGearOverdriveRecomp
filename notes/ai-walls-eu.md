# Adversaires dans les murs (bug ouvert)

Signalé par l'utilisateur le 20/12/2026, en écran large : parfois, des adversaires foncent dans les murs dans les virages.
**Conclusion (mesurée le 20/12/2026) : l'écran large 16:9 n'y est pour rien, le jeu le fait aussi en 4:3.** Cause exacte des chocs
non démontrée.

## Ce que fait le jeu (lu dans le code)
- voiture+0x70 = 1 (« cachée ») si aucune vue ne la voit ou si elle est à plus de 2880 unités (seuil² `D_801026F0`, posé en
  0x8002CE70 ; 4800 si `D_800FC950` vaut 2, 3 ou 4). Calcul : `func_8002B278`, 0x8002B680-0x8002B7E8.
- Cachée : elle avance en ligne droite de noeud en noeud, sans collision avec les murs ni les voitures (0x8002C550,
  0x80024370), braquage +0x68 figé (0x8002C258), visibilité retestée 1 tick sur 8.
- De retour en vue : physique et collisions reprennent avec ce braquage périmé. Aucun test de mur trouvé dans le code de l'IA.
- Hypothèse : ces retours en vue provoquent les chocs, y compris dans le jeu d'origine en 4:3.

## Lien avec l'écran large
- Écarté en 16:9 par la mesure (ci-dessous), en accord avec le code : nos hooks 0x8002C804/0x8002C80C redonnent l'angle d'origine à ce test et restaurent
  les normales ; aucune autre donnée du rendu relue par l'IA ou la physique n'a été trouvée.
- Le 16:9 montre en revanche plus de voitures. Calcul (fov 70) : une voiture visible n'est hors de l'angle d'origine
  qu'au-delà d'environ 3220 unités en 16:9, donc déjà « cachée » par la distance ; en 21:9, dès environ 1250.

## Mesure (version instrumentée temporaire, retirée)
Voiture du joueur conduite par l'IA du jeu ; relevé de chaque voiture à chaque tick (25/s) et de chaque contact avec un mur.
- Le jeu est déterministe : deux courses dont le relevé commence au même tick se déroulent à l'identique. Un tick d'écart
  suffit à changer la suite (premier écart après 4 à 8 s).
- 4:3 contre 16:9, départs alignés : position, vitesse, braquage et visibilité des 12 voitures strictement identiques.
  Piste 9 : 5 272 ticks (1 choc). Piste 20 : 3 290 ticks (6 chocs, les mêmes dans les deux formats).
- Piste 5 : pas de paire 4:3/16:9 alignée obtenue ; chocs présents dans les deux formats.
- Six pistes, 210 s par course, départs non alignés : 12 chocs en 4:3, 20 en 16:9. Écart dû au décalage de départ autant
  qu'on puisse en juger : sur la piste 20, de 2 à 11 chocs en 130 s selon le tick de départ, à format égal ou non.
- Pistes les plus touchées : 20 et 5. Aucun choc d'adversaire sur 0 et 14.
- L'hypothèse du retour en vue n'explique pas l'essentiel : 7 chocs sur 32 dans les 15 ticks qui suivent.
- Non mesuré : 21:9, plusieurs joueurs, conduite humaine.

## Si on veut l'améliorer
Ce serait modifier la conduite du jeu d'origine (option séparée). Première étape : trouver pourquoi l'IA tape aux mêmes
endroits (noeuds 3, 28, 68, 80 et 84 de la piste 20).
