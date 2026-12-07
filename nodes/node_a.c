/* Noeud A - Vols et portes.
 *   ALR  (sporadique)  : porte en panne, deadline 50 ms. N'utilise que le verrou des portes.
 *   FLT  (periodique)  : releve les avions annonces, demande leur risque a B, reevalue ceux qui attendent.
 *   GATE (aperiodique) : attribue les portes, le meilleur score d'abord. */
#include <string.h>
#include <time.h>
#include "gates.h"
#include "node.h"

enum { NONE, NEW, WAITING, AT_GATE };       /* NEW : decision attendue ; WAITING : attend une porte */
typedef struct {
    char name[FLIGHT_NAME], gate[GATE_NAME];
    const flight_t *info;
    int state, remote;
    double delay, prio, waited;             /* waited : minutes perdues a attendre une porte */
    uint64_t seq, arrived, since;           /* arrived : annonce recue ; since : demande de porte */
    uint64_t asked;                         /* derniere demande de prediction */
} slot_t;

#define REFRESH_MIN 5                       /* un avion qui attend une porte est reevalue apres 5 minutes au moins */

static slot_t slots[MAX_ACTIVE];
static pthread_mutex_t mu;                  /* protege slots ; toujours pris AVANT le verrou des portes */
static queue_t alerts, arrivals, gateq;
static rt_task_t alr, flt;
static uint64_t seq;                        /* croissant, meme apres un redemarrage de A */

static void on_msg(const msg_t *m) {
    queue_t *q = m->type == MSG_GATE_DOWN ? &alerts : m->type == MSG_ARRIVAL ? &arrivals : &gateq;
    if (queue_push(q, m)) node_log("FULL", "type=%s", msg_name(m->type));
}

static slot_t *find(const char *flight) {
    for (int i = 0; i < MAX_ACTIVE; i++) if (slots[i].state && !strcmp(slots[i].name, flight)) return &slots[i];
    return NULL;
}

static void *alert_task(void *arg) {
    item_t it;
    (void)arg;
    while (!queue_pop(&alerts, &it)) {
        char gate[8] = "";
        rt_job_t job = rt_begin(it.release);
        node_work(alr.def);
        int rc = msg_str(&it.msg, "gate", gate, sizeof gate) || gate_down(gate);
        double r = (double)rt_end(&alr, job) / 1e6;
        if (rc) node_log("REJECT", "why=porte inconnue,gate=%s", gate);
        else node_log("ALERT", "gate=%s,r_ms=%.3f,d_ms=%d", gate, r, alr.def->deadline_ms);
    }
    return NULL;
}

/* Demande une prediction pour ce vol. mu tenu. Pour l'IA, les minutes perdues a attendre une porte
 * sont du retard comme un autre : elles s'ajoutent au retard a l'arrivee. */
static void ask_prediction(slot_t *s, int refresh) {
    s->asked = mono_ns();
    if (s->state == WAITING) s->waited = (double)(s->asked - s->arrived) / min_ns;
    if (!refresh) s->seq = ++seq;
    node_send('B', MSG_PREDICT, "flight=%s,seq=%llu,delay=%g,turn=%d,pax=%g,bags=%g,fuel=%g,remote=%d", s->name,
              (unsigned long long)s->seq, s->delay + s->waited, s->info->dep - s->info->arr, s->info->pax, s->info->bags,
              s->info->fuel, s->remote);
    if (!refresh)                           /* simple reevaluation : C n'a pas a surveiller la reponse */
        node_send('C', MSG_FLIGHT, "flight=%s,seq=%llu,delay=%g", s->name, (unsigned long long)s->seq, s->delay);
}

static void arrival(const item_t *it) {
    char name[FLIGHT_NAME] = "";
    double delay = msg_num(&it->msg, "delay", -1);
    if (msg_str(&it->msg, "flight", name, sizeof name) || !flight_find(name) || !(delay >= 0 && delay <= 600)) {
        node_log("REJECT", "why=vol inconnu ou retard invalide,flight=%s", name);
        return;
    }
    pthread_mutex_lock(&mu);
    slot_t *s = find(name);
    for (int i = 0; !s && i < MAX_ACTIVE; i++) if (!slots[i].state) {
        s = &slots[i];
        *s = (slot_t){ .state = NEW, .info = flight_find(name), .arrived = it->release };
        memcpy(s->name, name, sizeof s->name);
        s->remote = gate_remote(s->info->gate);
    }
    if (s) {                                /* vol deja actif : simple mise a jour de son retard */
        s->delay = delay;
        node_log("LANDED", "flight=%s,delay=%g,wait_ms=%.1f", name, delay, (double)(mono_ns() - it->release) / 1e6);
        ask_prediction(s, 0);
    } else node_log("REJECT", "why=trop d'escales en cours,flight=%s", name);
    pthread_mutex_unlock(&mu);
}

static void flight_body(void *arg) {
    item_t it;
    (void)arg;
    node_work(flt.def);
    while (!queue_try_pop(&arrivals, &it)) arrival(&it);
    /* Une seule reevaluation par periode de la tache AI, la plus ancienne d'abord. Sans cette limite, la
     * charge de B grandirait avec le nombre d'avions en attente jusqu'a affamer les escales. */
    static uint64_t last;
    uint64_t now = mono_ns();
    if (now - last < (uint64_t)TASKS[AI].period_ms * MS) return;
    pthread_mutex_lock(&mu);
    slot_t *old = NULL;
    for (int i = 0; i < MAX_ACTIVE; i++)
        if (slots[i].state == WAITING && (!old || slots[i].asked < old->asked)) old = &slots[i];
    if (old && (double)(now - old->asked) >= REFRESH_MIN * min_ns) { ask_prediction(old, 1); last = now; }
    pthread_mutex_unlock(&mu);
}

/* Attribue autant de portes que possible. mu tenu : choisir le vol puis la porte est indivisible. */
static void assign_gates(void) {
    for (;;) {
        slot_t *best = NULL;
        double top = 0;
        uint64_t now = mono_ns();
        for (int i = 0; i < MAX_ACTIVE; i++) {
            slot_t *s = &slots[i];
            if (s->state != WAITING) continue;
            double score = s->prio + AGING_PER_MIN * (double)(now - s->since) / min_ns;
            if (!best || score > top) { best = s; top = score; }
        }
        if (!best || gate_reserve(best->name, best->info->gate, best->gate)) return;
        best->state = AT_GATE;
        best->waited = (double)(now - best->arrived) / min_ns;
        int remote = gate_remote(best->gate);
        node_log("GATE", "flight=%s,gate=%s,planned=%s,prio=%.2f,wait_min=%.1f", best->name, best->gate,
                 best->info->gate, best->prio, (double)(now - best->since) / min_ns);
        node_send('C', MSG_GATE_OK, "flight=%s,gate=%s,remote=%d,age=%.3f", best->name, best->gate, remote, best->waited);
        if (remote != best->remote) { best->remote = remote; ask_prediction(best, 0); }   /* la navette change le risque */
    }
}

static void *gate_task(void *arg) {
    item_t it;
    (void)arg;
    while (!queue_pop(&gateq, &it)) {
        char name[FLIGHT_NAME] = "";
        msg_str(&it.msg, "flight", name, sizeof name);
        pthread_mutex_lock(&mu);
        slot_t *s = find(name);
        if (s) switch (it.msg.type) {
        case MSG_GATE_REQ:
            if (s->state != NEW) break;
            s->state = WAITING;
            s->prio = msg_num(&it.msg, "prio", 0);
            s->since = it.release;
            /* Depart et arrivee de la mesure sur la meme horloge : valable meme entre plusieurs machines. */
            node_log("DECIDED", "flight=%s,e2e_ms=%.3f,d_ms=%d", name, (double)(it.release - s->arrived) / 1e6, E2E_MS);
            break;
        case MSG_PRIO: s->prio = msg_num(&it.msg, "prio", s->prio); break;
        case MSG_GATE_FREE:
            if (s->state == AT_GATE) { gate_release(s->gate); s->state = NONE; }
            break;
        default: break;
        }
        assign_gates();
        pthread_mutex_unlock(&mu);
    }
    return NULL;
}

int main(void) {
    pthread_t th[3];
    seq = (uint64_t)time(NULL) * 1000;
    gates_init();
    mutex_init_pi(&mu);
    queue_init(&alerts); queue_init(&arrivals); queue_init(&gateq);
    rt_task_init(&alr, &TASKS[ALR]);
    rt_task_init(&flt, &TASKS[FLT]);
    node_init('A', on_msg);
    rt_periodic_t per = { .task = &flt, .body = flight_body, .stop = &stop };
    if (rt_spawn(&th[0], TASKS[ALR].prio, alert_task, NULL) || rt_spawn(&th[1], TASKS[FLT].prio, rt_periodic, &per) ||
        rt_spawn(&th[2], PRIO_JOB_MAX, gate_task, NULL)) return 1;
    return node_wait((queue_t *[]){ &alerts, &arrivals, &gateq }, 3, (rt_task_t *[]){ &alr, &flt }, 2);
}
