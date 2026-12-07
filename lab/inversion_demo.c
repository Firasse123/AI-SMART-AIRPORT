/* inversion_demo.c - Inversion de priorite sur un coeur, sans puis avec heritage de priorite.
 * Une escale (priorite 10) tient le verrou des portes pendant 10 ms ; une tache moyenne (50) occupe
 * le processeur 100 ms ; l'alerte (90, deadline 50 ms) a besoin du verrou. A lancer en root. */
#include <stdlib.h>
#include <unistd.h>
#include "rt.h"

static pthread_mutex_t lock;
static uint64_t t0, response;

static void *low(void *a)    { pthread_mutex_lock(&lock); sleep_until(t0); burn_ms(10); pthread_mutex_unlock(&lock); return a; }
static void *medium(void *a) { sleep_until(t0 + 2 * MS); burn_ms(100); return a; }
static void *high(void *a) {
    sleep_until(t0 + 1 * MS);
    pthread_mutex_lock(&lock); pthread_mutex_unlock(&lock);
    response = mono_ns() - (t0 + 1 * MS);
    return a;
}

static void run(const char *label) {
    pthread_t t[3];
    t0 = mono_ns() + 20 * MS;
    rt_spawn(&t[0], 10, low, NULL);
    usleep(5000);                       /* laisse l'escale prendre le verrou */
    rt_spawn(&t[1], 50, medium, NULL);
    rt_spawn(&t[2], 90, high, NULL);
    for (int i = 0; i < 3; i++) pthread_join(t[i], NULL);
    printf("  %-26s reponse de l'alerte : %6.1f ms   (deadline 50 ms : %s)\n", label,
           (double)response / (double)MS, response > 50 * MS ? "DEPASSEE" : "respectee");
}

int main(void) {
    setenv("RT_CPU", "0", 0);
    int fifo = rt_init();
    printf("Inversion de priorite (%s)\n", rt_mode());
    if (!fifo) { printf("  SCHED_FIFO est necessaire : lancer en root\n"); return 1; }
    pthread_mutex_init(&lock, NULL);
    run("mutex ordinaire");
    mutex_init_pi(&lock);
    run("mutex avec heritage");
    return 0;
}
