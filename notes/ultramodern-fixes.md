# Correctifs ultramodern (N64ModernRuntime, branche locale `tgo-fixes`)

- Base : `e4342ae`.
- Aucun commit : les modifications sont dans l'arbre de travail du sous-module.
- Diff proposable en amont : `notes/patches/n64modernruntime-tgo-fixes.diff`, 145 lignes.
- Fichiers touchés :

| Fichier | Lignes |
|---|---|
| `ultramodern/src/threadqueue.cpp` | +8/-6 |
| `ultramodern/src/threads.cpp` | +5/-2 |
| `ultramodern/src/timer.cpp` | +25/-5 |
| `ultramodern/include/ultramodern/ultramodern.hpp` | +1 |
| `librecomp/src/recomp.cpp` | +1 |

- Logs : `notes/ultramodern-fixes.log`.

## Bug 1 : `thread_queue_remove` ne retire que la tête de file

### Cause

Dans `ultramodern/src/threadqueue.cpp:48` (base e4342ae), le pointeur de lien est recalculé à chaque itération depuis la tête :

```cpp
PTR(OSThread)* cur_ptr = queue_to_ptr(PASS_RDRAM queue_);
```

La variable `cur` avance bien (l.53), mais elle n'est jamais utilisée pour accéder à la liste. Conséquences :

- Si le thread cherché est en tête, il est retiré correctement.
- S'il n'est pas en tête et que la tête a un successeur, on obtient une boucle infinie.
- Sinon, la fonction renvoie `false` sans rien retirer.
- Si la file est vide, `TO_PTR(OSThread, NULLPTR)->next` est lu, c'est-à-dire la base de la RDRAM.
- Si `queue_ == NULLPTR`, c'est un thread qui n'est dans aucune file. `queue_to_ptr` pointe alors sur `rdram + 0`.

### Effet aggravant : `threads.cpp:318-319` (`osSetThreadPri`)

`osSetThreadPri` enchaîne `remove` puis `insert` sans tester le résultat du retrait. Quand le retrait échoue, le thread est inséré une seconde fois et la liste devient cyclique (`t->next == t`).

Sur TGO, `func_8003FC50` change la priorité du thread audio `0x800F2200`. Le thread principal boucle ensuite sans fin dans `thread_queue_insert`, ce qui fige le jeu après KEMCO.

### Correctif

- **`threadqueue.cpp`, `thread_queue_remove`** :
  - Parcours classique par pointeur de lien : `cur_ptr = &TO_PTR(OSThread, *cur_ptr)->next`.
  - Arrêt sur `*cur_ptr == NULLPTR`.
  - Garde sur `queue_ == NULLPTR`.
  - `t->queue` est volontairement conservé, car `osSetThreadPri` le relit pour la réinsertion.
- **`threads.cpp`, `osSetThreadPri`** :
  - La réinsertion n'a lieu que si `thread_queue_remove` a renvoyé `true`.
  - Cela évite la double insertion et l'insertion dans une file nulle.

### Revue des autres opérations de file

- **`pop`** : ne teste pas si la file est vide. Tous les appelants (`scheduling.cpp:25`, `threads.cpp:172`, `mesgqueue.cpp:125/157`) testent `thread_queue_empty` ou `peek` avant, donc rien n'est modifié. `next` n'est pas remis à zéro, mais c'est sans effet : `insert` le réécrit.
- **`insert`** : pas de détection de doublon. Le seul chemin qui pouvait en créer était `osSetThreadPri`, qui est maintenant corrigé. Les autres insertions (`do_recv`/`do_send`, `schedule_running_thread`) concernent un thread qui vient de quitter toute file.
- **`osDestroyThread`** (`threads.cpp:297`) : il bénéficiait aussi du correctif de `remove`. Avant, un thread non situé en tête de sa file n'en était pas retiré.
- **`empty`** et **`peek`** : corrects.

## Bug 2 : crash à la fermeture (code 139)

### Cause

- Le thread timer est lancé puis détaché (`ultramodern/src/timer.cpp:144-145`, `detach()`).
- Sa boucle est `while (true)` (l.100) et il n'a aucun moyen d'en sortir.
- `recomp::start` (`librecomp/src/recomp.cpp:994-997`) joint le thread de jeu, les threads d'événements (gfx, VI, tâches RSP), le nettoyeur et le thread de sauvegarde, puis libère la RDRAM (l.1003, `VirtualFree`).
- Le thread timer continue de déréférencer les `OSTimer` en RDRAM : dans le comparateur du `std::set` (l.75-76), puis aux l.115/121/133-136.
- Résultat : violation d'accès sur la RDRAM libérée.

### Correctif

- **`timer.cpp`** :
  - Nouvelle action `StopTimerThreadAction` dans le `std::variant` `Action`.
  - La boucle devient `while (running)`, avec un test de `running` dans les deux boucles de vidage et d'attente : le thread peut être bloqué dans `wait_dequeue` sans aucun timer actif.
  - Le `detach()` est supprimé.
  - Nouvelle fonction `ultramodern::join_timer_thread()` : elle enfile l'action d'arrêt puis joint le thread (protégé par `joinable()`).
- **`ultramodern.hpp`** : déclaration de `join_timer_thread()`, à côté des autres `join_*`.
- **`recomp.cpp`** : appel de `ultramodern::join_timer_thread()` après `join_saving_thread()`, avant la libération de la RDRAM.
- **Côté hôte (`src/`)** : rien à changer. Les deux chemins d'arrêt existants, `--quit-after` et la fermeture de fenêtre (`SDL_QUIT`), appellent déjà `ultramodern::quit()` depuis `update_gfx`.

### Limite connue, non corrigée car hors du périmètre minimal

Les threads hôtes des threads N64 (`UltraThreadContext`) ne sont pas joints avant `VirtualFree`. Ils sont bloqués à un point d'ordonnancement, `running.wait()` ou `wait_for_external_message`.

En théorie, un thread de jeu en cours d'exécution au moment de l'arrêt pourrait encore toucher la RDRAM. Ce cas n'a pas été observé en 13 arrêts. Pour le traiter, il faudrait un mécanisme de mise en sommeil des threads de jeu sur `exited` : c'est un changement de conception plus large, à discuter en amont.

## Côté projet

- `CMakeLists.txt:42-43` : `TGO_ULTRAMODERN_THREADQUEUE_FIX` vaut maintenant **OFF** par défaut.
- `src/runtime_fixes/thread_queue.cpp` est conservé mais n'est plus compilé.

## Résultats

### Build complet (`--clean-first`)

- exit 0, 44 s, 595 étapes (596 avant, l'étape en moins étant `thread_queue.cpp`).
- 8 warnings, les mêmes qu'avant, tous dans des sous-modules :
  - rabbitizer ×4
  - fmt ×1
  - zstd ×2
  - D3D12MA ×1
- Aucun warning désactivé.

### Tests de lancement

| Test | Code de sortie | Observations |
|---|---|---|
| Null, `--quit-after 15000`, 3 lancements | 0, 0, 0 | 894-895 DL pour 900 VI (environ 60 DL/s soutenues, pas de gel) ; environ 658 000 échantillons audio |
| RT64 D3D12, fermeture de fenêtre par `WM_CLOSE` à environ 13 s, 3 lancements | 0, 0, 0 | Capture à environ 13 s : écran Snowblind affiché, donc KEMCO dépassé ; environ 820 VI |
| Null, `--quit-after` 500/1500/3000/4700/7300/9900 ms | 0 pour les 6 | DL proportionnelles à la durée (24 à 587) |
| RT64, `--quit-after 15000` | 0 | 880 VI |

Avant les correctifs, chaque arrêt sortait avec le code 139. Sans l'override de file, le jeu se figeait après la première display list.
