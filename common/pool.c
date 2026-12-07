#include "pool.h"
#include <string.h>
#include "rt.h"

struct waiter { const char *flight; double prio; uint64_t since; pthread_cond_t cv; int granted; waiter_t *next; };

void pool_init(pool_t *p, int n, double aging) {
    mutex_init_pi(&p->mu);
    p->head = NULL; p->free = p->total = n; p->to_remove = p->closed = 0; p->aging_per_ns = aging;
}

/* Donne les unites libres aux meilleurs vols en attente. Mutex tenu. Liste dans l'ordre d'arrivee :
 * a score egal, le premier trouve (le plus ancien) est garde. */
static void grant(pool_t *p) {
    while (p->free > 0) {
        waiter_t **best = NULL;
        double top = 0;
        uint64_t now = mono_ns();
        for (waiter_t **w = &p->head; *w; w = &(*w)->next) {
            double score = (*w)->prio + (double)(now - (*w)->since) * p->aging_per_ns;
            if (!best || score > top) { best = w; top = score; }
        }
        if (!best) return;
        waiter_t *w = *best;
        *best = w->next;
        w->granted = 1;
        p->free--;                     /* l'unite est donnee ici : un nouvel arrivant ne peut pas la voler */
        pthread_cond_signal(&w->cv);
    }
}

int pool_acquire(pool_t *p, const char *flight, double prio, uint64_t *wait_ns) {
    waiter_t me = { .flight = flight, .prio = prio, .since = mono_ns(), .cv = PTHREAD_COND_INITIALIZER };
    pthread_mutex_lock(&p->mu);
    waiter_t **end = &p->head;
    while (*end) end = &(*end)->next;
    *end = &me;
    grant(p);
    while (!me.granted && !p->closed) pthread_cond_wait(&me.cv, &p->mu);
    if (!me.granted) {                 /* fermeture : se retirer de la liste */
        waiter_t **w = &p->head;
        while (*w != &me) w = &(*w)->next;
        *w = me.next;
    }
    pthread_mutex_unlock(&p->mu);
    pthread_cond_destroy(&me.cv);
    if (wait_ns) *wait_ns = mono_ns() - me.since;
    return me.granted ? 0 : -1;
}

void pool_release(pool_t *p) {
    pthread_mutex_lock(&p->mu);
    if (p->to_remove) p->to_remove--;
    else { p->free++; grant(p); }
    pthread_mutex_unlock(&p->mu);
}

void pool_set_prio(pool_t *p, const char *flight, double prio) {
    pthread_mutex_lock(&p->mu);
    for (waiter_t *w = p->head; w; w = w->next) if (!strcmp(w->flight, flight)) w->prio = prio;
    pthread_mutex_unlock(&p->mu);
}

int pool_fail(pool_t *p) {
    pthread_mutex_lock(&p->mu);
    if (p->total > 1) {                /* garder une unite : sinon plus aucune escale ne finirait */
        p->total--;
        if (p->free) p->free--; else p->to_remove++;
    }
    int left = p->total;
    pthread_mutex_unlock(&p->mu);
    return left;
}

int pool_free(pool_t *p) { pthread_mutex_lock(&p->mu); int n = p->free; pthread_mutex_unlock(&p->mu); return n; }
int pool_waiting(pool_t *p) {
    int n = 0;
    pthread_mutex_lock(&p->mu);
    for (waiter_t *w = p->head; w; w = w->next) n++;
    pthread_mutex_unlock(&p->mu);
    return n;
}
void pool_close(pool_t *p) {
    pthread_mutex_lock(&p->mu);
    p->closed = 1;
    for (waiter_t *w = p->head; w; w = w->next) pthread_cond_signal(&w->cv);
    pthread_mutex_unlock(&p->mu);
}
