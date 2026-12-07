# Milestone 3 : tâches temps réel et threads POSIX

## Les tâches (`common/tasks.h`)
| Tâche | Rôle | Type | T (ms) | D (ms) | Budget C (ms) | Priorité | Criticité |
|---|---|---|---:|---:|---:|---:|---|
| **ALR** | retirer une porte en panne | sporadique | ≥ 500 | **50** | 5 | 90 | critique |
| **FLT** | surveiller les vols | périodique | 100 | 100 | 20 | 80 | haute |
| **DEC** | décider l'ordre de passage | sporadique | ≥ 200 | 100 | 15 | 78 | haute |
| **GND** | surveiller le sol | périodique | 200 | 150 | 20 | 75 | moyenne |
| **AI** | prédire le risque | sporadique | ≥ 200 | 200 | 20 | 70 | moyenne |
| Escales | travaux de chaque vol | apériodique | – | – | – | 10 à 30 | guidée par l'IA |
| Historique | analyse de fond | apériodique | – | – | – | aucune | basse |

Pour une tâche sporadique, T est l'intervalle minimal supposé entre deux événements. Le budget est un
pire cas **supposé**, volontairement large : le vrai calcul de l'IA prend moins d'une milliseconde.

**Pourquoi ces priorités ?** Deadline Monotonic : la deadline la plus courte passe devant. ALR est rare,
mais doit réagir en 50 ms, sinon un avion peut être envoyé vers une porte en panne.

**Comment l'IA cohabite avec le critique ?** Les travaux guidés par l'IA restent entre 10 et 30, toujours
sous les tâches temps réel. Ce garde-fou est vérifié à la compilation (`_Static_assert`).

## Implémentation (`common/rt.c`)
- **Périodes sans dérive** : réveil à une date absolue (`clock_nanosleep`, `TIMER_ABSTIME`).
- **Priorités strictes** : `SCHED_FIFO` ; sans les droits, le programme se replie et l'annonce.
- **Mémoire verrouillée** (`mlockall`) : pas de défaut de page au mauvais moment.
- **Héritage de priorité** sur les mutex : une tâche urgente n'attend pas derrière une tâche moyenne.
- **Files bornées** (`common/queue.c`) entre threads : déposer un message ne bloque jamais.

## Expérience : avec et sans priorités
`bin/rt_demo` lance les cinq tâches **sur un seul cœur**, avec quatre threads d'analyse qui occupent tout
le temps libre. Chaque activation consomme son budget complet. Durée : 10 s, WSL2.

| Tâche | D (ms) | R max avec SCHED_FIFO | Fautes | R max sans priorité | Fautes |
|---|---:|---:|---:|---:|---:|
| ALR | 50 | 5,0 ms | **0** / 20 | 50,1 ms | 1 / 20 |
| FLT | 100 | 25,0 ms | **0** / 103 | 2 984 ms | 74 / 74 |
| DEC | 100 | 15,1 ms | **0** / 50 | 147 ms | 43 / 50 |
| GND | 150 | 45,1 ms | **0** / 51 | 173 ms | 24 / 51 |
| AI | 200 | 55,8 ms | **0** / 50 | 169 ms | 0 / 50 |

Les temps mesurés correspondent au calcul : le pire cas de FLT vaut 5 (ALR) + 20 = 25 ms.
Sans priorités, le noyau partage le temps équitablement avec l'analyse de fond et 142 deadlines sont ratées.

```bash
make && sudo ./bin/rt_demo          # avec priorités
RT_FIFO=0 ./bin/rt_demo             # sans
```
Données brutes : `results/m3/taches.csv`. Ces mesures sont des observations, pas une preuve : WSL2 n'est
pas un système temps réel strict.
