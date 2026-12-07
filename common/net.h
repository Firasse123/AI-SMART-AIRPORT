/* net.h - Echange de messages entre noeuds par TCP.
 *   - une connexion persistante par destination : l'ordre des messages est conserve ;
 *   - une file de sortie et un thread d'envoi par destination : une tache temps reel depose son
 *     message et repart, elle n'attend JAMAIS le reseau ;
 *   - destination absente : reconnexion, puis messages perdus comptes et signales.
 * Adresses : 127.0.0.1, ports 5601 (A) a 5604 (D). Sur plusieurs machines, definir les memes variables
 * partout : NODE_A=192.168.1.10:5601 NODE_B=... (le noeud ecoute alors sur toutes ses interfaces).
 * PORT_BASE change le premier port (defaut 5601). */
#ifndef NET_H
#define NET_H
#include "msg.h"

#define PRIO_NET 92        /* threads reseau : tres courts, et sans eux aucune tache n'est activee */

typedef struct { long sent, received, dropped, invalid; double lat_avg_ms, lat_max_ms; } net_stats_t;

/* self : 'A'..'D' ecoute et appelle on_msg pour chaque message (dans un thread reseau : faire court,
 * deposer dans une file) ; 'S' envoie seulement. 0 si succes. */
int  net_start(char self, void (*on_msg)(const msg_t *));
int  net_send(char dest, const msg_t *m);        /* jamais bloquant ; -1 si la file de sortie est pleine */
void net_stats(net_stats_t *s);                  /* latence : creation -> reception, memes horloges supposees */
void net_stop(void);                             /* vide les files de sortie puis s'arrete */
int  net_connect(char dest, int timeout_ms);     /* socket connecte, -1 si echec (banc d'essai) */
extern void (*net_on_link)(char dest, int up);   /* facultatif : liaison perdue ou retablie */
#endif
