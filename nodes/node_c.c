/* Noeud C - Decision. Une seule tache, DEC (sporadique), qui suit chaque vol :
 *   risque recu -> demande de porte -> porte obtenue -> debut de l'escale -> fin -> porte liberee.
 * Delai de garde : sans reponse de B en GUARD_MS, une regle simple remplace l'IA. L'aeroport continue. */
#include <stdlib.h>
#include <string.h>
#include "model.h"
#include "node.h"

enum { NONE, ASKED, GATE_WAIT, SERVED, ENDED };
static struct {
    char name[FLIGHT_NAME];
    int state;
    uint64_t seq, risk_seq;                 /* derniere demande de A ; derniere demande a laquelle B a repondu */
    uint64_t guard;                         /* date limite de la reponse de B ; 0 : rien n'est attendu */
    double delay, risk;
} vol[MAX_ACTIVE];
static queue_t q;
static rt_task_t dec;

static void on_msg(const msg_t *m) { if (queue_push(&q, m)) node_log("FULL", "type=%s", msg_name(m->type)); }

/* POLICY=ai : la priorite d'un vol est son risque. POLICY=fixed : toutes egales, donc ordre d'arrivee.
 * Cette priorite ordonne les VOLS entre eux (portes, equipes, camions). Elle ne touche jamais aux taches
 * temps reel, dont les priorites fixes garantissent les deadlines (common/tasks.h). */
static int use_ai = 1;
static double priority(double risk) { return use_ai ? risk : 0; }

static void reset(int i, const char *name) {
    memset(&vol[i], 0, sizeof vol[i]);
    memcpy(vol[i].name, name, FLIGHT_NAME);
    vol[i].state = ASKED;
}

static int slot(const char *name, int create) {
    int empty = -1;
    for (int i = 0; i < MAX_ACTIVE; i++) {
        if (vol[i].state && !strcmp(vol[i].name, name)) return i;
        if (!vol[i].state && empty < 0) empty = i;
    }
    for (int i = 0; empty < 0 && i < MAX_ACTIVE; i++) if (vol[i].state == ENDED) empty = i;
    if (!create || empty < 0) return -1;
    reset(empty, name);
    return empty;
}

static void decide(int i, double risk, const char *source) {
    double p = priority(risk);
    vol[i].risk = risk;
    vol[i].guard = 0;
    if (vol[i].state == ASKED) {
        vol[i].state = GATE_WAIT;
        node_send('A', MSG_GATE_REQ, "flight=%s,prio=%.4f", vol[i].name, p);
        node_log("DECIDE", "flight=%s,risk=%.3f,level=%s,prio=%.2f,source=%s", vol[i].name, risk, risk_level(risk), p, source);
    } else {
        node_send(vol[i].state == GATE_WAIT ? 'A' : 'D', MSG_PRIO, "flight=%s,prio=%.4f,delay=%g", vol[i].name, p, vol[i].delay);
        node_log("REPRIO", "flight=%s,risk=%.3f,prio=%.2f,source=%s", vol[i].name, risk, p, source);
    }
}

static void handle(const msg_t *m, uint64_t release) {
    char name[FLIGHT_NAME] = "", gate[8] = "";
    if (msg_str(m, "flight", name, sizeof name)) return;
    /* RISK passe par B et peut arriver avant ou apres FLIGHT : les deux creent le vol, seq les rapproche. */
    int news = m->type == MSG_FLIGHT || m->type == MSG_RISK, i = slot(name, news);
    uint64_t seq = msg_u64(m, "seq", 0);
    if (i < 0) return;
    if (news) {
        if (vol[i].state == ENDED) {
            uint64_t old = vol[i].seq;
            if (seq <= old) return;                 /* message en retard d'une escale deja finie */
            reset(i, name);                         /* meme vol, nouvelle rotation */
        }
        if (seq > vol[i].seq) vol[i].seq = seq;
    }
    switch (m->type) {
    case MSG_RISK:
        if (seq < vol[i].risk_seq) return;
        vol[i].risk_seq = seq;
        decide(i, msg_num(m, "risk", 0.5), "IA");
        break;
    case MSG_FLIGHT:
        vol[i].delay = msg_num(m, "delay", 0);
        if (vol[i].risk_seq < seq) vol[i].guard = release + GUARD_MS * MS;
        break;
    case MSG_GATE_OK:
        if (vol[i].state != GATE_WAIT || msg_str(m, "gate", gate, sizeof gate)) return;
        vol[i].state = SERVED;
        node_send('D', MSG_START, "flight=%s,gate=%s,remote=%d,age=%.3f,delay=%g,prio=%.4f", name, gate,
                  (int)msg_num(m, "remote", 0), msg_num(m, "age", 0), vol[i].delay, priority(vol[i].risk));
        break;
    case MSG_DONE:
        if (vol[i].state != SERVED) return;
        vol[i].state = ENDED;
        vol[i].guard = 0;
        node_send('A', MSG_GATE_FREE, "flight=%s", name);
        node_send('B', MSG_FORGET, "flight=%s", name);
        break;
    default: break;
    }
}

static void guard_expired(int i) {
    const flight_t *f = flight_find(vol[i].name);
    node_log("TIMEOUT", "flight=%s,ms=%d", vol[i].name, GUARD_MS);
    decide(i, f ? fallback_risk(vol[i].delay, f->dep - f->arr, f->pax) : 0.5, "regle");
}

static void *dec_task(void *arg) {
    item_t it;
    (void)arg;
    for (;;) {
        int first = -1;                             /* reponse attendue la plus urgente */
        for (int i = 0; i < MAX_ACTIVE; i++)
            if (vol[i].state && vol[i].guard && (first < 0 || vol[i].guard < vol[first].guard)) first = i;
        uint64_t limit = first >= 0 ? vol[first].guard : 0;
        int rc = limit ? queue_pop_until(&q, &it, limit) : queue_pop(&q, &it);
        if (rc < 0) return NULL;
        rt_job_t job = rt_begin(rc ? limit : it.release);
        node_work(dec.def);
        if (rc) guard_expired(first); else handle(&it.msg, it.release);
        rt_end(&dec, job);
    }
}

int main(void) {
    pthread_t th;
    const char *policy = getenv("POLICY");
    use_ai = !policy || strcmp(policy, "fixed");
    queue_init(&q);
    rt_task_init(&dec, &TASKS[DEC]);
    node_init('C', on_msg);
    if (rt_spawn(&th, TASKS[DEC].prio, dec_task, NULL)) return 1;
    return node_wait((queue_t *[]){ &q }, 1, (rt_task_t *[]){ &dec }, 1);
}
