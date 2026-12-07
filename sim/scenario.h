/* scenario.h - Lecture d'un scenario et date d'injection de chaque evenement. */
#ifndef SCENARIO_H
#define SCENARIO_H
#include "msg.h"

#define MAX_EVENTS 512
typedef struct { int minute; msg_type_t type; char body[MSG_BODY]; } event_t;

/* Charge le fichier. overrides : "TU701.delay=25" (un vol) ou "n=150" (toute cle de ce nom).
 * load > 1 : chaque ARRIVAL est copiee (TU701, TU701b, TU701c...) pour les essais de charge.
 * Retourne le nombre d'evenements, -1 en cas d'erreur (message deja affiche). */
int  scenario_load(const char *path, char *const *overrides, int n_over, int load, event_t ev[MAX_EVENTS]);
char event_target(msg_type_t t);      /* 'A' ou 'D' ; 0 si ce n'est pas un evenement exterieur */
#endif
