# Milestone 7 : système distribué

## Quatre processus, une responsabilité chacun
| Nœud | Rôle | Tâches | Port |
|---|---|---|---:|
| A `node_a` | vols et portes | ALR, FLT, attribution des portes | 5601 |
| B `node_b` | IA embarquée | AI | 5602 |
| C `node_c` | décision | DEC | 5603 |
| D `node_d` | opérations au sol | GND, un thread par escale | 5604 |

Aucune mémoire partagée entre les nœuds : tout passe par des messages TCP.

```mermaid
sequenceDiagram
    participant S as Injecteur
    participant A as A vols et portes
    participant B as B IA
    participant C as C décision
    participant D as D sol
    S->>A: ARRIVAL TU701, retard 25
    A->>B: PREDICT (variables du vol)
    A->>C: FLIGHT (démarre le délai de garde)
    B->>C: RISK 0,95
    C->>A: GATE_REQ (priorité)
    A->>C: GATE_OK G15
    C->>D: START
    D->>C: DONE (retard au départ)
    C->>A: GATE_FREE
    C->>B: FORGET
```

Chaque message a un identifiant, un type, une origine et un horodatage : `7;ARRIVAL;SIM;1765…;flight=TU701,delay=25`.

## Choix de conception
- **Une tâche temps réel n'attend jamais le réseau.** Elle dépose son message dans une file, un thread
  l'envoie. Un nœud lent ou absent ne peut donc pas faire rater une deadline à un autre.
- **Une connexion persistante par destination** : l'ordre des messages est conservé.
- **Les messages se croisent.** `RISK` passe par B et peut arriver avant ou après `FLIGHT`. Un numéro de
  demande (`seq`) permet à C de les rapprocher et d'ignorer un message en retard.
- **Panne du nœud IA.** Sans réponse en 150 ms, C applique une règle simple (`fallback_risk`).
- **Mesure sans horloges synchronisées.** Le délai événement → décision est mesuré par A seul, entre la
  réception de `ARRIVAL` et celle de `GATE_REQ`. La latence par message compare deux
  horloges : elle n'est valable que si les nœuds sont sur la même machine ou bien synchronisés.

Limite assumée : seul B est remplacé en cas de panne. Si A, C ou D s'arrête, les messages perdus sont
comptés et signalés (`LINK_DOWN`), mais les escales en cours ne sont pas reprises.

## Mesures
Événement → décision sur le scénario de référence :

| Situation | Délai | Exigence |
|---|---:|---:|
| Tous les nœuds | 57 ms, dont 56 ms d'attente de la période de FLT | 350 ms |
| Nœud B arrêté (règle de secours) | 204 ms | 350 ms |

Le calcul et les trois messages qui mènent à la décision prennent moins de 1 ms. Le reste est l'attente
du prochain réveil de FLT (période 100 ms) : c'est le prix d'une tâche périodique, et il est borné.

### Effet du nombre de messages
`bin/net_bench` : aller-retour entre deux processus, messages de la taille d'un `PREDICT`
(`results/m7/reseau.csv`).

| msg/s demandés | obtenus | moyen (µs) | 99 % sous (µs) | max (µs) |
|---:|---:|---:|---:|---:|
| 100 | 100 | 462 | 1 313 | 3 594 |
| 1 000 | 1 000 | 261 | 744 | 1 334 |
| 5 000 | 5 000 | 126 | 462 | 1 385 |
| 10 000 | 10 000 | 108 | 274 | 1 499 |
| 20 000 | 20 000 | 90 | 401 | 2 294 |
| 50 000 | 49 998 | 92 | 558 | 1 613 |
| 100 000 | 99 996 | 152 | 1 453 | 3 561 |
| 200 000 | 178 481 | 106 554 | 238 198 | 241 213 |

- **Jusqu'à 100 000 messages/s, le délai reste de l'ordre de 0,1 ms.** À faible débit il est même un peu
  plus long, sans doute parce que le processeur s'endort entre deux messages.
- **À 200 000 messages/s, c'est la saturation** : le débit obtenu plafonne et les messages s'accumulent dans
  les tampons. Le délai est multiplié par près de 1 000 et continue de grandir tant que l'essai dure.
- Notre système échange quelques dizaines de messages par seconde : le réseau local n'est pas le facteur limitant.

Ces mesures sont faites sur une seule machine. Sur un vrai réseau, il faut ajouter sa latence propre.

## Lancer sur plusieurs machines
Définir les mêmes adresses partout, puis lancer un nœud par machine :
```bash
export NODE_A=192.168.1.10:5601 NODE_B=192.168.1.11:5602 NODE_C=192.168.1.12:5603 NODE_D=192.168.1.13:5604
sudo -E ./bin/node_b
```
Vérifié avec l'adresse réseau de la machine à la place de `127.0.0.1`, pas encore avec plusieurs machines.
Il n'y a ni chiffrement ni authentification : à utiliser sur un réseau de confiance.

## Refaire l'expérience
```bash
make && make test
./bin/node_a & ./bin/node_b & ./bin/node_c & ./bin/node_d &
./bin/injector                              # scénario de référence
sleep 5; pkill 'node_[abcd]'                # arrêt propre : chaque nœud écrit son bilan
./bin/net_bench 2 results/m7/reseau.csv
```
