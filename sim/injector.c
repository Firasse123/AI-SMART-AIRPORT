/* injector.c - Injecteur d'evenements : joue un scenario en temps simule accelere.
 * Usage : bin/injector [-s scenario] [-x VOL.cle=val | -x cle=val]... [-l charge] [-m ms_par_minute] [-n]
 *   -n : n'envoie rien, affiche seulement la chronologie (verification d'un scenario) */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include "scenario.h"

int main(int argc, char **argv) {
    const char *path = "scenarios/reference.txt";
    char *over[32];
    int n_over = 0, load = 1, dry = 0, opt;
    double min_ms = getenv("MIN_MS") ? atof(getenv("MIN_MS")) : 50;
    while ((opt = getopt(argc, argv, "s:x:l:m:n")) != -1) switch (opt) {
        case 's': path = optarg; break;
        case 'x': if (n_over < 32) over[n_over++] = optarg; break;
        case 'l': load = atoi(optarg); break;
        case 'm': min_ms = atof(optarg); break;
        case 'n': dry = 1; break;
        default: fprintf(stderr, "usage: %s [-s scenario] [-x [VOL.]cle=val] [-l charge] [-m ms] [-n]\n", argv[0]); return 2;
    }
    if (load < 1 || load > 25 || min_ms <= 0) { fprintf(stderr, "charge entre 1 et 25, duree > 0\n"); return 2; }
    static event_t ev[MAX_EVENTS];
    int n = scenario_load(path, over, n_over, load, ev);
    if (n <= 0) return 1;
    printf("Scenario %s : %d evenements, 1 minute simulee = %g ms\n", path, n, min_ms);
    struct timespec next;
    clock_gettime(CLOCK_MONOTONIC, &next);
    for (int i = 0; i < n; i++) {
        if (i && ev[i].minute > ev[i - 1].minute) {
            long long ns = next.tv_nsec + (long long)((ev[i].minute - ev[i - 1].minute) * min_ms * 1e6);
            next.tv_sec += ns / 1000000000LL; next.tv_nsec = ns % 1000000000LL;
            if (!dry) clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL);
        }
        printf("%02d:%02d  -> %c  %-10s %s\n", ev[i].minute / 60, ev[i].minute % 60,
               event_target(ev[i].type), msg_name(ev[i].type), ev[i].body);
        fflush(stdout);
    }
    return 0;
}
