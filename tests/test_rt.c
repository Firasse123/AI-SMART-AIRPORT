#include <string.h>
#include "check.h"
#include "queue.h"
#include "tasks.h"

enum { PRODUCERS = 4, EACH = 5000 };
static queue_t q;
static atomic_int got;
static atomic_long sum;

static void *producer(void *arg) {
    long base = (long)arg * EACH;
    for (int i = 0; i < EACH; i++) {
        msg_t m;
        msg_make(&m, MSG_PING, "T", "v=%ld", base + i);
        while (queue_push(&q, &m)) sched_yield();
    }
    return NULL;
}
static void *consumer(void *arg) {
    (void)arg;
    item_t it;
    while (!queue_pop(&q, &it)) { atomic_fetch_add(&got, 1); atomic_fetch_add(&sum, (long)msg_num(&it.msg, "v", 0)); }
    return NULL;
}
static void tick(void *arg) { (*(int *)arg)++; }

int main(void) {
    /* producteurs / consommateurs : rien de perdu, rien en double */
    pthread_t p[PRODUCERS], c[3];
    queue_init(&q);
    for (long i = 0; i < PRODUCERS; i++) pthread_create(&p[i], NULL, producer, (void *)i);
    for (int i = 0; i < 3; i++) pthread_create(&c[i], NULL, consumer, NULL);
    for (int i = 0; i < PRODUCERS; i++) pthread_join(p[i], NULL);
    queue_close(&q);
    for (int i = 0; i < 3; i++) pthread_join(c[i], NULL);
    long n = PRODUCERS * EACH;
    CHECK(got == n);
    CHECK(sum == n * (n - 1) / 2);

    /* file pleine : refus immediat, jamais d'attente */
    static queue_t full;
    msg_t m;
    item_t it;
    queue_init(&full);
    msg_make(&m, MSG_PING, "T", "v=1");
    for (int i = 0; i < QUEUE_CAP; i++) CHECK(queue_push(&full, &m) == 0);
    CHECK(queue_push(&full, &m) == -1);
    CHECK(queue_try_pop(&full, &it) == 0 && queue_push(&full, &m) == 0);

    /* periodicite sans derive : 20 periodes de 10 ms */
    static const rt_def_t def = { "T", "test", "-", PERIODIC, 10, 10, 1, 50 };
    rt_task_t t;
    atomic_int stop = 0;
    int ticks = 0;
    rt_init();
    rt_task_init(&t, &def);
    uint64_t t0 = mono_ns() + 10 * MS;
    rt_periodic_t per = { &t, tick, &ticks, &stop, t0 };
    pthread_t th;
    CHECK(rt_spawn(&th, 50, rt_periodic, &per) == 0);
    sleep_until(t0 + 195 * MS);
    atomic_store(&stop, 1);
    pthread_join(th, NULL);
    CHECK(ticks >= 19 && ticks <= 20);

    /* mesures et fautes */
    static const rt_def_t d5 = { "D", "test", "-", SPORADIC, 100, 5, 1, 0 };
    rt_task_init(&t, &d5);
    rt_job_t j = rt_begin(mono_ns());
    burn_ms(8);
    CHECK(rt_end(&t, j) >= 8 * MS && t.misses == 1 && t.c_max >= 8 * MS);

    /* priorites Deadline Monotonic dans la table */
    for (int i = 0; i < NB_TASKS; i++) for (int k = 0; k < NB_TASKS; k++)
        if (TASKS[i].deadline_ms < TASKS[k].deadline_ms) CHECK(TASKS[i].prio > TASKS[k].prio);
    return CHECK_END("test_rt");
}
