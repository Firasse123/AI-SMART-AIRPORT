/* rt_demo.c - Les cinq taches du systeme dans un seul processus, sur un seul coeur charge.
 *
 *   evenements --> ALR (porte en panne)
 *              \-> FLT (100 ms) --> AI (vrai modele) --> DEC       GND (200 ms)
 *   + analyse historique sans deadline qui occupe tout le temps libre
 *
 * Chaque activation consomme son budget d'execution (pire cas suppose, table TASKS).
 * Usage : bin/rt_demo [-d secondes] [-o fichier.csv]     RT_FIFO=0 pour comparer sans priorites. */
#define _GNU_SOURCE
#include <stdlib.h>
#include <unistd.h>
#include "model.h"
#include "queue.h"
#include "tasks.h"

static queue_t q_alert, q_flight, q_ai, q_dec;
static rt_task_t task[NB_TASKS];
static atomic_int stop, gates = 3, decided;
static atomic_long history;

static void work(int id) { burn_ms(TASKS[id].budget_ms); }

static void *alr_main(void *a) {
    item_t it;
    while (!queue_pop(&q_alert, &it)) {
        rt_job_t j = rt_begin(it.release);
        work(ALR);
        atomic_store(&gates, 2);
        rt_end(&task[ALR], j);
    }
    return a;
}
static void flt_body(void *a) {
    (void)a;
    item_t it;
    work(FLT);
    while (!queue_try_pop(&q_flight, &it)) queue_push(&q_ai, &it.msg);
}
static void gnd_body(void *a) { (void)a; work(GND); }
static void *ai_main(void *a) {
    item_t it;
    while (!queue_pop(&q_ai, &it)) {
        rt_job_t j = rt_begin(it.release);
        double x[NB_FEATURES] = { msg_num(&it.msg, "delay", 0), 75, 240, 200, 12, 150, 3, 2, 0, 0 };
        double risk = model_risk(x);
        work(AI);
        msg_t m;
        msg_make(&m, MSG_RISK, "B", "risk=%.3f", risk);
        queue_push(&q_dec, &m);
        rt_end(&task[AI], j);
    }
    return a;
}
static void *dec_main(void *a) {
    item_t it;
    while (!queue_pop(&q_dec, &it)) {
        rt_job_t j = rt_begin(it.release);
        work(DEC);
        atomic_fetch_add(&decided, 1);
        rt_end(&task[DEC], j);
    }
    return a;
}
static void *history_main(void *a) {
    while (!atomic_load(&stop)) { burn_ms(5); atomic_fetch_add(&history, 1); }
    return a;
}

int main(int argc, char **argv) {
    int seconds = 10, opt;
    const char *csv = NULL;
    while ((opt = getopt(argc, argv, "d:o:")) != -1) {
        if (opt == 'd') seconds = atoi(optarg);
        else if (opt == 'o') csv = optarg;
        else return 2;
    }
    setenv("RT_CPU", "0", 0);
    int fifo = rt_init();
    printf("Ordonnancement : %s\n", rt_mode());
    queue_init(&q_alert); queue_init(&q_flight); queue_init(&q_ai); queue_init(&q_dec);
    for (int i = 0; i < NB_TASKS; i++) rt_task_init(&task[i], &TASKS[i]);
    uint64_t t0 = mono_ns() + 100 * MS;
    rt_periodic_t flt = { &task[FLT], flt_body, NULL, &stop, t0 }, gnd = { &task[GND], gnd_body, NULL, &stop, t0 };
    pthread_t th[9];
    int n = 0;
    rt_spawn(&th[n++], TASKS[ALR].prio, alr_main, NULL);
    rt_spawn(&th[n++], TASKS[AI].prio, ai_main, NULL);
    rt_spawn(&th[n++], TASKS[DEC].prio, dec_main, NULL);
    rt_spawn(&th[n++], TASKS[FLT].prio, rt_periodic, &flt);
    rt_spawn(&th[n++], TASKS[GND].prio, rt_periodic, &gnd);
    for (int i = 0; i < 4; i++) rt_spawn(&th[n++], 0, history_main, NULL);

    /* Evenements : un avion toutes les 200 ms, une panne de porte toutes les 500 ms. */
    for (int k = 0; k < seconds * 10; k++) {
        sleep_until(t0 + (uint64_t)k * 100 * MS);
        msg_t m;
        if (k % 2 == 0) { msg_make(&m, MSG_ARRIVAL, "SIM", "flight=TU701,delay=25"); queue_push(&q_flight, &m); }
        if (k % 5 == 0) { msg_make(&m, MSG_GATE_DOWN, "SIM", "gate=G12"); queue_push(&q_alert, &m); }
    }
    sleep_until(mono_ns() + 300 * MS);
    atomic_store(&stop, 1);
    queue_close(&q_alert); queue_close(&q_ai); queue_close(&q_dec);
    for (int i = 0; i < n; i++) pthread_join(th[i], NULL);
    rt_task_t *all[] = { &task[ALR], &task[FLT], &task[DEC], &task[GND], &task[AI] };
    rt_report(stdout, all, NB_TASKS);
    printf("%d decisions ; analyse historique : %ld tranches de 5 ms dans le temps libre\n", atomic_load(&decided), atomic_load(&history));
    return csv ? rt_csv(csv, fifo ? "fifo" : "sans_priorite", all, NB_TASKS) : 0;
}
