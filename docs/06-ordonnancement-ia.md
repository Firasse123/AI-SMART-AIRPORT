# Milestone 6 : ordonnancement assisté par l'IA

## Deux niveaux à ne pas confondre
| | Qui est ordonné ? | Par quoi ? | Ce que cela garantit |
|---|---|---|---|
| **Tâches** temps réel (ALR, FLT, DEC, GND, AI) | le processeur | priorités fixes DM, 70 à 90 | des deadlines, vérifiées par le calcul |
| **Vols** (portes, équipes, camions) | les ressources de l'aéroport | risque prédit par l'IA, 0 à 1 | **rien** : c'est une préférence |

Une priorité « intelligente » peut se tromper. Elle est donc limitée à une bande basse (10 à 30), et
`_Static_assert` dans `common/tasks.h` refuse la compilation si cette bande atteint celle des tâches.

## La politique
- `POLICY=fixed` : toutes les priorités valent 0, donc **ordre d'arrivée**.
- `POLICY=ai` : **priorité = risque prédit** d'un départ en retard de 15 min ou plus.
- Le risque est recalculé quand le contexte change (pluie, sécurité, équipes), et après au moins 5 min pour un
  avion qui attend une porte. Les minutes d'attente comptent comme du retard. Le nœud A demande au plus une
  réévaluation toutes les 200 ms, la période prévue pour la tâche AI (voir l'essai de charge de M8).
- **Anti-famine** : +0,01 par minute d'attente. Un vol sans risque finit par passer.

## Un cas en détail : `scenarios/conflit.txt`
Six avions, trois portes. Les moins menacés se posent d'abord, TU701 (déjà 20 min de retard) en dernier.

| | Ordre d'arrivée | IA |
|---|---:|---:|
| Attente d'une porte, TU701 | 55 min | **31 min** |
| Retard au départ, TU701 | 75 min | **45 min** |
| Retard au départ, TU703 | **37 min** | 44 min |
| Retard au départ, AF118 | **30 min** | 53 min |
| Pire retard | 75 min | **53 min** |
| Retard total | 142 min | 142 min |

TU701 passe devant TU703 et AF118. Le pire retard baisse de 22 min, mais le retard total ne bouge pas : il a
**changé de vol**.

## Est-ce vrai en général ? 100 scénarios au hasard par niveau
Chaque scénario est joué deux fois par le vrai système distribué (`results/m6/politiques.csv`).
p : probabilité d'un écart au moins aussi net si les deux politiques se valaient (test des signes).

| Moyenne de 100 scénarios | Fixe | IA | IA meilleure / égale / pire | p |
|---|---:|---:|---:|---:|
| **6 avions** : pire retard | 54,3 min | **52,3 min** | 22 / 70 / 8 | 0,02 |
| 6 avions : retard total | 128,3 min | 128,8 min | 5 / 85 / 10 | 0,30 |
| 6 avions : vols en retard | 3,0 | 3,0 | 0 / 100 / 0 | 1 |
| **10 avions** : pire retard | 130,5 min | 127,3 min | 47 / 21 / 32 | 0,12 |
| 10 avions : retard total | 532,2 min | 539,1 min | 33 / 15 / 52 | 0,05 |
| 10 avions : vols en retard | 7,0 | 7,0 | 0 / 100 / 0 | 1 |
| Événement → décision (6 avions) | 48,6 ms | 48,4 ms | 57 / 0 / 43 | 0,19 |
| Deadlines ratées | 0 | 0 | | |

**Ce que nous en concluons :**
1. **L'IA réduit un peu le pire retard** en charge modérée : 2 min en moyenne, et aucun effet dans 70 cas sur 100.
2. **En surcharge, le bénéfice n'est pas démontré** : l'écart sur le pire retard peut venir du hasard (p = 0,12), et le
   retard total est plutôt un peu plus élevé.
3. **Elle ne réduit jamais le nombre de vols en retard.** Une attente de porte dure environ 40 min, plus que la marge
   d'un vol. Quand toutes les portes sont prises, celui qui attend est en retard quel que soit l'ordre.
   De plus, en surcharge, tous les risques montent vers 1 et l'ordre redevient l'ordre d'arrivée.
4. **L'IA ne coûte rien au temps réel** : même délai de décision, aucune deadline ratée.

L'ordre de passage répartit les ressources, il n'en crée pas. Pour réduire le retard total, il faudrait
une porte de plus. Le choix de l'IA se justifie si l'objectif est d'éviter les très gros retards, par
exemple pour protéger des correspondances.

## Les garanties tiennent-elles avec l'IA ?
Conditions dures : `SCHED_FIFO`, les quatre nœuds sur **un seul cœur**, chaque tâche consommant réellement
son temps réservé C (`--cpu 0 --burn 1`), scénario `conflit`.

| Tâche | D | R max fixe | Fautes | R max IA | Fautes |
|---|---:|---:|---:|---:|---:|
| FLT | 100 ms | 22,6 | 0 | 20,8 | 0 |
| DEC | 100 ms | 50,1 | 0 | 50,2 | 0 |
| GND | 150 ms | 66,3 | 0 | 65,4 | 0 |
| **AI** | 200 ms | **359,7** | **6 / 40** | **358,2** | **6 / 41** |

- La politique ne change rien aux tâches de décision et de surveillance : 0 faute dans les deux cas.
- La tâche AI rate des deadlines avec les **deux** politiques. Le calcul de M5 suppose au plus une
  activation toutes les 200 ms, alors que deux avions qui se posent ensemble en demandent plusieurs d'un
  coup. L'hypothèse est violée, donc la garantie ne tient plus.
- C'est la tâche la moins prioritaire qui souffre, et le système l'a prévu : après 150 ms, C décide avec la
  règle de secours. Le délai événement → décision reste sous 257 ms pour 350 exigés.

## Refaire l'expérience
```bash
python3 airport.py -s scenarios/conflit.txt --policy fixed
python3 airport.py -s scenarios/conflit.txt --policy ai
python3 lab/compare_policy.py 100 20                               # environ 4 min
sudo python3 airport.py -s scenarios/conflit.txt --cpu 0 --burn 1
```
