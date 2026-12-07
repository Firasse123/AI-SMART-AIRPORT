# Milestone 8 : système complet

## Lancer
```bash
make
sudo python3 dashboard.py                 # démonstration : http://localhost:8000
python3 airport.py                        # scénario de référence, chronologie et bilan dans le terminal
```
`airport.py` démarre les quatre nœuds, joue un scénario, attend le dernier départ et affiche le bilan.
`dashboard.py` fait de même en continu, avec des boutons pour injecter les événements à chaud.

## Chronologie du scénario de référence
Porte G12 en panne, 150 personnes à la sécurité, TU701 posé avec 25 min de retard. Extrait réel :

| Temps | Nœud | Fait |
|---:|---|---|
| 0,0 ms | injecteur | `GATE_DOWN` G12 |
| 0,1 ms | A | **alerte traitée en 0,023 ms** (deadline 50 ms) : G12 ne sera plus attribuée |
| 100,5 ms | injecteur | `SEC_QUEUE` 150 personnes |
| 177,2 ms | D | pris en compte au réveil suivant de GND |
| 350,3 ms | injecteur | `ARRIVAL` TU701, retard 25 min |
| 375,9 ms | A | TU701 relevé au réveil suivant de FLT |
| 377,0 ms | B | risque 0,954, critique |
| 378,0 ms | C | décision : priorité 0,95 |
| 378,8 ms | A | porte **G15** à la place de G12 |
| 4 278,6 ms | D | départ : escale de 78,5 min pour 75 prévues, retard 28,5 min |

**Du premier événement de l'avion à la décision finale : 28 ms**, dont 25 ms à attendre le réveil de FLT. Selon
l'instant d'arrivée dans la période, cette attente varie de 0 à 100 ms.

## Le système sous charge
Conditions volontairement dures : `SCHED_FIFO`, les quatre nœuds sur **un seul cœur**, chaque tâche consomme
réellement son temps réservé. Scénario `incidents`, pire cas de 3 essais (`results/m8/charge.csv`).
Temps de réponse maximal en ms, fautes entre parenthèses :

| Essai | ALR (D 50) | FLT (D 100) | DEC (D 100) | GND (D 150) | AI (D 200) | Événement → décision |
|---|---:|---:|---:|---:|---:|---:|
| Machine libre, 5 avions | 0,1 | 0,7 | 0,5 | 0,7 | 0,9 | 75 ms |
| Chargé, 5 avions | 5,0 | 20,9 | 35,4 | 63,4 | 132,5 | 164 ms |
| Chargé, 10 avions | 5,0 | 21,3 | 59,4 | 66,8 | **474,5** (36/360) | 293 ms, 27 décisions de secours sur 30 |
| Chargé, 20 avions | 5,0 | 26,1 | **197,1** (33/554) | **643,2** (12/602) | **1 546** (77/738) | **415 ms**, 21 hors exigence sur 60 |
| Chargé, 5 avions, nœud B arrêté | 5,0 | 21,1 | 51,0 | 53,5 | | 261 ms |

1. **Si le nombre d'avions double**, la tâche IA ne suit plus, mais toutes les décisions restent
   dans les 350 ms, grâce à la règle de secours.
2. **S'il quadruple**, un tiers des décisions dépasse l'exigence. Le système est hors de son domaine.
3. **L'alerte n'est jamais touchée** : 5 ms dans tous les cas, 0 faute. C'est l'effet des priorités fixes :
   la surcharge est payée par les tâches les moins prioritaires, surtout la tâche AI.
4. **Sans l'IA, l'aéroport continue** : il faut attendre les 150 ms de garde, et la priorité est moins fine.

### Un défaut trouvé grâce à cet essai
Au premier essai avec 20 avions, le système s'est bloqué. Le nœud A demandait une nouvelle prédiction pour **chaque**
avion en attente toutes les 5 minutes simulées : avec 18 avions, la tâche AI demandait plus de 100 % du
processeur et les escales, moins prioritaires, n'avançaient plus. A ne demande maintenant qu'une
réévaluation par période de la tâche AI (200 ms). Une activité dont le coût grandit avec la charge doit être bornée.

## Vérifications automatiques
`make test` lance les tests unitaires, puis `tests/test_system.py` avec les quatre vrais processus : scénario
du sujet, surcharge (aucune porte donnée deux fois ni après sa panne), nœud B absent, événements invalides, même
vol deux fois de suite.

## Démonstration
1. `sudo python3 dashboard.py`, ouvrir la page.
2. Cliquer **Porte G12 indisponible** : la porte passe en rouge, la chronologie donne le temps de réponse.
3. Cliquer **150 personnes à la sécurité**, puis **TU701 se pose, 25 min de retard** : risque 95 %, porte G15.
4. Changer les valeurs du retard, de la porte ou de la file et recommencer.
5. **Arrêter le nœud IA**, poser un avion : « règle de secours ». Relancer le nœud.
6. **Redémarrer**, puis **Le même, événements doublés** : 12 avions, aucune deadline ratée sur une machine libre.

### Réponses courtes aux questions du sujet
| Question | Réponse |
|---|---|
| Quelle tâche était critique ? | ALR : ne plus attribuer une porte en panne. |
| Quelle était sa deadline ? | 50 ms. Pire cas mesuré : 5 ms sur un cœur chargé. |
| Pourquoi avant une autre ? | Sa deadline est la plus courte, donc DM lui donne la plus haute priorité des tâches (90). `SCHED_FIFO` interrompt les autres. |
| Quelle ressource protège le sémaphore ? | Les portes : il compte les portes libres. Un mutex rend indivisible « choisir puis marquer occupée ». |
| Temps de réponse ? | Colonne « Pire réponse » pour les tâches, « Événement → décision » pour chaque vol. |
| Et si les événements doublent ? | L'IA prend du retard, la règle de secours la remplace, l'alerte et les décisions restent dans les temps (tableau ci-dessus). |
