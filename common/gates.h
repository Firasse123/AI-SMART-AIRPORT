/* gates.h - Portes d'embarquement : SEMAPHORE compteur + MUTEX.
 *   semaphore : nombre de portes libres (un permis par porte) ;
 *   mutex     : section critique "choisir une porte puis la marquer occupee".
 * Ordre fixe : semaphore puis mutex. Aucune fonction ne bloque en attendant une porte : le noeud A
 * garde lui-meme la liste des vols en attente, pour pouvoir les reordonner selon le risque. */
#ifndef GATES_H
#define GATES_H

#define GATE_NAME 4
void gates_init(void);
/* Porte prevue si possible, sinon au contact, sinon eloignee. 0 si reservee, -1 si aucune n'est libre. */
int  gate_reserve(const char *flight, const char *planned, char out[GATE_NAME]);
int  gate_release(const char *gate);            /* -1 si inconnue ou deja libre */
int  gate_down(const char *gate);               /* hors service ; une porte occupee le devient a sa liberation */
int  gate_remote(const char *gate);             /* 1 si eloignee */
int  gates_free(void);
extern void (*gate_test_hook)(void);            /* tests : appele entre le choix et le marquage */
#endif
