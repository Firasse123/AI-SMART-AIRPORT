/* flights.h - Programme des vols (data/flights.csv). */
#ifndef FLIGHTS_H
#define FLIGHTS_H

#define FLIGHT_NAME 16
typedef struct { char name[FLIGHT_NAME]; int arr, dep; double pax, bags, fuel; char gate[4]; } flight_t;

int flights_load(const char *path);              /* nombre de vols, -1 si erreur (deja affichee) */
/* NULL si inconnu. "TU701b", copie de charge creee par l'injecteur, donne les donnees de TU701. */
const flight_t *flight_find(const char *name);
#endif
