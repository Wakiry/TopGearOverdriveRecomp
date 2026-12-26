# Exécutable unique EU + US + JP (25/12/2026)

`build/bin/TopGearOverdriveRecomp.exe` contient les trois versions recompilées ; la région suit le SHA-1 de la ROM. Build : 0 erreur.
Avertissements restants : `getenv` déprécié (`widescreen.cpp`, `platform_sdl.cpp`), déjà présents. Aucun avertissement désactivé.

## Architecture
- `CMakeLists.txt` : `TGO_VERSIONS` vaut `eu;us;jp` par défaut (ordre de préférence). Un cache existant garde `eu` : passer
  `-DTGO_VERSIONS="eu;us;jp"` une fois. Cible unique `tgo_game` (ex `tgo_eu`), même nom d'exe : `package.py` n'a pas changé.
  - `tgo_recomp_<ver>` et `tgo_version_<ver>` reçoivent `/FI generated/prefix.h`. `gen_prefix.py` est relancé quand le C généré ou le
    script change ; s'il échoue, le build s'arrête. Python 3 devient obligatoire (erreur claire à la configuration).
- `src/game_version.hpp`, `src/versions/versions.cpp` : registre, `identify_rom` (SHA-1), `set_active_version`.
- `src/versions/{us,jp}/version_*.cpp` : `tgo.us` / `tgo.jp`, `osTvType` 1, 60 Hz. EU inchangé (`tgo.eu`, 0, 50 Hz). Les XXH3 sont bons :
  librecomp les recalcule et accepte les trois ROM.
- `src/game_addresses.def` : 46 adresses par région, seule table d'adresses du jeu dans `src/`. `tools/check_addresses.py` la compare à
  `eu_map.tsv` et refuse toute autre adresse en dur (0 erreur). Restent dans `src/` : 0x80000300 (`osTvType`) et le début du code
  0x80000450, communs aux trois versions.
- Choix de la ROM : ligne de commande, sinon ROM enregistrée, sinon `baserom/` (EU, US, JP). librecomp n'est informé qu'après le launcher.
- Launcher : région affichée, liste des régions si plusieurs ROM sont trouvées, message de refus et noms de régions en 9 langues.
  Avec `--game`, la ROM imposée est affichée et ne remplace pas le choix enregistré (avant, l'ancien choix pouvait s'afficher à sa place).
- Cadence d'origine affichée : « 25 en course » (EU) ou « 30 » (US/JP), dans le launcher et le menu en jeu.

## Vérifié dans les ROM
- `view_planes` (confiance « moyenne ») : `game_sphere_in_view` lit les plans à `cameras - 0xF4` dans les trois versions ; adresses confirmées.
- Viewports, scissors, table des démos et courses 1 des saisons 1 et 6 : octets identiques. Les rectangles de `widescreen.cpp` valent donc partout.
- hStart : 0x80..0x300 (EU), 0x6C..0x2EC (US/JP). Le code masque avec la valeur de fin lue en mémoire et RT64 accepte une fin >= 0x2EC.

## Mesures (`--timing-log`, 130 s sans entrée, une ROM à la fois)
| | VI/s | minuterie du jeu / temps réel | images du jeu/s en course | affichées/s | audio | sortie |
|---|---|---|---|---|---|---|
| EU | 50,00 | 85,00 / 85,00 s | 25 | 60 | 22 049 éch./s | 0 |
| US | 60,00 | 89,83 / 90,00 s | 30 | 60 | 22 049 éch./s | 0 |
| JP | 60,00 | 89,83 / 90,00 s | 30 | 60 | 22 044 éch./s | 0 |

`--framerate original` en US : 30 images/s.
**Limite** : les trois jeux lancés en même temps (son factice), EU et JP ralentissent (48,4 et 57,5 VI/s ; US 60,0). Comportement sous charge
non comparé à l'ancien exe ; l'extraction, qui lance plusieurs instances, y est exposée.

## Essais en jeu automatiques
| Essai | US | JP |
|---|---|---|
| Menus, entrée de Car Select, démo | ok | menu, démo ok ; Car Select vu seulement à 2 joueurs (planche non examinée) |
| Départ à 1 joueur, conduite 40 s, étincelles, compteurs aux bords (mph / km/h) | ok | ok |
| Départ à 2 joueurs, écran large (voitures à l'arrêt) | ok | ok |
| `--extract-task demo5` (pluie), `demo18` (neige), `course0` (arrivée, boutique) | code 0 | code 0 |

- `course0` force l'arrivée en mémoire (numéro de tour) : **aucune course de trois tours n'a été jouée en entier**.
- Images examinées : pluie US et JP, neige JP, arrivée US et JP, boutique JP. 3-4 joueurs, Vulkan et vibrations : non testés en US/JP.
- Launcher piloté au clavier : passage à USA puis Jouer (ROM enregistrée), ROM enregistrée relue, `--game` JP. La souris n'a pas été testée.
- ROM `.v64` reconnue ; fichier non N64 et ROM tronquée refusés (code 1, les trois SHA-1 attendus sont affichés).
- Sauvegardes séparées : `saves/tgo.eu.bin`, `tgo.us.bin`, `tgo.jp.bin`.

## Relevé au passage, non corrigé
- `extract.cpp` lit la ROM sans la convertir : l'extraction depuis un `.v64` ou `.n64` échouera (à traiter avec le pack incrémental).
- `tools/latency/run_latency.py` et `visual_check.py` tiennent B comme accélérateur ; avec les réglages par défaut c'est le frein (EU aussi),
  l'accélérateur est A. Ils peuvent aussi écrire `attach` avant que le jeu lise le fichier : attendre « commandes lues ».
- `tools/textures/extract_all.py` (ancien script) garde les adresses EU.
- CLAUDE.md cite encore la cible `tgo_eu` et un seul TOML.

Journaux et scripts d'essai (non versionnés) : `build/multi-test/`, `build/latency/shots/{multi,drive}_*`.
