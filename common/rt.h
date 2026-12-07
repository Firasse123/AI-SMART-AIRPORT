/* rt.h - Taches temps reel POSIX : parametres, creation, activation periodique, mesures.
 *
 * Mesures par activation :  C = temps processeur du thread ;  R = fin - liberation ;  faute si R > D.
 * Priorites strictes SCHED_FIFO si le processus en a le droit (root), sinon repli SCHED_OTHER annonce
 * au demarrage : les mesures restent valables, mais l'ordre des priorites n'est plus garanti.
 * Variables d'environnement : RT_FIFO=0 force le repli ; RT_CPU=n place tous les threads sur un coeur. */
#ifndef RT_H
#define RT_H
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>

#define MS 1000000ULL      /* nanosecondes par milliseconde */

typedef enum { PERIODIC, SPORADIC, APERIODIC } rt_kind_t;

typedef struct {
    const char *name, *role, *criticality;
    rt_kind_t   kind;
    int period_ms;         /* sporadique : intervalle minimal suppose entre deux activations */
    int deadline_ms;       /* 0 : aucune */
    int budget_ms;         /* temps d'execution reserve (pire cas suppose) pour l'etude RM/DM/EDF */
    int prio;              /* SCHED_FIFO 1..99 ; 0 : SCHED_OTHER */
} rt_def_t;

typedef struct {
    const rt_def_t *def;
    pthread_mutex_t mu;
    long n, misses;
    uint64_t c_sum, c_max, r_sum, r_max;
} rt_task_t;

typedef struct { uint64_t release, cpu; } rt_job_t;

uint64_t mono_ns(void);
uint64_t cpu_ns(void);                         /* temps processeur du thread courant */
void     sleep_until(uint64_t t_ns);           /* date absolue CLOCK_MONOTONIC : pas de derive */
void     burn_ms(double ms);                   /* consomme du temps processeur (charge de test) */

int         rt_init(void);                     /* 1 si SCHED_FIFO est actif */
const char *rt_mode(void);
int         rt_spawn(pthread_t *th, int prio, void *(*fn)(void *), void *arg);
void        mutex_init_pi(pthread_mutex_t *m); /* heritage de priorite : borne l'inversion de priorite */

void     rt_task_init(rt_task_t *t, const rt_def_t *def);
rt_job_t rt_begin(uint64_t release_ns);
uint64_t rt_end(rt_task_t *t, rt_job_t job);   /* enregistre ; retourne R en ns */

typedef struct { rt_task_t *task; void (*body)(void *); void *arg; atomic_int *stop; uint64_t first; } rt_periodic_t;
void *rt_periodic(void *rt_periodic);          /* fonction de thread */

void rt_report(FILE *out, rt_task_t *const *tasks, int n);
int  rt_csv(const char *path, const char *label, rt_task_t *const *tasks, int n);   /* ajoute au fichier */
#endif
