#define _GNU_SOURCE
#include "queue.h"
#include <errno.h>
#include <time.h>
#include "rt.h"

void queue_init(queue_t *q) {
    sem_init(&q->free_slots, 0, QUEUE_CAP);
    sem_init(&q->items, 0, 0);
    mutex_init_pi(&q->mu);
    q->head = q->count = 0;
    atomic_store(&q->closed, 0);
}

int queue_push(queue_t *q, const msg_t *m) {
    if (atomic_load(&q->closed) || sem_trywait(&q->free_slots)) return -1;
    pthread_mutex_lock(&q->mu);
    q->buf[(q->head + q->count++) % QUEUE_CAP] = (item_t){ *m, mono_ns() };
    pthread_mutex_unlock(&q->mu);
    sem_post(&q->items);
    return 0;
}

/* Un jeton "items" a deja ete pris. Apres fermeture, il peut ne correspondre a aucun message. */
static int take(queue_t *q, item_t *it) {
    pthread_mutex_lock(&q->mu);
    int got = q->count > 0;
    if (got) { *it = q->buf[q->head]; q->head = (q->head + 1) % QUEUE_CAP; q->count--; }
    pthread_mutex_unlock(&q->mu);
    sem_post(got ? &q->free_slots : &q->items);      /* sinon : rend le jeton de fermeture aux autres */
    return got ? 0 : -1;
}

int queue_pop(queue_t *q, item_t *it) {
    while (sem_wait(&q->items)) if (errno != EINTR) return -1;
    return take(q, it);
}
int queue_pop_until(queue_t *q, item_t *it, uint64_t limit) {
    struct timespec ts = { .tv_sec = (time_t)(limit / (1000 * MS)), .tv_nsec = (long)(limit % (1000 * MS)) };
    while (sem_clockwait(&q->items, CLOCK_MONOTONIC, &ts)) {
        if (errno == ETIMEDOUT) return 1;
        if (errno != EINTR) return -1;
    }
    return take(q, it);
}
int queue_try_pop(queue_t *q, item_t *it) { return sem_trywait(&q->items) ? -1 : take(q, it); }

void queue_close(queue_t *q) { atomic_store(&q->closed, 1); sem_post(&q->items); }
