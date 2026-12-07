/* net_bench.c - Temps de communication entre deux processus selon le nombre de messages.
 * Le client envoie des PING a un debit fixe, le noeud B repond PONG sur la meme connexion.
 * L'aller-retour est compte depuis la date d'envoi PREVUE : si l'emetteur prend du retard parce que le
 * reseau sature, ce retard est compte aussi.      Usage : bin/net_bench [secondes] [fichier.csv] */
#define _GNU_SOURCE
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include "net.h"
#include "rt.h"

static int fd;
static long total;
static uint64_t *due, *rtt, last_pong;

static void ignore(const msg_t *m) { (void)m; }

static void *receiver(void *arg) {
    FILE *in = fdopen(dup(fd), "r");
    char line[MSG_LINE];
    msg_t m;
    (void)arg;
    for (long n = 0; n < total && fgets(line, sizeof line, in); n++) {
        uint64_t now = mono_ns();
        if (msg_parse(line, &m) || m.type != MSG_PONG || m.id >= (uint64_t)total) { fprintf(stderr, "reponse invalide\n"); exit(1); }
        rtt[m.id] = now - due[m.id];
        last_pong = now;
    }
    fclose(in);
    return NULL;
}

static int cmp(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}

int main(int argc, char **argv) {
    static const long RATES[] = { 100, 1000, 5000, 10000, 20000, 50000, 100000, 200000 };
    double secs = argc > 1 ? atof(argv[1]) : 2;
    FILE *csv = argc > 2 ? fopen(argv[2], "w") : NULL;
    setenv("PORT_BASE", "5801", 1);
    pid_t b = fork();
    if (!b) { if (net_start('B', ignore)) _exit(1); for (;;) pause(); }
    for (int i = 0; i < 50 && (fd = net_connect('B', 100)) < 0; i++) usleep(20000);
    if (fd < 0) { fprintf(stderr, "noeud B injoignable\n"); return 1; }
    if (csv) fprintf(csv, "debit_demande,debit_obtenu,moyen_us,median_us,p99_us,max_us\n");
    printf("%10s %10s %10s %10s %10s %10s\n", "msg/s", "obtenu", "moy us", "median us", "p99 us", "max us");
    for (size_t r = 0; r < sizeof RATES / sizeof *RATES; r++) {
        pthread_t th;
        double gap = 1e9 / (double)RATES[r], sum = 0;
        total = (long)((double)RATES[r] * secs);
        due = calloc((size_t)total, sizeof *due);
        rtt = calloc((size_t)total, sizeof *rtt);
        pthread_create(&th, NULL, receiver, NULL);
        uint64_t t0 = mono_ns() + 5 * MS;
        for (long i = 0; i < total; i++) due[i] = t0 + (uint64_t)((double)i * gap);
        for (long i = 0; i < total; i++) {
            char line[MSG_LINE];
            if (mono_ns() < due[i]) sleep_until(due[i]);
            /* Meme taille qu'un vrai PREDICT */
            int n = snprintf(line, sizeof line, "%ld;PING;A;%llu;flight=TU701,delay=25,turn=75,pax=240,bags=200,fuel=12,remote=0\n",
                             i, (unsigned long long)due[i]);
            if (send(fd, line, (size_t)n, MSG_NOSIGNAL) != n) { perror("send"); return 1; }
        }
        pthread_join(th, NULL);
        double got = (double)total / ((double)(last_pong - t0) / 1e9);
        for (long i = 0; i < total; i++) sum += (double)rtt[i] / 1000;
        qsort(rtt, (size_t)total, sizeof *rtt, cmp);
        double v[] = { sum / (double)total, (double)rtt[total / 2] / 1000, (double)rtt[total * 99 / 100] / 1000, (double)rtt[total - 1] / 1000 };
        printf("%10ld %10.0f %10.1f %10.1f %10.1f %10.1f\n", RATES[r], got, v[0], v[1], v[2], v[3]);
        if (csv) fprintf(csv, "%ld,%.0f,%.1f,%.1f,%.1f,%.1f\n", RATES[r], got, v[0], v[1], v[2], v[3]);
        free(due); free(rtt);
    }
    kill(b, SIGKILL); waitpid(b, NULL, 0);
    if (csv) fclose(csv);
    return 0;
}
