# Correctifs du runtime : statut AI et arrêt des threads du jeu (18/12/2026)

Fork `external/N64ModernRuntime`, branche `tgo-fixes` (commits 3befe19 pour A, 0bb5710 pour B). Diffs :
- `notes/patches/n64modernruntime-ai-status.diff` (A)
- `notes/patches/n64modernruntime-thread-join.diff` (B)

Les deux diffs sont indépendants (chacun s'applique seul en inverse sur l'arbre courant).

## A. osAiGetStatus et FIFO AI

### Analyse de func_8003FABC (smallmp3.s, thread audio)
```
osWritebackDCache(buf[D_8005CF7C], 0x900)
if (osAiSetNextBuffer(buf, 0x900) == -1) assert(.., 0xB4)
osRecvMesg(&D_800F86A8 /*file AI*/, NULL, NOBLOCK)     ; purge un message AI
if (osAiGetStatus() & 0x80000000)                      ; FIFO pleine
    osRecvMesg(&D_800F86A8, NULL, BLOCK)               ; attend l'interruption AI
if (osAiGetStatus() & 0x80000000) assert(.., 0xB9)     ; doit être libre après l'interruption
D_8005CF7C ^= 1 ; osStopTimer ; osSetTimer(0xC8458 cycles ≈ 17,5 ms, one-shot, D_80102A20)
osSetThreadPri(0, D_800F25C0) ; if (D_8005DA4C) osStopThread(0)
```
- Tampon : 0x900 octets = 576 trames stéréo s16 = 26,1 ms à 22 050 Hz.
- Le minuteur relance la production après 17,5 ms : le jeu produit plus vite que la lecture et
  compte sur FULL + l'interruption AI pour se caler. Après l'interruption, la FIFO **doit** avoir
  une place libre (sinon assert 0xB9, qui fait `osSyncPrintf` puis une boucle infinie).
- Sur console (cf. ares) : FIFO à 2 entrées ; l'interruption AI est levée à chaque début de
  lecture d'un tampon (écriture dans une FIFO vide, ou fin du tampon courant avec un suivant) ;
  `osAiSetNextBuffer` renvoie -1 si la FIFO est pleine.

### Cause du contournement précédent
- `osAiGetStatus_recomp` renvoyait 0 → jamais plein → production sans fin.
- Les messages AI partaient à chaque VI (events.cpp) et pas à la fin d'un tampon → après une
  interruption, la FIFO pouvait encore être pleine → assert 0xB9. D'où les 2 hooks TOML.

### Conception (générique, `ultramodern/src/audio.cpp`)
- Modèle de FIFO AI : chaque tampon reçu par `queue_audio_buffer` est ajouté avec son décalage de
  fin dans le flux cumulé d'octets envoyés à l'hôte.
- Octets consommés par l'hôte = total envoyé − `get_frames_remaining() * 4`. Un tampon sort de la
  FIFO quand ce décalage est dépassé.
- Garde-fou : un tampon reste en tête au moins 50 % de sa durée nominale (100 % si l'hôte ne
  fournit pas `get_frames_remaining`). Ça évite une production sans limite si l'hôte vide sa file
  instantanément (pas de périphérique audio). En fonctionnement normal, ce garde-fou ne joue pas :
  SDL lit par blocs de 512 trames < 576.
- Interruption AI (`ultramodern::send_ai_message`, events.cpp) envoyée à chaque début de lecture :
  tampon ajouté à une FIFO vide, ou tampon de tête retiré alors qu'un autre suit.
- `get_ai_status()` : bit 31 FULL si ≥ 2 tampons, bit 30 BUSY si ≥ 1.
  `osAiGetStatus_recomp` (librecomp/src/ai.cpp) renvoie cette valeur.
- Nouveau thread « AI Thread » (events.cpp) : appelle `update_ai_fifo()` toutes les 1 ms ; il est
  joint dans `join_event_threads`.
- **Le message AI à chaque VI est supprimé** (comportement console). À surveiller si le fork sert à
  un autre jeu qui en dépendrait.
- `osAiSetNextBuffer_recomp` accepte toujours le tampon (renvoie 0 même si plein, pas de -1),
  par prudence. `osAiGetLength_recomp` est inchangé.

### Projet
- `recomp/versions/eu/tgo_eu.toml` : les 2 hooks (0x8003FB5C, 0x8003FB78) sont retirés et remplacés
  par un commentaire. J'ai ajouté un hook de diagnostic au début de `assert` (0x800093E0), qui
  appelle `tgo_game_assert` : il journalise la ligne et l'appelant, sans changer le comportement.
- `src/platform_sdl.cpp` :
  - `tgo_ai_status`, `get_frames_remaining_for_ai` et `ai_fifo_full_frames`, devenus inutiles, ont été
    supprimés le 19/12/2026.
  - Ajout de `tgo_game_assert`.
  - `--timing-log` affiche en plus `sdlq=` (trames en attente dans la file SDL) et `ai=`
    (statut AI >> 28 : C = plein, 4 = un tampon).

### Mesures
Démo de 95 s (`--timing-log --quit-after 95000`, log `notes/logs/ai-fix-demo95.log`) :
- Échantillons : 4 101 120 entre t=1,013 et t=94,014 s → **44 098 éch./s** (22 050 Hz stéréo).
- VI : 4 702 en 94,014 s → **50,0 VI/s**.
- Latence : `sdlq` entre 128 et 1 152 trames (5,8 à 52 ms, sans compter le tampon du
  périphérique WASAPI), stable sur 95 s → aucune fuite. 3 621 tampons de 1 152 échantillons en 95 s, soit 1 tampon par 26 ms.
- `assert du jeu` : 0 occurrence (ni 0xB4 ni 0xB9) sur l'ensemble des lancements (A et B).
- `--null-renderer` 30 s (`notes/logs/ai-fix-null30.log`) : 50 VI/s, 44 100 éch./s, sortie 0.

## B. Arrêt des threads du jeu avant libération de la RDRAM

### Existant
- Threads du jeu : un `std::thread` par `osCreateThread`, ordonnancés de façon coopérative
  (sémaphore `running` par contexte). Sortie normale : l'exception `thread_terminated` remonte
  jusqu'à `_thread_func`, puis `cleanup_thread` → thread cleaner (join + delete).
- À l'arrêt, rien ne réveillait les threads bloqués (`running.wait()`, `pause_self` en
  `wait_dequeue` infini) ; le thread cleaner s'arrêtait sur `exited` sans traiter sa file. Les threads
  étaient donc tués par la sortie du processus, éventuellement après `VirtualFree(rdram)`.

### Conception (`ultramodern/src/threads.cpp`, `scheduling.cpp`, `mesgqueue.cpp`, `librecomp/src/recomp.cpp`)
- Registre des contexts vivants (`live_threads`, map context → OSId) : ajout dans
  `osCreateThread`, retrait dans `cleanup_thread` (dernière action du thread hôte).
- `ultramodern::throw_if_quitting()` : lève `thread_terminated` si `exited` est vrai et que le
  thread courant est un thread du jeu. Points de contrôle :
  - après chaque réveil (`wait_for_resumed`) ;
  - à l'entrée de `run_next_thread`, `resume_thread_and_wait` et `check_running_queue` (donc tout
    appel libultra) ;
  - dans `wait_for_external_message` (attente découpée en 10 ms ; c'est le cas de `pause_self`,
    thread idle, et de l'`assert` du jeu, dont la boucle infinie est traduite en `pause_self`) ;
  - dans `wait_for_external_message_timed` (`yield_self_1ms`, attentes actives).
- Fin de `_thread_func` : à l'arrêt, on ne relance pas l'ordonnanceur (les autres contexts peuvent
  déjà être détruits).
- `ultramodern::join_game_threads(timeout)` :
  1. re-signale toutes les 2 ms les contexts encore enregistrés, jusqu'à ce que le registre soit
     vide ou le délai écoulé ;
  2. joint le thread cleaner ;
  3. joint et libère les contexts restant dans sa file.
  - Une ligne `[Thread] N game thread(s) joined in X ms` est journalisée.
  - En cas de dépassement, les ids des threads restants sont journalisés et la fonction renvoie false.
- `recomp::start` : `game_thread.join()` → `join_game_threads(5 s)` → joins ultramodern. **Si
  dépassement, la RDRAM n'est pas libérée** (message `[Recomp] ...`, libération à la fin du
  processus). `join_thread_cleaner_thread` est rendu idempotent.

### Lancements (log `notes/logs/thread-join-runs.log`, détails `notes/logs/tj_runN.log`)
| # | --quit-after (ms) | Mode | Code | Durée réelle | Threads joints |
|---|---|---|---|---|---|
| 1 | 2000 | RT64 | 0 | n.m. | 10 en 5 ms |
| 2 | 2000 | null-renderer | 0 | n.m. | 10 en 3 ms |
| 3 | 1000 | RT64 | 0 | n.m. | 10 en 7 ms |
| 4 | 3500 | RT64 | 0 | n.m. | 10 en 9 ms |
| 5 | 5000 | RT64 | 0 | n.m. | 10 en 5 ms |
| 6 | 8000 | RT64 | 0 | n.m. | 10 en 8 ms |
| 7 | 12000 | RT64 | 0 | n.m. | 10 en 6 ms |
| 8 | 20000 | RT64 | 0 | n.m. | 10 en 2 ms |
| 9 | 30000 | null-renderer | 0 | n.m. | 10 en 5 ms |
| 10 | 45000 | RT64 | 0 | n.m. | 10 en 6 ms |
| 11 | 62000 | RT64 (course démo) | 0 | 62,31 s | 10 en 5 ms |
| 12 | 70000 | RT64 (course démo) | 0 | 70,30 s | 10 en 6 ms |
| 13 | 65000 | null-renderer (course démo) | 0 | 65,23 s | 10 en 6 ms |
| 14 | 2500 | RT64 | 0 | 2,79 s | 10 en 6 ms |
| 15 | 90000 | RT64 (course démo) | 0 | 90,31 s | 10 en 7 ms |

n.m. = non mesuré (`bc` absent dans Git Bash pour les 10 premiers ; le `timeout` de garde à
durée + 40 s n'a jamais déclenché). Hors tableau : 95 s RT64 et 30 s null-renderer (A), code 0.
Aucun dépassement du délai de 5 s, aucun blocage.

## Points ouverts
- Un thread qui boucle dans du code de jeu sans aucun appel libultra ni `yield` ne peut pas être
  arrêté. Dans ce cas, le délai de 5 s se déclenche et la RDRAM est conservée (journalisé).
- Le message AI n'est plus envoyé à chaque VI. Le comportement est donc plus proche de la console,
  mais il diffère de l'amont ultramodern (à signaler si une PR est proposée).

## C. Thread du jeu qui ne rappelle jamais libultra (21/12/2026)

Diff : `notes/patches/n64modernruntime-stuck-threads.diff` (fork `tgo-fixes`, non commité).

- `ultramodern::join_game_threads` : au dépassement des 5 s, les threads encore vivants sont **suspendus
  pour de bon** (Windows : `SuspendThread` + `GetThreadContext` pour synchroniser, `ultramodern::suspend_host_thread`).
  Un thread suspendu ne touche plus jamais la RDRAM : si tous le sont, la fonction renvoie true et la RDRAM
  est libérée normalement (avant : RDRAM conservée, `[Recomp] Game threads did not terminate`).
  Hors Windows : comportement inchangé (false, RDRAM conservée).
- `recomp::start` : le thread de démarrage (`game_thread`, pas dans `live_threads`) n'est plus joint sans
  limite ; attente de 5 s, puis suspension et `detach()` (un `std::thread` joignable ne doit pas être détruit).
  Cette branche n'a pas pu être exercée par le test (le thread bloqué était un thread créé par `osCreateThread`).
- **Défaut trouvé par le test et corrigé** : un thread créé mais pas encore démarré, réveillé par la fermeture,
  exécutait quand même sa fonction (`_thread_func`) ; `run_thread_function` lisait `current_game.value()` déjà
  vidé → `bad_optional_access` hors de tout `try` → `std::terminate` (code 127). Désormais, un réveil dû à la
  fermeture saute l'exécution (`quit_before_start`).
- Test : `TGO_TEST_SPIN_THREAD=<n>` (`tgo_wide_mode`, `src/widescreen.cpp`) bloque le thread du jeu à son
  n-ième appel dans une boucle sans appel libultra. `--null-renderer --quit-after 6000` avec n=1 : code 0 en 12 s
  (6 s + 5 s de garde), `[Thread] 1 of 1 stuck thread(s) suspended`, RDRAM libérée, `[tgo] Fin`
  (log `notes/logs/stuck-thread-n1.log`). Sans blocage : 2 lancements de 8 s, code 0, `10 game thread(s) joined`.
