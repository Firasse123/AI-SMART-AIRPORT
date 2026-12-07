/* queue.h - File bornee de messages : producteur / consommateur.
 * Deux semaphores compteurs (places libres, messages presents) et un mutex pour les indices. */
#ifndef QUEUE_H
#define QUEUE_H
#include <pthread.h>
#include <semaphore.h>
#include <stdatomic.h>
#include "msg.h"

#define QUEUE_CAP 256
typedef struct { msg_t msg; uint64_t release; } item_t;      /* release : date d'arrivee (CLOCK_MONOTONIC) */
typedef struct {
    sem_t free_slots, items;
    pthread_mutex_t mu;
    item_t buf[QUEUE_CAP];
    int head, count;
    atomic_int closed;
} queue_t;

void queue_init(queue_t *q);
int  queue_push(queue_t *q, const msg_t *m);   /* jamais bloquant : -1 si la file est pleine ou fermee */
int  queue_pop(queue_t *q, item_t *it);        /* attend ; -1 quand la file est fermee et vide */
int  queue_pop_until(queue_t *q, item_t *it, uint64_t limit_ns);   /* 1 si la date est atteinte sans message */
int  queue_try_pop(queue_t *q, item_t *it);    /* -1 si vide */
void queue_close(queue_t *q);
#endif
