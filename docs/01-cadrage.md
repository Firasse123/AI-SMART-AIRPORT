# Milestone 1 : cadrage, scénario et architecture

## Le problème
Entre son arrivée et son départ, un avion fait une **escale** : débarquement, bagages, carburant,
embarquement. Portes, équipes bagages et camions de carburant sont peu nombreux et partagés.
Quand plusieurs avions se posent ensemble, il faut décider vite qui servir d'abord.

**Question posée à l'IA :** cet avion va-t-il repartir avec 15 minutes de retard ou plus ?
**Décision du système :** dans quel ordre attribuer les portes, les équipes et les camions.

## Entités et ressources
| Élément | Données | Source |
|---|---|---|
| Vol | arrivée et départ prévus, passagers, bagages, carburant, porte prévue | `data/flights.csv` |
| Portes | G12 et G15 au contact, G18 éloignée (navette, +6 min) | nœud A |
| Équipes bagages | 3 : un avion attend si elles sont toutes prises | nœud D |
| Camions de carburant | 2 | nœud D |
| Contexte | file de sécurité, pluie | nœud D |

Durée d'une escale = débarquement + max(bagages, carburant) + embarquement.
Les formules sont dans `common/params.h`, partagé par la simulation et par l'entraînement de l'IA.

## Événements et urgence
| Événement | Va vers | Traitement |
|---|---|---|
| `GATE_DOWN` porte en panne | A | **immédiat**, deadline 50 ms : ne plus jamais attribuer cette porte |
| `ARRIVAL` avion posé, avec son retard | A | rapide : prédiction puis décision |
| `SEC_QUEUE`, `WEATHER`, `CREW_DOWN`, `TRUCK_DOWN` | D | recalcul périodique du contexte |
| Entraînement du modèle | hors ligne | aucune contrainte de temps |

## Architecture
```mermaid
flowchart LR
    S[Injecteur] -->|ARRIVAL, GATE_DOWN| A
    S -->|SEC_QUEUE, pannes, pluie| D
    A["A : vols et portes"] -->|PREDICT| B["B : IA embarquée"]
    A -->|FLIGHT| C["C : décision"]
    D["D : opérations au sol"] -->|CONTEXT| B
    B -->|RISK| C
    C -->|GATE_REQ, GATE_FREE| A
    A -->|GATE_OK| C
    C -->|START, PRIO| D
    D -->|DONE| C
    T["Entraînement Python (Cloud simulé)"] -.->|model.h| B
```

**Edge ou Cloud ?** L'entraînement prend des secondes et n'a pas de deadline : il est fait hors ligne
en Python. La prédiction doit arriver en moins de 200 ms, même si le réseau extérieur tombe : le modèle
est donc exporté en C et exécuté localement par le nœud B.

## Format des messages
`id;TYPE;origine;horodatage_ns;cle=valeur,...` (voir `common/msg.h`).

## Scénario de référence
TU701 (240 passagers) se pose avec 25 min de retard. Sa porte G12 est en panne et 150 personnes
attendent à la sécurité. Le système doit retirer G12, estimer le risque, attribuer G15 et lancer l'escale.

```bash
make && ./bin/injector -n                                   # chronologie, sans rien envoyer
./bin/injector -n -x TU701.delay=40 -x n=200                # changer les valeurs sans recompiler
```
