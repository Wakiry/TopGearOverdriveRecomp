// Contournement projet : files de threads d'ultramodern (N64ModernRuntime e4342ae).
//
// Probleme (external/N64ModernRuntime/ultramodern/src/threadqueue.cpp) :
// thread_queue_remove() relit la tete de file a chaque iteration au lieu
// d'avancer dans la liste. Un thread qui n'est pas en tete n'est donc jamais
// retire (boucle infinie si la tete a un successeur, echec silencieux sinon).
// osSetThreadPri() sur un autre thread fait remove + insert : le thread se
// retrouve insere deux fois et la liste devient cyclique (thread->next == thread).
// Constate sur Top Gear Overdrive : func_8003FC50 change la priorite du thread
// audio (0x800F2200), puis le thread principal boucle sans fin dans
// thread_queue_insert (cf. notes/pc-build-eu.md).
//
// Ce fichier redefinit les cinq fonctions publiques de threadqueue.cpp. Il est
// compile directement dans l'executable : les objets passent avant les
// bibliotheques a l'edition de liens, donc le membre threadqueue.obj
// d'ultramodern.lib n'est jamais tire (aucun doublon). A supprimer quand le
// sous-module sera corrige (option CMake TGO_ULTRAMODERN_THREADQUEUE_FIX).

#include <ultramodern/ultramodern.hpp>

namespace {

// Tete de la file des threads prets (ultramodern::running_queue est une valeur
// sentinelle, pas une adresse RDRAM).
PTR(OSThread) g_running_queue_head = NULLPTR;

PTR(OSThread)* head_slot(RDRAM_ARG PTR(PTR(OSThread)) queue) {
    if (queue == ultramodern::running_queue) {
        return &g_running_queue_head;
    }
    return TO_PTR(PTR(OSThread), queue);
}

} // namespace

// Insertion triee par priorite decroissante ; a priorite egale, AVANT les
// threads deja presents : meme ordre que l'implementation d'origine
// (seul le bug de retrait/double insertion est corrige).
void ultramodern::thread_queue_insert(RDRAM_ARG PTR(PTR(OSThread)) queue, PTR(OSThread) toadd_) {
    if (queue == NULLPTR) {
        // Thread hors de toute file (ex. osSetThreadPri sur un thread en cours
        // de reprise) : l'original ecrivait hors RDRAM.
        return;
    }
    OSThread* toadd = TO_PTR(OSThread, toadd_);
    PTR(OSThread)* link = head_slot(PASS_RDRAM queue);
    while (*link != NULLPTR) {
        OSThread* cur = TO_PTR(OSThread, *link);
        if (*link == toadd_) {
            // Deja present : ne jamais creer de cycle. On le retire puis on le
            // reinsere a la bonne place (la priorite a pu changer).
            *link = cur->next;
            continue;
        }
        if (cur->priority <= toadd->priority) {
            break;
        }
        link = &cur->next;
    }
    toadd->next = *link;
    toadd->queue = queue;
    *link = toadd_;
    // Retire une eventuelle seconde occurrence situee apres le point d'insertion.
    for (PTR(OSThread)* rest = &toadd->next; *rest != NULLPTR; ) {
        OSThread* cur = TO_PTR(OSThread, *rest);
        if (*rest == toadd_) {
            *rest = cur->next;
            break;
        }
        rest = &cur->next;
    }
}

PTR(OSThread) ultramodern::thread_queue_pop(RDRAM_ARG PTR(PTR(OSThread)) queue) {
    PTR(OSThread)* head = head_slot(PASS_RDRAM queue);
    PTR(OSThread) ret = *head;
    if (ret == NULLPTR) {
        return NULLPTR;
    }
    OSThread* t = TO_PTR(OSThread, ret);
    *head = t->next;
    t->next = NULLPTR;
    t->queue = NULLPTR;
    return ret;
}

bool ultramodern::thread_queue_remove(RDRAM_ARG PTR(PTR(OSThread)) queue, PTR(OSThread) t_) {
    if (queue == NULLPTR) {
        return false;
    }
    for (PTR(OSThread)* link = head_slot(PASS_RDRAM queue); *link != NULLPTR; ) {
        OSThread* cur = TO_PTR(OSThread, *link);
        if (*link == t_) {
            // t->queue est conserve : osSetThreadPri le relit pour la reinsertion.
            *link = cur->next;
            cur->next = NULLPTR;
            return true;
        }
        link = &cur->next;
    }
    return false;
}

bool ultramodern::thread_queue_empty(RDRAM_ARG PTR(PTR(OSThread)) queue) {
    return *head_slot(PASS_RDRAM queue) == NULLPTR;
}

PTR(OSThread) ultramodern::thread_queue_peek(RDRAM_ARG PTR(PTR(OSThread)) queue) {
    return *head_slot(PASS_RDRAM queue);
}
