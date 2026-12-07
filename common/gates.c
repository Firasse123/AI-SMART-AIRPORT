#include "gates.h"
#include <pthread.h>
#include <semaphore.h>
#include <stdio.h>
#include <string.h>
#include "params.h"
#include "rt.h"

enum { FREE, BUSY, BUSY_DOWN, DOWN };
static struct { const char *name; int remote, state; char flight[16]; } gate[NB_GATES];
static sem_t permits;
static pthread_mutex_t mu;
void (*gate_test_hook)(void);

void gates_init(void) {
    static const char *const names[NB_GATES] = { "G12", "G15", "G18" };
    for (int i = 0; i < NB_GATES; i++) {
        gate[i].name = names[i]; gate[i].remote = i == 2; gate[i].state = FREE; gate[i].flight[0] = 0;
    }
    sem_init(&permits, 0, NB_GATES);
    mutex_init_pi(&mu);
}

static int find(const char *name) {
    for (int i = 0; i < NB_GATES; i++) if (!strcmp(gate[i].name, name)) return i;
    return -1;
}

int gate_reserve(const char *flight, const char *planned, char out[GATE_NAME]) {
    if (sem_trywait(&permits)) return -1;
    pthread_mutex_lock(&mu);
    int best = -1;
    for (int i = 0; i < NB_GATES; i++) {            /* les portes au contact sont en tete de table */
        if (gate[i].state != FREE) continue;
        if (best < 0 || !strcmp(gate[i].name, planned)) best = i;
    }
    if (best >= 0) {
        if (gate_test_hook) gate_test_hook();
        gate[best].state = BUSY;
        snprintf(gate[best].flight, sizeof gate[best].flight, "%s", flight);
        snprintf(out, GATE_NAME, "%s", gate[best].name);
    }
    /* best < 0 : une panne a retire la porte que ce permis representait. Le permis disparait avec elle. */
    pthread_mutex_unlock(&mu);
    return best >= 0 ? 0 : -1;
}

int gate_release(const char *name) {
    int i = find(name), rc = -1;
    if (i < 0) return -1;
    pthread_mutex_lock(&mu);
    if (gate[i].state == BUSY) { gate[i].state = FREE; sem_post(&permits); rc = 0; }
    else if (gate[i].state == BUSY_DOWN) { gate[i].state = DOWN; rc = 0; }   /* pas de sem_post : capacite reduite */
    if (!rc) gate[i].flight[0] = 0;
    pthread_mutex_unlock(&mu);
    return rc;
}

int gate_down(const char *name) {
    int i = find(name);
    if (i < 0) return -1;
    pthread_mutex_lock(&mu);
    /* Si le permis est deja pris par un thread qui attend le mutex, c'est lui qui le fera disparaitre. */
    if (gate[i].state == FREE) { gate[i].state = DOWN; (void)sem_trywait(&permits); }
    else if (gate[i].state == BUSY) gate[i].state = BUSY_DOWN;
    pthread_mutex_unlock(&mu);
    return 0;
}

int gate_remote(const char *name) { int i = find(name); return i >= 0 && gate[i].remote; }

int gates_free(void) {
    int n = 0;
    pthread_mutex_lock(&mu);
    for (int i = 0; i < NB_GATES; i++) n += gate[i].state == FREE;
    pthread_mutex_unlock(&mu);
    return n;
}
