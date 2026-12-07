#define _GNU_SOURCE
#include "node.h"
#include <signal.h>
#include <stdarg.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

atomic_int stop;
double min_ns;
static char name[2];
static double burn;
static queue_t logq;
static pthread_t log_th;

static void *log_writer(void *arg) {
    item_t it;
    (void)arg;
    while (!queue_pop(&logq, &it)) {
        printf("%llu %s %s\n", (unsigned long long)(it.msg.ts_ns / 1000), name, it.msg.body);
        fflush(stdout);
    }
    return NULL;
}

void node_log(const char *fact, const char *fmt, ...) {
    char text[200];
    msg_t m;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    msg_make(&m, MSG_NONE, name, "%s %s", fact, text);
    queue_push(&logq, &m);                  /* file pleine : la ligne est perdue, la tache n'attend pas */
}

void node_send(char dest, msg_type_t t, const char *fmt, ...) {
    char body[MSG_BODY];
    msg_t m;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(body, sizeof body, fmt, ap);
    va_end(ap);
    if (msg_make(&m, t, name, "%s", body) || net_send(dest, &m)) node_log("LOST", "type=%s,dest=%c", msg_name(t), dest);
}

void node_work(const rt_def_t *def) { if (burn > 0) burn_ms(def->budget_ms * burn); }

static void on_link(char dest, int up) { node_log(up ? "LINK_UP" : "LINK_DOWN", "dest=%c", dest); }

void node_init(char self, void (*on_msg)(const msg_t *)) {
    const char *m = getenv("MIN_MS"), *b = getenv("RT_BURN"), *f = getenv("FLIGHTS");
    sigset_t set;
    name[0] = self;
    min_ns = (m && atof(m) > 0 ? atof(m) : 50) * (double)MS;
    burn = b ? atof(b) : 0;
    sigemptyset(&set); sigaddset(&set, SIGINT); sigaddset(&set, SIGTERM);
    pthread_sigmask(SIG_BLOCK, &set, NULL);      /* herite par tous les threads : seul node_wait les recoit */
    if (flights_load(f ? f : "data/flights.csv") <= 0) exit(1);
    rt_init();
    queue_init(&logq);
    if (rt_spawn(&log_th, 0, log_writer, NULL)) exit(1);
    net_on_link = on_link;
    if (net_start(self, on_msg)) exit(1);
    node_log("READY", "mode=%s", rt_mode());
}

static double msf(uint64_t ns) { return (double)ns / (double)MS; }

/* Mesures cumulees depuis le demarrage, une fois par seconde (tableau de bord) et a l'arret (bilan). */
static void log_stats(rt_task_t *const *tasks, int nt) {
    net_stats_t s;
    for (int i = 0; i < nt; i++) {
        rt_task_t *t = tasks[i];
        pthread_mutex_lock(&t->mu);
        uint64_t k = t->n ? (uint64_t)t->n : 1;
        node_log("TASK", "name=%s,t=%d,d=%d,prio=%d,n=%ld,c_avg=%.3f,c_max=%.3f,r_avg=%.3f,r_max=%.3f,miss=%ld",
                 t->def->name, t->def->period_ms, t->def->deadline_ms, t->def->prio, t->n,
                 msf(t->c_sum / k), msf(t->c_max), msf(t->r_sum / k), msf(t->r_max), t->misses);
        pthread_mutex_unlock(&t->mu);
    }
    net_stats(&s);
    node_log("NET", "sent=%ld,received=%ld,dropped=%ld,invalid=%ld,lat_avg=%.3f,lat_max=%.3f",
             s.sent, s.received, s.dropped, s.invalid, s.lat_avg_ms, s.lat_max_ms);
}

int node_wait(queue_t *const *queues, int nq, rt_task_t *const *tasks, int nt) {
    sigset_t set;
    const struct timespec second = { .tv_sec = 1 };
    sigemptyset(&set); sigaddset(&set, SIGINT); sigaddset(&set, SIGTERM);
    while (sigtimedwait(&set, NULL, &second) < 0) log_stats(tasks, nt);
    atomic_store(&stop, 1);
    for (int i = 0; i < nq; i++) queue_close(queues[i]);
    log_stats(tasks, nt);
    queue_close(&logq);
    pthread_join(log_th, NULL);
    _exit(0);                                    /* les threads encore endormis n'ont rien a sauvegarder */
}
