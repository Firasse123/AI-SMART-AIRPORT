#include "flights.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

#define MAX_PLAN 64
static flight_t plan[MAX_PLAN];
static int n_plan;

int flights_load(const char *path) {
    FILE *f = fopen(path, "r");
    char line[200];
    if (!f) { perror(path); return -1; }
    n_plan = 0;
    while (n_plan < MAX_PLAN && fgets(line, sizeof line, f)) {
        flight_t *v = &plan[n_plan];
        int ah, am, dh, dm;
        if (line[0] == '#' || isspace((unsigned char)line[0])) continue;
        if (sscanf(line, "%15[^,],%d:%d,%d:%d,%lf,%lf,%lf,%3[A-Z0-9]", v->name, &ah, &am, &dh, &dm,
                   &v->pax, &v->bags, &v->fuel, v->gate) != 9) {
            fprintf(stderr, "%s : ligne invalide : %s", path, line); fclose(f); return -1;
        }
        v->arr = ah * 60 + am; v->dep = dh * 60 + dm;
        n_plan++;
    }
    fclose(f);
    return n_plan;
}

const flight_t *flight_find(const char *name) {
    size_t len = strlen(name);
    if (len && islower((unsigned char)name[len - 1])) len--;
    for (int i = 0; i < n_plan; i++)
        if (strlen(plan[i].name) == len && !strncmp(plan[i].name, name, len)) return &plan[i];
    return NULL;
}
