/* params.h - Parametres metier de l'escale (source UNIQUE).
 * Lus par le C (noeud D, simulation des operations) ET par Python (ai/ops.py analyse ce fichier) :
 * les donnees d'entrainement et le systeme en ligne utilisent donc les memes durees.
 * Durees en minutes simulees. Garder la forme "#define NOM valeur". */
#ifndef PARAMS_H
#define PARAMS_H

/* Ressources partagees */
#define NB_GATES        3      /* G12, G15 (au contact), G18 (eloignee) */
#define NB_CREWS        3      /* equipes bagages */
#define NB_TRUCKS       2      /* camions de carburant */

/* Anti-famine : chaque minute d'attente ajoute ce score a la priorite d'un vol.
 * Un vol sans risque finit donc par passer devant un vol critique arrive 100 min apres lui. */
#define AGING_PER_MIN   0.01

/* Durees : fixe + variable */
#define DEBOARD_BASE    4.0
#define DEBOARD_PAX     0.05   /* par passager */
#define BAGS_BASE       8.0
#define BAGS_BAG        0.10   /* par bagage */
#define FUEL_BASE       6.0
#define FUEL_TON        1.0    /* par tonne */
#define BOARD_BASE      6.0
#define BOARD_PAX       0.08   /* par passager */
#define RAIN_FACTOR     1.15   /* bagages et carburant sous la pluie */
#define REMOTE_MIN      6.0    /* navette vers la porte eloignee */
#define SEC_RATE        8.0    /* personnes controlees par minute */
#define SEC_FREE        10.0   /* attente de securite absorbee sans retarder l'embarquement */

/* Un depart est "en retard" a partir de 15 min (seuil D15 utilise par les compagnies) */
#define LATE_MIN        15.0

/* Seuils de risque */
#define RISK_MEDIUM     0.35
#define RISK_CRITICAL   0.75
#endif
