/* Noeud D - Operations au sol.
 *   GND (periodique) : prend en compte les incidents et publie le contexte (file, equipes, camions, pluie).
 *   Un thread par escale : debarquement, puis bagages et carburant EN PARALLELE, puis embarquement.
 *   Les equipes et les camions sont attribues par deux moniteurs (common/pool.h). */
#include <string.h>
#include "node.h"
#include "pool.h"

typedef struct {
    char name[FLIGHT_NAME];
    const flight_t *info;
    int used, remote;
    double delay, age, prio;                /* age : minutes deja passees au sol avant d'avoir une porte */
    double crew_wait, truck_wait;
    uint64_t start;
} job_t;

static job_t jobs[MAX_ACTIVE];
static pthread_mutex_t mu;                  /* protege jobs et les trois variables suivantes */
static double sec_queue;
static int rain, nb_crews = NB_CREWS, nb_trucks = NB_TRUCKS;
static pool_t crews, trucks;
static queue_t incidents, orders;
static rt_task_t gnd;

static void on_msg(const msg_t *m) {
    queue_t *q = m->type == MSG_START || m->type == MSG_PRIO ? &orders : &incidents;
    if (queue_push(q, m)) node_log("FULL", "type=%s", msg_name(m->type));
}

/* --- Surveillance periodique --- */
static void incident(const msg_t *m) {
    double n = msg_num(m, "n", -1);
    pthread_mutex_lock(&mu);
    switch (m->type) {
    case MSG_SEC_QUEUE:  if (n >= 0 && n <= 2000) sec_queue = n; break;
    case MSG_WEATHER:    rain = msg_num(m, "rain", 0) > 0; break;
    case MSG_CREW_DOWN:  nb_crews = pool_fail(&crews); break;
    case MSG_TRUCK_DOWN: nb_trucks = pool_fail(&trucks); break;
    default: break;
    }
    node_log("GROUND", "type=%s,sec=%g,rain=%d,crews=%d,trucks=%d", msg_name(m->type), sec_queue, rain, nb_crews, nb_trucks);
    pthread_mutex_unlock(&mu);
}

static void ground_body(void *arg) {
    static char last[MSG_BODY];
    static int silent;
    char now[MSG_BODY];
    item_t it;
    (void)arg;
    node_work(gnd.def);
    while (!queue_try_pop(&incidents, &it)) incident(&it.msg);
    pthread_mutex_lock(&mu);
    snprintf(now, sizeof now, "sec=%g,crews=%d,trucks=%d,rain=%d", sec_queue, pool_free(&crews), pool_free(&trucks), rain);
    pthread_mutex_unlock(&mu);
    if (strcmp(now, last) || ++silent >= 5) {        /* des que ca change, et au moins une fois par seconde */
        node_send('B', MSG_CONTEXT, "%s", now);
        strcpy(last, now);
        silent = 0;
    }
}

/* --- Escales --- */
static int job_prio(double p) { return PRIO_JOB_MIN + (int)(p * (PRIO_JOB_MAX - PRIO_JOB_MIN)); }

static void work_for(double minutes) {               /* duree d'une operation, interrompue a l'arret du noeud */
    uint64_t end = mono_ns() + (uint64_t)(minutes * min_ns);
    for (uint64_t now; !atomic_load(&stop) && (now = mono_ns()) < end; ) sleep_until(end - now > 50 * MS ? now + 50 * MS : end);
}

static void service(pool_t *p, job_t *j, const char *what, double minutes, double *wait_min) {
    uint64_t w = 0;
    pthread_mutex_lock(&mu);
    double prio = j->prio;
    pthread_mutex_unlock(&mu);
    if (pool_acquire(p, j->name, prio, &w)) return;
    pthread_mutex_lock(&mu);
    if (rain) minutes *= RAIN_FACTOR;
    pthread_mutex_unlock(&mu);
    *wait_min = (double)w / min_ns;
    node_log("SERVICE", "flight=%s,what=%s,wait_min=%.1f,min=%.1f", j->name, what, *wait_min, minutes);
    work_for(minutes);
    pool_release(p);
}

static void *fuel_thread(void *arg) {
    job_t *j = arg;
    service(&trucks, j, "carburant", FUEL_BASE + FUEL_TON * j->info->fuel, &j->truck_wait);
    return NULL;
}

static void *turnaround(void *arg) {
    job_t *j = arg;
    const flight_t *f = j->info;
    pthread_t fuel;
    pthread_mutex_lock(&mu);
    int prio = job_prio(j->prio);
    pthread_mutex_unlock(&mu);
    work_for(DEBOARD_BASE + DEBOARD_PAX * f->pax + (j->remote ? REMOTE_MIN : 0));
    int rc = rt_spawn(&fuel, prio, fuel_thread, j);
    if (rc) fuel_thread(j);                          /* plus de thread disponible : l'un apres l'autre */
    service(&crews, j, "bagages", BAGS_BASE + BAGS_BAG * f->bags, &j->crew_wait);
    if (!rc) pthread_join(fuel, NULL);
    pthread_mutex_lock(&mu);
    double sec = sec_queue / SEC_RATE - SEC_FREE;
    pthread_mutex_unlock(&mu);
    work_for(BOARD_BASE + BOARD_PAX * f->pax + (sec > 0 ? sec : 0));
    if (atomic_load(&stop)) return NULL;
    pthread_mutex_lock(&mu);
    double planned = f->dep - f->arr, turn = j->age + (double)(mono_ns() - j->start) / min_ns;
    double late = j->delay + turn > planned ? j->delay + turn - planned : 0;
    node_log("DEPART", "flight=%s,turn=%.1f,planned=%g,late=%.1f,gate_wait=%.1f,crew_wait=%.1f,truck_wait=%.1f,prio=%.2f",
             j->name, turn, planned, late, j->age, j->crew_wait, j->truck_wait, j->prio);
    node_send('C', MSG_DONE, "flight=%s,late=%.1f", j->name, late);
    j->used = 0;
    pthread_mutex_unlock(&mu);
    return NULL;
}

static void start_job(const item_t *it, const char *name) {
    const msg_t *m = &it->msg;
    job_t *j = NULL;
    pthread_t th;
    double p = msg_num(m, "prio", 0);
    pthread_mutex_lock(&mu);
    for (int i = 0; i < MAX_ACTIVE && !j; i++) if (!jobs[i].used) j = &jobs[i];
    if (j) {
        *j = (job_t){ .info = flight_find(name), .remote = msg_num(m, "remote", 0) > 0, .delay = msg_num(m, "delay", 0),
                      .age = msg_num(m, "age", 0), .prio = p < 0 ? 0 : p > 1 ? 1 : p, .start = it->release };
        memcpy(j->name, name, sizeof j->name);
        if (j->info && !rt_spawn(&th, job_prio(j->prio), turnaround, j)) { j->used = 1; pthread_detach(th); }
        else j = NULL;
    }
    pthread_mutex_unlock(&mu);
    if (!j) node_log("REJECT", "why=escale impossible,flight=%s", name);
}

static void *order_task(void *arg) {
    item_t it;
    (void)arg;
    while (!queue_pop(&orders, &it)) {
        char name[FLIGHT_NAME] = "";
        if (msg_str(&it.msg, "flight", name, sizeof name)) continue;
        if (it.msg.type == MSG_START) { start_job(&it, name); continue; }
        double p = msg_num(&it.msg, "prio", 0);
        pthread_mutex_lock(&mu);
        for (int i = 0; i < MAX_ACTIVE; i++) if (jobs[i].used && !strcmp(jobs[i].name, name)) {
            jobs[i].prio = p;
            jobs[i].delay = msg_num(&it.msg, "delay", jobs[i].delay);
        }
        pthread_mutex_unlock(&mu);
        pool_set_prio(&crews, name, p);
        pool_set_prio(&trucks, name, p);
    }
    return NULL;
}

int main(void) {
    pthread_t th[2];
    mutex_init_pi(&mu);
    queue_init(&incidents); queue_init(&orders);
    rt_task_init(&gnd, &TASKS[GND]);
    node_init('D', on_msg);
    pool_init(&crews, NB_CREWS, AGING_PER_MIN / min_ns);
    pool_init(&trucks, NB_TRUCKS, AGING_PER_MIN / min_ns);
    rt_periodic_t per = { .task = &gnd, .body = ground_body, .stop = &stop };
    if (rt_spawn(&th[0], TASKS[GND].prio, rt_periodic, &per) || rt_spawn(&th[1], PRIO_JOB_MAX, order_task, NULL)) return 1;
    return node_wait((queue_t *[]){ &incidents, &orders }, 2, (rt_task_t *[]){ &gnd }, 1);
}
