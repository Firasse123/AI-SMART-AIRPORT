/* model.h - Prediction du risque de depart en retard, en C pur.
 * Reseau de neurones a une couche cachee, entraine en Python (ai/train.py) et exporte dans
 * model_weights.h. Nombre d'operations constant, aucune allocation, aucun appel systeme :
 * le temps d'execution est previsible, ce qui convient a une tache temps reel. */
#ifndef MODEL_H
#define MODEL_H

/* Meme ordre que FEATURES dans ai/ops.py */
enum { F_DELAY, F_SCHED_TURN, F_PAX, F_BAGS, F_FUEL, F_SEC_QUEUE, F_CREWS, F_TRUCKS, F_RAIN, F_REMOTE, NB_FEATURES };

double model_risk(const double x[NB_FEATURES]);      /* probabilite dans [0, 1] */
/* Regle de repli sans IA, si le noeud B ne repond pas : retard et marge seulement. */
double fallback_risk(double delay_min, double sched_turn_min, double pax);
const char *risk_level(double risk);                 /* FAIBLE, MOYEN, CRITIQUE */
#endif
