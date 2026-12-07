/* race_demo.c - Provoquer le conflit, puis montrer que la synchronisation l'empeche.
 *   1. Portes : G12 en panne, TU701 et TU702 demandent une porte au meme instant.
 *   2. Equipes : huit escales pour trois equipes bagages.
 * Usage : bin/race_demo [essais] [fichier.csv] */
#define _GNU_SOURCE
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "gates.h"
#include "params.h"
#include "pool.h"

static void window(void) { usleep(50); }       /* elargit la fenetre entre "choisir" et "marquer" */
static void no_window(void) { }
static void (*naive_window)(void);

/* Version fautive : verifier puis marquer, sans protection. */
static volatile int naive_busy[NB_GATES];
static int naive_reserve(const char *flight, const char *planned, char out[GATE_NAME]) {
    static const char *const names[] = { "G12", "G15", "G18" };
    (void)flight; (void)planned;
    for (int i = 0; i < NB_GATES; i++) if (!naive_busy[i]) {
        naive_window();
        naive_busy[i] = 1;
        snprintf(out, GATE_NAME, "%s", names[i]);
        return 0;
    }
    return -1;
}

typedef int (*reserve_fn)(const char *, const char *, char *);
typedef struct { const char *flight; reserve_fn fn; pthread_barrier_t *go; char gate[GATE_NAME]; } ask_t;
static void *ask(void *arg) {
    ask_t *a = arg;
    pthread_barrier_wait(a->go);
    if (a->fn(a->flight, "G12", a->gate)) strcpy(a->gate, "-");
    return NULL;
}

static int gate_conflicts(reserve_fn fn, int trials, const char *label) {
    int conflicts = 0;
    char ex[2][GATE_NAME] = { "", "" };
    for (int i = 0; i < trials; i++) {
        gates_init(); gate_down("G12");
        naive_busy[0] = 1; naive_busy[1] = naive_busy[2] = 0;
        pthread_barrier_t go;
        pthread_barrier_init(&go, NULL, 2);
        ask_t a[2] = { { "TU701", fn, &go, "" }, { "TU702", fn, &go, "" } };
        pthread_t t[2];
        for (int k = 0; k < 2; k++) pthread_create(&t[k], NULL, ask, &a[k]);
        for (int k = 0; k < 2; k++) pthread_join(t[k], NULL);
        pthread_barrier_destroy(&go);
        int bad = !strcmp(a[0].gate, a[1].gate);
        if (i == 0 || (bad && !conflicts)) { strcpy(ex[0], a[0].gate); strcpy(ex[1], a[1].gate); }
        conflicts += bad;
    }
    printf("  %-34s %5d conflits / %d essais (ex. TU701 -> %s, TU702 -> %s)\n", label, conflicts, trials, ex[0], ex[1]);
    return conflicts;
}

static pool_t crews;
static atomic_int working, max_working;
static volatile int naive_free;
static void service(void) {
    int n = atomic_fetch_add(&working, 1) + 1, m = atomic_load(&max_working);
    while (n > m && !atomic_compare_exchange_weak(&max_working, &m, n)) { }
    usleep(300);
    atomic_fetch_sub(&working, 1);
}
static void *safe_crew(void *a) { for (int i = 0; i < 50; i++) { pool_acquire(&crews, a, 0, NULL); service(); pool_release(&crews); } return NULL; }
static void *naive_crew(void *a) {
    (void)a;
    for (int i = 0; i < 50; i++) {
        while (naive_free <= 0) usleep(20);
        usleep(20);
        naive_free--; service(); naive_free++;
    }
    return NULL;
}
static int crew_peak(void *(*fn)(void *), const char *label) {
    pthread_t t[8];
    pool_init(&crews, NB_CREWS, 0); naive_free = NB_CREWS; atomic_store(&max_working, 0);
    for (int i = 0; i < 8; i++) pthread_create(&t[i], NULL, fn, "VOL");
    for (int i = 0; i < 8; i++) {
        struct timespec lim; clock_gettime(CLOCK_REALTIME, &lim); lim.tv_sec += 3;
        if (pthread_timedjoin_np(t[i], NULL, &lim)) pthread_cancel(t[i]), pthread_join(t[i], NULL);  /* compteur corrompu : blocage */
    }
    printf("  %-34s %d equipes utilisees en meme temps (il en existe %d)\n", label, atomic_load(&max_working), NB_CREWS);
    return atomic_load(&max_working);
}

int main(int argc, char **argv) {
    int trials = argc > 1 ? atoi(argv[1]) : 1000;
    printf("1. Deux vols demandent une porte (G12 en panne, G15 et G18 libres)\n");
    naive_window = no_window;
    int c1 = gate_conflicts(naive_reserve, trials, "sans protection");
    naive_window = window;
    int c2 = gate_conflicts(naive_reserve, trials, "sans protection, fenetre de 50 us");
    gate_test_hook = window;
    int c3 = gate_conflicts(gate_reserve, trials, "semaphore + mutex, meme fenetre");
    printf("2. Huit escales se partagent les equipes bagages\n");
    int p1 = crew_peak(naive_crew, "compteur sans protection"), p2 = crew_peak(safe_crew, "moniteur");
    if (argc > 2) {
        FILE *f = fopen(argv[2], "w");
        if (!f) { perror(argv[2]); return 1; }
        fprintf(f, "experience,version,essais,resultat\nportes,sans protection,%d,%d conflits\n"
                   "portes,sans protection (fenetre 50 us),%d,%d conflits\nportes,semaphore + mutex (fenetre 50 us),%d,%d conflits\n"
                   "equipes,compteur sans protection,400,%d simultanees\nequipes,moniteur,400,%d simultanees\n",
                trials, c1, trials, c2, trials, c3, p1, p2);
        fclose(f);
    }
    return c3 || p2 > NB_CREWS;
}
