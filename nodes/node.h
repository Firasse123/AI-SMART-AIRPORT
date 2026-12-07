/* node.h - Socle commun aux quatre noeuds : demarrage, arret propre, journal, bilan.
 *
 * Journal : une ligne par fait, sur la sortie standard :   horodatage_us NOEUD FAIT cle=val,cle=val
 * Une tache temps reel ne fait que deposer sa ligne dans une file : c'est un thread ordinaire qui ecrit.
 * Variables : MIN_MS (duree d'une minute simulee, defaut 50 ms), RT_BURN=1 (chaque tache consomme
 * vraiment son temps reserve C, pour charger le processeur), FLIGHTS (fichier des vols). */
#ifndef NODE_H
#define NODE_H
#include "flights.h"
#include "net.h"
#include "params.h"
#include "queue.h"
#include "rt.h"
#include "tasks.h"

#define MAX_ACTIVE 256                      /* escales simultanees au maximum */

extern atomic_int stop;
extern double min_ns;                       /* une minute simulee, en ns */

void node_init(char self, void (*on_msg)(const msg_t *));
void node_log(const char *fact, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void node_send(char dest, msg_type_t t, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
void node_work(const rt_def_t *def);        /* consomme C si RT_BURN est actif */
/* Attend SIGINT ou SIGTERM en publiant les mesures chaque seconde, puis ferme les files et ecrit le bilan. */
int  node_wait(queue_t *const *queues, int nq, rt_task_t *const *tasks, int nt);
#endif
