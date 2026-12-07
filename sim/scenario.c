#define _GNU_SOURCE
#include "scenario.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

char event_target(msg_type_t t) {
    switch (t) {
    case MSG_ARRIVAL: case MSG_GATE_DOWN: return 'A';
    case MSG_SEC_QUEUE: case MSG_CREW_DOWN: case MSG_TRUCK_DOWN: case MSG_WEATHER: return 'D';
    default: return 0;
    }
}

/* Valeur de remplacement de "key" pour ce vol, ou NULL. */
static const char *override_for(char *const *over, int n, const char *flight, const char *key) {
    for (int i = n - 1; i >= 0; i--) {
        const char *eq = strchr(over[i], '='), *dot = memchr(over[i], '.', (size_t)(eq - over[i]));
        const char *k = dot ? dot + 1 : over[i];
        if (dot && (strlen(flight) != (size_t)(dot - over[i]) || strncmp(over[i], flight, strlen(flight)))) continue;
        if (strlen(key) == (size_t)(eq - k) && !strncmp(k, key, strlen(key))) return eq + 1;
    }
    return NULL;
}

int scenario_load(const char *path, char *const *over, int n_over, int load, event_t ev[MAX_EVENTS]) {
    for (int i = 0; i < n_over; i++) if (!strchr(over[i], '=')) {
        fprintf(stderr, "remplacement invalide (cle=valeur attendu) : %s\n", over[i]);
        return -1;
    }
    FILE *f = fopen(path, "r");
    if (!f) { perror(path); return -1; }
    char line[300];
    int n = 0, no = 0;
    while (fgets(line, sizeof line, f)) {
        char *save = NULL, *hour = strtok_r(line, " \t\r\n", &save);
        no++;
        if (!hour || hour[0] == '#') continue;
        char *type = strtok_r(NULL, " \t\r\n", &save);
        int h, m;
        msg_type_t t = type ? msg_type(type) : MSG_NONE;
        if (sscanf(hour, "%d:%d", &h, &m) != 2 || !event_target(t)) {
            fprintf(stderr, "%s:%d : evenement invalide\n", path, no); fclose(f); return -1;
        }
        char flight[16] = "", keys[8][24], vals[8][24];
        int k = 0;
        for (char *kv; (kv = strtok_r(NULL, " \t\r\n", &save)) && k < 8; k++)
            if (sscanf(kv, "%23[^=]=%23s", keys[k], vals[k]) != 2) {
                fprintf(stderr, "%s:%d : cle=valeur attendu, lu %s\n", path, no, kv); fclose(f); return -1;
            } else if (!strcmp(keys[k], "flight")) snprintf(flight, sizeof flight, "%.15s", vals[k]);
        int copies = t == MSG_ARRIVAL ? load : 1;
        for (int c = 0; c < copies; c++) {
            if (n == MAX_EVENTS) { fprintf(stderr, "trop d'evenements (max %d)\n", MAX_EVENTS); fclose(f); return -1; }
            event_t *e = &ev[n++];
            *e = (event_t){ .minute = h * 60 + m, .type = t };
            for (int i = 0; i < k; i++) {
                const char *v = override_for(over, n_over, flight, keys[i]);
                size_t len = strlen(e->body);
                snprintf(e->body + len, sizeof e->body - len, "%s%s=%s", i ? "," : "", keys[i], v ? v : vals[i]);
                if (c && !strcmp(keys[i], "flight")) {         /* copie de charge : TU701b, TU701c... */
                    len = strlen(e->body);
                    snprintf(e->body + len, sizeof e->body - len, "%c", 'a' + c);
                }
            }
        }
    }
    fclose(f);
    return n;
}
