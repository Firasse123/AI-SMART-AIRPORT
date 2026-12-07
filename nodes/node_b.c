/* Noeud B - IA embarquee. Une seule tache, AI (sporadique) : predit le risque d'un vol, puis le recalcule
 * quand le contexte change (securite, equipes, camions, pluie). Seul thread a toucher l'etat : pas de verrou. */
#include <math.h>
#include <string.h>
#include "model.h"
#include "node.h"

#define MIN_CHANGE 0.05                     /* en dessous, inutile de deranger le noeud C */

static struct { char name[FLIGHT_NAME]; uint64_t seq; double x[NB_FEATURES], sent; int used; } vol[MAX_ACTIVE];
static double sec, crews = NB_CREWS, trucks = NB_TRUCKS, rain;
static queue_t q;
static rt_task_t ai;

static void on_msg(const msg_t *m) { if (queue_push(&q, m)) node_log("FULL", "type=%s", msg_name(m->type)); }

static void predict(int i, int asked) {
    double *x = vol[i].x;
    x[F_SEC_QUEUE] = sec; x[F_CREWS] = crews; x[F_TRUCKS] = trucks; x[F_RAIN] = rain;
    uint64_t t0 = mono_ns();
    double risk = model_risk(x), us = (double)(mono_ns() - t0) / 1000;
    if (!asked && fabs(risk - vol[i].sent) < MIN_CHANGE) return;
    vol[i].sent = risk;
    node_send('C', MSG_RISK, "flight=%s,seq=%llu,risk=%.4f", vol[i].name, (unsigned long long)vol[i].seq, risk);
    node_log("RISK", "flight=%s,risk=%.3f,level=%s,update=%d,infer_us=%.2f", vol[i].name, risk, risk_level(risk), !asked, us);
}

static int slot(const char *name) {
    int empty = -1;
    for (int i = 0; i < MAX_ACTIVE; i++) {
        if (vol[i].used && !strcmp(vol[i].name, name)) return i;
        if (!vol[i].used && empty < 0) empty = i;
    }
    return empty;
}

static void handle(const msg_t *m) {
    char name[FLIGHT_NAME] = "";
    if (m->type == MSG_CONTEXT) {
        sec = msg_num(m, "sec", sec);
        crews = msg_num(m, "crews", crews);
        trucks = msg_num(m, "trucks", trucks);
        rain = msg_num(m, "rain", rain);
        for (int i = 0; i < MAX_ACTIVE; i++) if (vol[i].used) predict(i, 0);
        return;
    }
    int i = msg_str(m, "flight", name, sizeof name) ? -1 : slot(name);
    if (i < 0) return;
    if (m->type == MSG_FORGET) vol[i].used = 0;
    else if (m->type == MSG_PREDICT) {
        double *x = vol[i].x;
        int asked = !vol[i].used || msg_u64(m, "seq", 0) != vol[i].seq;    /* meme seq : simple reevaluation */
        vol[i].used = 1;
        memcpy(vol[i].name, name, sizeof name);
        vol[i].seq = msg_u64(m, "seq", 0);
        x[F_DELAY] = msg_num(m, "delay", 0);
        x[F_SCHED_TURN] = msg_num(m, "turn", 60);
        x[F_PAX] = msg_num(m, "pax", 150);
        x[F_BAGS] = msg_num(m, "bags", 120);
        x[F_FUEL] = msg_num(m, "fuel", 8);
        x[F_REMOTE] = msg_num(m, "remote", 0);
        predict(i, asked);
    }
}

static void *ai_task(void *arg) {
    item_t it;
    (void)arg;
    while (!queue_pop(&q, &it)) {
        rt_job_t job = rt_begin(it.release);
        node_work(ai.def);
        handle(&it.msg);
        rt_end(&ai, job);
    }
    return NULL;
}

int main(void) {
    pthread_t th;
    queue_init(&q);
    rt_task_init(&ai, &TASKS[AI]);
    node_init('B', on_msg);
    if (rt_spawn(&th, TASKS[AI].prio, ai_task, NULL)) return 1;
    return node_wait((queue_t *[]){ &q }, 1, (rt_task_t *[]){ &ai }, 1);
}
