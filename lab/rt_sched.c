/* rt_sched.c - Executer RM, DM et EDF avec de vrais threads POSIX sur un coeur.
 * Linux n'offre pas EDF sur un coeur choisi sans configurer des cpusets. On le construit donc sur
 * SCHED_FIFO : un repartiteur (priorite 98) libere les travaux et recalcule les priorites des threads
 * a chaque liberation et a chaque fin. RM et DM passent par le meme chemin, avec une cle fixe.
 * Usage (root) : bin/rt_sched RM|DM|EDF facteur_de_charge secondes [fichier.csv] */
#define _GNU_SOURCE
#include <semaphore.h>
#include <stdlib.h>
#include <string.h>
#include "tasks.h"

typedef struct {
    const rt_def_t *def;
    pthread_t th;
    sem_t go;
    uint64_t c, t, d;
    long released, done, misses;
    uint64_t r_max;
} worker_t;

static worker_t w[NB_TASKS];
static pthread_mutex_t mu;
static uint64_t t0, horizon;
static enum { RM, DM, EDF } policy;
static atomic_int stop;

static uint64_t key(const worker_t *x) {
    if (policy == RM) return x->t;
    if (policy == DM) return x->d;
    return (uint64_t)x->done * x->t + x->d;          /* echeance absolue du plus ancien travail non termine */
}

/* Classe les taches : la meilleure cle recoit la plus haute priorite. Mutex tenu. */
static void set_priorities(void) {
    for (int i = 0; i < NB_TASKS; i++) {
        int rank = 0;
        for (int k = 0; k < NB_TASKS; k++) rank += key(&w[k]) < key(&w[i]) || (key(&w[k]) == key(&w[i]) && k < i);
        pthread_setschedprio(w[i].th, 60 - rank);
    }
}

static void *worker(void *arg) {
    worker_t *x = arg;
    for (;;) {
        sem_wait(&x->go);
        if (atomic_load(&stop)) return NULL;
        burn_ms((double)x->c / (double)MS);
        uint64_t release = t0 + (uint64_t)x->done * x->t, end = mono_ns(), r = end - release;
        pthread_mutex_lock(&mu);
        if (release + x->d <= t0 + horizon) {
            if (r > x->d) x->misses++;
            if (r > x->r_max) x->r_max = r;
        }
        x->done++;
        if (policy == EDF) set_priorities();
        pthread_mutex_unlock(&mu);
    }
}

static void *dispatcher(void *arg) {
    for (;;) {
        uint64_t next = UINT64_MAX;
        for (int i = 0; i < NB_TASKS; i++) { uint64_t r = (uint64_t)w[i].released * w[i].t; if (r < next) next = r; }
        sleep_until(t0 + (next < horizon ? next : horizon));
        if (next >= horizon) return arg;
        pthread_mutex_lock(&mu);
        for (int i = 0; i < NB_TASKS; i++) if ((uint64_t)w[i].released * w[i].t == next) { w[i].released++; sem_post(&w[i].go); }
        set_priorities();
        pthread_mutex_unlock(&mu);
    }
}

int main(int argc, char **argv) {
    if (argc < 4) { fprintf(stderr, "usage: %s RM|DM|EDF facteur secondes [csv]\n", argv[0]); return 2; }
    policy = !strcmp(argv[1], "RM") ? RM : !strcmp(argv[1], "DM") ? DM : EDF;
    double factor = atof(argv[2]), u = 0;
    horizon = (uint64_t)atoi(argv[3]) * 1000 * MS;
    setenv("RT_CPU", "0", 0);
    if (!rt_init()) { fprintf(stderr, "SCHED_FIFO indisponible : lancer en root\n"); return 1; }
    mutex_init_pi(&mu);
    t0 = mono_ns() + 200 * MS;
    for (int i = 0; i < NB_TASKS; i++) {
        const rt_def_t *d = &TASKS[i];
        w[i] = (worker_t){ .def = d, .c = (uint64_t)(d->budget_ms * factor * (double)MS),
                           .t = (uint64_t)d->period_ms * MS, .d = (uint64_t)d->deadline_ms * MS };
        u += (double)w[i].c / (double)w[i].t;
        sem_init(&w[i].go, 0, 0);
        rt_spawn(&w[i].th, 50, worker, &w[i]);
    }
    pthread_t disp;
    rt_spawn(&disp, 98, dispatcher, NULL);
    pthread_join(disp, NULL);
    atomic_store(&stop, 1);

    long miss = 0, total = 0;
    printf("%s  U = %.3f  (%s)\n", argv[1], u, rt_mode());
    pthread_mutex_lock(&mu);
    for (int i = 0; i < NB_TASKS; i++) {
        long due = 0;
        for (long k = 0; k < w[i].released; k++) due += (uint64_t)k * w[i].t + w[i].d <= horizon;
        if (due > w[i].done) w[i].misses += due - w[i].done;            /* echeances passees, travail non termine */
        printf("  %-4s R max %8.1f ms   D %4d ms   ratees %3ld / %ld\n", w[i].def->name,
               (double)w[i].r_max / (double)MS, w[i].def->deadline_ms, w[i].misses, due);
        miss += w[i].misses; total += due;
    }
    if (argc > 4) {
        FILE *f = fopen(argv[4], "a");
        if (!f) { perror(argv[4]); return 1; }
        fseek(f, 0, SEEK_END);
        if (!ftell(f)) fprintf(f, "politique,facteur,U,ratees,ALR_ratees,total\n");
        fprintf(f, "%s,%.2f,%.3f,%ld,%ld,%ld\n", argv[1], factor, u, miss, w[ALR].misses, total);
        fclose(f);
    }
    fflush(stdout);
    _Exit(0);                          /* les threads en surcharge n'ont pas a finir leur arriere */
}
