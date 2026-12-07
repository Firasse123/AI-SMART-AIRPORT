/* pool.h - MONITEUR d'attribution d'equipements identiques (equipes bagages, camions).
 * Contrairement a un semaphore, il choisit QUI passe : score = priorite du vol + anciennete x aging.
 * Politique fixe : toutes les priorites valent 0, donc le plus ancien passe (ordre d'arrivee). */
#ifndef POOL_H
#define POOL_H
#include <pthread.h>
#include <stdint.h>

typedef struct waiter waiter_t;
typedef struct {
    pthread_mutex_t mu;
    waiter_t *head;
    int free, total, to_remove, closed;
    double aging_per_ns;
} pool_t;

void pool_init(pool_t *p, int n, double aging_per_ns);
/* Attend une unite. 0 si obtenue, -1 si le moniteur ferme. wait_ns (facultatif) : duree d'attente. */
int  pool_acquire(pool_t *p, const char *flight, double prio, uint64_t *wait_ns);
void pool_release(pool_t *p);
void pool_set_prio(pool_t *p, const char *flight, double prio);   /* reordonne un vol qui attend */
int  pool_fail(pool_t *p);        /* une unite en moins (des sa liberation si tout est occupe) ; reste */
int  pool_free(pool_t *p);
int  pool_waiting(pool_t *p);
void pool_close(pool_t *p);
#endif
