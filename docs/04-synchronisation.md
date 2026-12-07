# Milestone 4 : sémaphores, moniteurs et accès concurrents

## Ressources partagées et protection choisie
| Ressource | Qui y accède en même temps | Protection | Pourquoi |
|---|---|---|---|
| Portes G12, G15, G18 (`common/gates.c`) | threads de porte, alerte de panne | **sémaphore compteur + mutex** | le sémaphore compte les portes libres, le mutex rend indivisible « choisir puis marquer » |
| Équipes bagages (3) et camions (2) (`common/pool.c`) | un thread par escale | **moniteur** (mutex + conditions) | un sémaphore ne permet pas de choisir *qui* passe : ici, le vol au meilleur score |
| Files de messages (`common/queue.c`) | threads réseau et tâches | 2 sémaphores + mutex | producteur / consommateur borné |

**Pas d'interblocage :** toujours le sémaphore avant le mutex, et un thread n'attend jamais une
équipe en tenant un camion (ou l'inverse), donc aucune attente circulaire n'est possible.

**Pas de famine :** score = priorité du vol + 0,01 par minute d'attente (`AGING_PER_MIN`).

**Cas délicat :** une porte tombe en panne alors qu'un thread a déjà pris le permis qui la représentait.
Ce thread ne trouve plus de porte libre et abandonne le permis. Le compteur reste juste.

## Expérience 1 : provoquer le conflit
G12 est en panne, TU701 et TU702 demandent une porte au même instant. 1 000 essais.

| Version | Conflits (même porte pour deux vols) |
|---|---:|
| Sans protection | 1 |
| Sans protection, 50 µs entre le choix et le marquage | **1 000** |
| Sémaphore + mutex, avec la même attente de 50 µs | **0** |

La première ligne est la plus instructive : l'erreur est rare, donc un test rapide ne la verrait pas.

Huit escales pour trois équipes : un compteur non protégé laisse **8** escales travailler en même
temps, le moniteur jamais plus de **3**.

## Expérience 2 : inversion de priorité
Une escale (priorité 10) tient un verrou 10 ms, une tâche moyenne (50) occupe le processeur 100 ms et
l'alerte (90) a besoin du verrou.

| Verrou | Réponse de l'alerte | Deadline 50 ms |
|---|---:|---|
| Mutex ordinaire | 109,2 ms | dépassée |
| Mutex avec héritage de priorité | **9,2 ms** | respectée |

Tous les verrous partagés avec une tâche temps réel utilisent donc l'héritage (`mutex_init_pi`).

## Refaire l'expérience
```bash
make && ./bin/race_demo 1000 && sudo ./bin/inversion_demo
```
`tests/test_sync.c` ajoute 8 threads × 20 000 réservations pendant qu'une porte tombe en panne. Le test
a aussi été exécuté avec ThreadSanitizer, sans alerte.
