/* msg.h - Format des messages echanges entre les noeuds.
 * Une ligne de texte par message :   id;TYPE;origine;horodatage_ns;cle=valeur,cle=valeur
 * Exemple :                          7;ARRIVAL;SIM;1765...;flight=TU701,delay=25
 * Le texte est un peu plus lourd que du binaire, mais lisible dans les journaux et dans netcat. */
#ifndef MSG_H
#define MSG_H
#include <stddef.h>
#include <stdint.h>

#define MSG_BODY 256
#define MSG_LINE 384

typedef enum {
    MSG_NONE = 0,
    /* evenements exterieurs (injecteur) */
    MSG_ARRIVAL,      /* -> A : flight, delay */
    MSG_GATE_DOWN,    /* -> A : gate (alerte critique, deadline 50 ms) */
    MSG_SEC_QUEUE,    /* -> D : n (personnes au controle de securite) */
    MSG_CREW_DOWN,    /* -> D : une equipe bagages indisponible */
    MSG_TRUCK_DOWN,   /* -> D : un camion indisponible */
    MSG_WEATHER,      /* -> D : rain (0 ou 1) */
    /* messages internes */
    MSG_PREDICT,      /* A -> B : variables du vol */
    MSG_FLIGHT,       /* A -> C : vol connu, demarre le delai de garde de l'IA */
    MSG_CONTEXT,      /* D -> B : securite, ressources libres, meteo */
    MSG_RISK,         /* B -> C : flight, risk */
    MSG_GATE_REQ,     /* C -> A : flight, prio */
    MSG_GATE_OK,      /* A -> C : flight, gate */
    MSG_START,        /* C -> D : demarrer l'escale */
    MSG_PRIO,         /* C -> A et D : priorite actualisee d'un vol en attente */
    MSG_DONE,         /* D -> C : escale terminee, retard au depart */
    MSG_GATE_FREE,    /* C -> A : liberer la porte */
    MSG_FORGET,       /* C -> B : vol termine, plus de recalcul */
    MSG_PING,         /* mesure reseau */
    MSG_PONG,
    MSG_COUNT
} msg_type_t;

typedef struct {
    uint64_t   id;
    msg_type_t type;
    char       origin[8];
    uint64_t   ts_ns;            /* CLOCK_REALTIME : horodatage lisible entre machines */
    char       body[MSG_BODY];
} msg_t;

const char *msg_name(msg_type_t t);
msg_type_t  msg_type(const char *name);          /* MSG_NONE si inconnu */

/* Cree un message : identifiant unique dans le processus, horodatage, corps au format printf.
 * Retourne -1 si le corps est trop long (jamais de troncature silencieuse). */
int msg_make(msg_t *m, msg_type_t t, const char *origin, const char *fmt, ...)
    __attribute__((format(printf, 4, 5)));
int msg_format(const msg_t *m, char *line, size_t n);   /* longueur ecrite ('\n' compris), -1 si trop long */
int msg_parse(const char *line, msg_t *m);              /* 0 si valide */

/* Lecture du corps */
int      msg_str(const msg_t *m, const char *key, char *out, size_t n);  /* 0 si trouve et complet */
double   msg_num(const msg_t *m, const char *key, double def);
uint64_t msg_u64(const msg_t *m, const char *key, uint64_t def);
#endif
