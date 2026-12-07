#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "check.h"
#include "gates.h"
#include "pool.h"
#include "rt.h"

/* --- portes sous forte concurrence : jamais deux vols sur une porte --- */
static atomic_int inside[3], double_use;
static void *gate_user(void *arg) {
    unsigned seed = (unsigned)(uintptr_t)arg;
    char g[GATE_NAME];
    for (int i = 0; i < 20000; i++) {
        if (gate_reserve("X", rand_r(&seed) % 2 ? "G15" : "G18", g)) { sched_yield(); continue; }
        int k = g[2] == '2' ? 0 : g[2] == '5' ? 1 : 2;
        if (atomic_fetch_add(&inside[k], 1)) atomic_fetch_add(&double_use, 1);
        atomic_fetch_sub(&inside[k], 1);
        gate_release(g);
    }
    return NULL;
}

static void test_gates(void) {
    char a[GATE_NAME], b[GATE_NAME], c[GATE_NAME], d[GATE_NAME];
    gates_init();
    CHECK(!gate_reserve("TU703", "G15", a) && !strcmp(a, "G15"));      /* porte prevue */
    CHECK(!gate_reserve("TU704", "G15", b) && !strcmp(b, "G12"));      /* occupee : porte au contact */
    CHECK(!gate_reserve("TU701", "G12", c) && !strcmp(c, "G18"));      /* sinon porte eloignee */
    CHECK(gate_reserve("TU702", "G12", d) == -1);
    CHECK(gate_remote("G18") && !gate_remote("G12"));
    CHECK(gate_down("G12") == 0 && gate_release("G12") == 0);          /* occupee : sort du service apres */
    CHECK(gates_free() == 0 && gate_reserve("TU702", "G12", d) == -1);
    CHECK(gate_release("G12") == -1 && gate_release("G99") == -1 && gate_down("G99") == -1);
    CHECK(gate_release("G15") == 0 && gate_release("G15") == -1);      /* double liberation refusee */
    CHECK(gates_free() == 1 && !gate_reserve("TU702", "G12", d) && !strcmp(d, "G15"));
    /* concurrence, avec une porte qui tombe en panne au milieu */
    gates_init();
    pthread_t t[8];
    for (uintptr_t i = 0; i < 8; i++) pthread_create(&t[i], NULL, gate_user, (void *)(i + 1));
    usleep(1000);
    gate_down("G12");
    for (int i = 0; i < 8; i++) pthread_join(t[i], NULL);
    CHECK(double_use == 0);
    CHECK(gates_free() == 2);
    CHECK(!gate_reserve("A", "G12", a) && !gate_reserve("B", "G12", b) && gate_reserve("C", "G12", c) == -1);
}

/* --- moniteur : ordre de passage --- */
static pool_t pool;
static char order[8][16];
static atomic_int served;
typedef struct { const char *flight; double prio; } req_t;
static void *pool_user(void *arg) {
    req_t *r = arg;
    if (pool_acquire(&pool, r->flight, r->prio, NULL)) return NULL;
    snprintf(order[atomic_fetch_add(&served, 1)], 16, "%s", r->flight);
    pool_release(&pool);
    return NULL;
}
static void run_order(req_t *r, int n, double aging, const char *raise, double to) {
    pthread_t t[8];
    pool_init(&pool, 1, aging);
    atomic_store(&served, 0);
    pool_acquire(&pool, "OCCUPE", 0, NULL);
    for (int i = 0; i < n; i++) {
        pthread_create(&t[i], NULL, pool_user, &r[i]);
        while (pool_waiting(&pool) != i + 1) usleep(200);
        usleep(10000);
    }
    if (raise) pool_set_prio(&pool, raise, to);
    pool_release(&pool);
    for (int i = 0; i < n; i++) pthread_join(t[i], NULL);
}

static void test_pool(void) {
    req_t ai[] = { { "TU702", .20 }, { "TU703", .65 }, { "TU701", .95 } }, fixed[] = { { "TU702", 0 }, { "TU703", 0 }, { "TU701", 0 } };
    run_order(ai, 3, 0, NULL, 0);
    CHECK(!strcmp(order[0], "TU701") && !strcmp(order[1], "TU703") && !strcmp(order[2], "TU702"));
    run_order(fixed, 3, 1e-12, NULL, 0);
    CHECK(!strcmp(order[0], "TU702") && !strcmp(order[1], "TU703") && !strcmp(order[2], "TU701"));
    run_order(ai, 3, 0, "TU702", .99);                     /* le risque change pendant l'attente */
    CHECK(!strcmp(order[0], "TU702"));
    run_order(ai, 3, 1e-6, NULL, 0);                       /* anciennete tres forte : pas de famine */
    CHECK(!strcmp(order[0], "TU702"));

    pool_init(&pool, 2, 0);
    CHECK(pool_fail(&pool) == 1 && pool_free(&pool) == 1);
    CHECK(pool_fail(&pool) == 1);                          /* la derniere unite reste */
    pool_init(&pool, 2, 0);
    pool_acquire(&pool, "A", 0, NULL); pool_acquire(&pool, "B", 0, NULL);
    CHECK(pool_fail(&pool) == 1);                          /* tout est occupe : retrait a la liberation */
    pool_release(&pool);
    CHECK(pool_free(&pool) == 0);
    pool_release(&pool);
    CHECK(pool_free(&pool) == 1);
    pool_acquire(&pool, "A", 0, NULL);
    pthread_t t;
    req_t blocked = { "Z", 0 };
    atomic_store(&served, 0);
    pthread_create(&t, NULL, pool_user, &blocked);
    while (!pool_waiting(&pool)) usleep(200);
    pool_close(&pool);                                     /* arret propre : personne ne reste bloque */
    pthread_join(t, NULL);
    CHECK(served == 0 && pool_waiting(&pool) == 0);
}

int main(void) { test_gates(); test_pool(); return CHECK_END("test_sync"); }
