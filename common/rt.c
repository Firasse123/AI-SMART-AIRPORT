#define _GNU_SOURCE
#include "rt.h"
#include <errno.h>
#include <sched.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>

static int  g_fifo, g_cpu = -1;
static char g_mode[128] = "non initialise";

static uint64_t read_clock(clockid_t c) {
    struct timespec t;
    clock_gettime(c, &t);
    return (uint64_t)t.tv_sec * 1000 * MS + (uint64_t)t.tv_nsec;
}
uint64_t mono_ns(void) { return read_clock(CLOCK_MONOTONIC); }
uint64_t cpu_ns(void)  { return read_clock(CLOCK_THREAD_CPUTIME_ID); }

void sleep_until(uint64_t t) {
    struct timespec ts = { .tv_sec = (time_t)(t / (1000 * MS)), .tv_nsec = (long)(t % (1000 * MS)) };
    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL) == EINTR) { }
}

void burn_ms(double ms) {
    uint64_t end = cpu_ns() + (uint64_t)(ms * (double)MS);
    while (cpu_ns() < end) { }
}

int rt_init(void) {
    const char *fifo = getenv("RT_FIFO"), *cpu = getenv("RT_CPU"), *why = "demande par RT_FIFO=0";
    g_cpu = cpu && *cpu ? atoi(cpu) : -1;
    g_fifo = 0;
    if (!fifo || strcmp(fifo, "0")) {
        struct sched_param sp = { .sched_priority = 1 };
        int rc = pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp);      /* teste le droit */
        if (!rc) {
            sp.sched_priority = 0;
            pthread_setschedparam(pthread_self(), SCHED_OTHER, &sp);
            g_fifo = 1;
            if (mlockall(MCL_CURRENT | MCL_FUTURE)) perror("mlockall");       /* pas de defaut de page imprevu */
        } else why = "droits insuffisants, lancer en root";
    }
    char where[32] = "multiprocesseur";
    if (g_cpu >= 0) snprintf(where, sizeof where, "coeur %d", g_cpu);
    if (g_fifo) snprintf(g_mode, sizeof g_mode, "SCHED_FIFO, %s", where);
    else snprintf(g_mode, sizeof g_mode, "SCHED_OTHER (%s), %s", why, where);
    return g_fifo;
}
const char *rt_mode(void) { return g_mode; }

int rt_spawn(pthread_t *th, int prio, void *(*fn)(void *), void *arg) {
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 256 * 1024);        /* mlockall verrouille toute la pile : la garder petite */
    if (g_cpu >= 0) {
        cpu_set_t set;
        CPU_ZERO(&set); CPU_SET(g_cpu, &set);
        pthread_attr_setaffinity_np(&a, sizeof set, &set);
    }
    if (g_fifo && prio > 0) {
        struct sched_param sp = { .sched_priority = prio };
        pthread_attr_setinheritsched(&a, PTHREAD_EXPLICIT_SCHED);
        pthread_attr_setschedpolicy(&a, SCHED_FIFO);
        pthread_attr_setschedparam(&a, &sp);
    }
    int rc = pthread_create(th, &a, fn, arg);
    pthread_attr_destroy(&a);
    if (rc) fprintf(stderr, "creation de thread impossible : %s\n", strerror(rc));
    return rc;
}

void mutex_init_pi(pthread_mutex_t *m) {
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_setprotocol(&a, PTHREAD_PRIO_INHERIT);
    pthread_mutex_init(m, &a);
    pthread_mutexattr_destroy(&a);
}

void rt_task_init(rt_task_t *t, const rt_def_t *def) {
    memset(t, 0, sizeof *t);
    t->def = def;
    mutex_init_pi(&t->mu);
}

rt_job_t rt_begin(uint64_t release) { return (rt_job_t){ release, cpu_ns() }; }

uint64_t rt_end(rt_task_t *t, rt_job_t job) {
    uint64_t end = mono_ns(), c = cpu_ns() - job.cpu, r = end > job.release ? end - job.release : 0;
    pthread_mutex_lock(&t->mu);
    t->n++;
    if (t->def->deadline_ms && r > (uint64_t)t->def->deadline_ms * MS) t->misses++;
    t->c_sum += c; if (c > t->c_max) t->c_max = c;
    t->r_sum += r; if (r > t->r_max) t->r_max = r;
    pthread_mutex_unlock(&t->mu);
    return r;
}

void *rt_periodic(void *arg) {
    rt_periodic_t *p = arg;
    uint64_t period = (uint64_t)p->task->def->period_ms * MS, release = p->first ? p->first : mono_ns() + period;
    for (; !atomic_load(p->stop); release += period) {
        sleep_until(release);
        if (atomic_load(p->stop)) break;
        rt_job_t job = rt_begin(release);
        p->body(p->arg);
        rt_end(p->task, job);
    }
    return NULL;
}

static double ms(uint64_t ns) { return (double)ns / (double)MS; }
static const char *const KIND[] = { "periodique", "sporadique", "aperiodique" };

void rt_report(FILE *out, rt_task_t *const *tasks, int n) {
    fprintf(out, "%-5s %-11s %6s %6s %5s %-9s %6s %9s %9s %9s %9s %6s\n", "tache", "type", "T ms", "D ms", "prio",
            "criticite", "N", "C moy ms", "C max ms", "R moy ms", "R max ms", "fautes");
    for (int i = 0; i < n; i++) {
        const rt_task_t *t = tasks[i];
        uint64_t k = t->n ? (uint64_t)t->n : 1;
        fprintf(out, "%-5s %-11s %6d %6d %5d %-9s %6ld %9.3f %9.3f %9.3f %9.3f %6ld\n", t->def->name, KIND[t->def->kind],
                t->def->period_ms, t->def->deadline_ms, t->def->prio, t->def->criticality, t->n,
                ms(t->c_sum / k), ms(t->c_max), ms(t->r_sum / k), ms(t->r_max), t->misses);
    }
}

int rt_csv(const char *path, const char *label, rt_task_t *const *tasks, int n) {
    FILE *f = fopen(path, "a");
    if (!f) { perror(path); return -1; }
    fseek(f, 0, SEEK_END);
    if (!ftell(f)) fprintf(f, "essai,tache,T_ms,D_ms,prio,N,C_moy_ms,C_max_ms,R_moy_ms,R_max_ms,fautes\n");
    for (int i = 0; i < n; i++) {
        const rt_task_t *t = tasks[i];
        uint64_t k = t->n ? (uint64_t)t->n : 1;
        fprintf(f, "%s,%s,%d,%d,%d,%ld,%.3f,%.3f,%.3f,%.3f,%ld\n", label, t->def->name, t->def->period_ms,
                t->def->deadline_ms, t->def->prio, t->n, ms(t->c_sum / k), ms(t->c_max), ms(t->r_sum / k), ms(t->r_max), t->misses);
    }
    return fclose(f);
}
