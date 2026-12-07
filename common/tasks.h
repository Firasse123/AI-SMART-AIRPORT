/* tasks.h - Table unique des taches temps reel du systeme.
 * Priorites attribuees par Deadline Monotonic : deadline plus courte => priorite plus haute.
 * A deadline egale (FLT et DEC), la surveillance periodique passe devant.
 * lab/sched.py relit ce tableau pour l'etude RM / DM / EDF : garder une tache par ligne. */
#ifndef TASKS_H
#define TASKS_H
#include "rt.h"

enum { ALR, FLT, DEC, GND, AI, NB_TASKS };

static const rt_def_t TASKS[NB_TASKS] = {
    /*        nom    role                          criticite   type       T    D   C  prio */
    [ALR] = { "ALR", "alerte porte en panne",      "critique", SPORADIC,  500,  50,  5, 90 },
    [FLT] = { "FLT", "surveillance des vols",      "haute",    PERIODIC,  100, 100, 20, 80 },
    [DEC] = { "DEC", "decision et ordre de passage", "haute",  SPORADIC,  200, 100, 15, 78 },
    [GND] = { "GND", "surveillance du sol",        "moyenne",  PERIODIC,  200, 150, 20, 75 },
    [AI]  = { "AI",  "prediction du risque",       "moyenne",  SPORADIC,  200, 200, 20, 70 },
};

/* Si le noeud IA n'a pas repondu dans ce delai, le noeud C decide seul avec une regle simple. */
#define GUARD_MS     150
/* Exigence de bout en bout : avion annonce -> decision recue par A. Pire cas calcule sur un coeur :
 * 100 (attente de FLT) + 25 (R de FLT) + 150 (garde) + 40 (R de DEC) = 315 ms, hors reseau. */
#define E2E_MS       350

/* Les travaux d'escale (guides par l'IA) vivent dans une bande basse : le risque change l'ordre
 * ENTRE les vols, jamais l'ordre entre un vol et une tache ci-dessus. */
#define PRIO_JOB_MIN 10
#define PRIO_JOB_MAX 30
_Static_assert(PRIO_JOB_MAX < 70, "un travail guide par l'IA ne doit jamais depasser une tache temps reel");
#endif
