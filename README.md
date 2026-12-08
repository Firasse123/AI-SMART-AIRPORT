# AI Smart Airport : gestion intelligente des escales

Projet de systèmes temps réel (INSAT). Quatre programmes en C gèrent les **opérations au sol** d'un aéroport
simulé : portes, équipes bagages et camions de carburant. Une petite IA embarquée estime le risque qu'un avion
reparte en retard, et ce risque aide à décider qui servir en premier.

![Tableau de bord](docs/images/tableau-de-bord.png)

**Rapport technique : [docs/RAPPORT.md](docs/RAPPORT.md)** ([PDF](docs/RAPPORT.pdf), [Word](docs/RAPPORT.docx))

## Démarrer
Linux ou WSL2, avec `gcc`, `make` et Python 3 (`sudo apt install build-essential python3-venv`).

```bash
make                              # compile tout
make test                         # environ 30 s
sudo python3 dashboard.py         # démonstration : http://localhost:8000
python3 airport.py                # ou dans le terminal : chronologie et bilan
```
`sudo` active les priorités strictes `SCHED_FIFO`. Sans lui tout fonctionne, mais l'ordre des priorités n'est plus
garanti, et le programme l'indique. L'entraînement et les figures demandent en plus `make venv` (scikit-learn,
matplotlib). Rien d'autre à installer pour la démonstration.

## Changer un scénario sans recompiler
```bash
python3 airport.py -x TU701.delay=40 -x n=200        # autre retard, autre file de sécurité
python3 airport.py -s scenarios/conflit.txt --policy fixed
python3 airport.py --load 2                          # deux fois plus d'avions
python3 airport.py --without B                       # le nœud IA est en panne
```

## Où est quoi
| Dossier | Contenu |
|---|---|
| `common/` | constantes métier, table des tâches, temps réel, portes (sémaphore), moniteur, files, réseau, modèle en C |
| `nodes/` | les quatre nœuds : A vols et portes, B IA, C décision, D sol |
| `sim/`, `scenarios/`, `data/` | injecteur d'événements, scénarios, programme des vols et données d'entraînement |
| `ai/` | génération des données, entraînement, export du modèle en C |
| `lab/` | expériences : concurrence, inversion de priorité, RM/DM/EDF, réseau, politiques, charge |
| `tests/` | tests unitaires et test du système complet |
| `presentation/` | présentation web de la soutenance ; `build.py` la met à jour depuis le projet, `record.py` enregistre les démos |
| `results/` | mesures et figures citées dans le rapport |
| `airport.py`, `dashboard.py`, `web/` | lanceur et tableau de bord |

## Les milestones
| | Sujet | Expérience |
|---|---|---|
| [1](docs/01-cadrage.md) | Cadrage et architecture | `./bin/injector -n` |
| [2](docs/02-ia.md) | Données et IA | `make venv && make train` |
| [3](docs/03-temps-reel.md) | Tâches temps réel | `sudo ./bin/rt_demo` |
| [4](docs/04-synchronisation.md) | Synchronisation | `./bin/race_demo 1000`, `sudo ./bin/inversion_demo` |
| [5](docs/05-ordonnancement.md) | RM, DM et EDF | `sudo make sched` |
| [6](docs/06-ordonnancement-ia.md) | Ordonnancement assisté par l'IA | `python3 lab/compare_policy.py` |
| [7](docs/07-distribution.md) | Distribution | `./bin/net_bench` |
| [8](docs/08-integration.md) | Intégration et démonstration | `sudo python3 lab/load_test.py` |

Toutes les données sont simulées.
