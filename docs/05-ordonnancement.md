# Milestone 5 : RM, DM et EDF

- **RM** : la plus petite période est prioritaire. **DM** : la plus petite deadline est prioritaire.
- **EDF** : la deadline absolue la plus proche passe d'abord, la priorité change à chaque instance.

## Exemple à la main
Une alerte rare mais urgente, sur un seul processeur (ms), toutes les tâches libérées à t = 0.

| Tâche | C | T | D | rang RM | rang DM |
|---|---:|---:|---:|---:|---:|
| ALR (porte en panne) | 5 | 100 | 20 | 2 | 1 |
| FLT (vols) | 20 | 50 | 50 | 1 | 2 |
| GND (sol) | 10 | 100 | 100 | 3 | 3 |

U = 5/100 + 20/50 + 10/100 = **0,55**. ALR et GND ont la même période : on place ALR devant, ce qui
est le cas le plus favorable à RM.

Temps de réponse : `R = C + Σ ⌈R / Tj⌉ · Cj` sur les tâches plus prioritaires, répété jusqu'à stabilité.

- **RM**, ALR : R = 5 + ⌈5/50⌉·20 = 25, puis 5 + ⌈25/50⌉·20 = 25. **25 > 20 : deadline ratée**, même avec un
  processeur occupé à 55 %.
- **DM**, ALR : R = 5. FLT : R = 20 + 5 = 25 ≤ 50. GND : R = 10 + 5 + 20 = 35 ≤ 100. **Tout passe.**
- **EDF** : à t = 0 les deadlines sont 20, 50 et 100, donc même ordre que DM ici. **Tout passe.**

![Diagramme temporel de l'exemple](../results/m5/gantt_exemple.png)

La borne de Liu et Layland (0,78 pour 3 tâches) ne s'applique pas : elle suppose D = T.

## Les tâches du système
U = 0,485. Le calcul est comparé à de vrais threads POSIX sur un cœur (`lab/rt_sched.c`).

| Tâche | C | T | D | R sous RM | R sous DM |
|---|---:|---:|---:|---:|---:|
| ALR | 5 | 500 | 50 | **80, ratée** | 5 |
| FLT | 20 | 100 | 100 | 20 | 25 |
| DEC | 15 | 200 | 100 | 35 | 40 |
| GND | 20 | 200 | 150 | 55 | 60 |
| AI | 20 | 200 | 200 | 75 | 80 |

Les temps mesurés sous DM sont à environ 1,5 ms du calcul. ALR sous RM : 80,4 ms mesurés.

![Tâches du système](../results/m5/gantt_systeme.png)

## Charge croissante
Les durées C sont multipliées. Échéances ratées sur 270 en 10 s, **simulation / mesure** :

| U | RM | DM | EDF |
|---:|---:|---:|---:|
| 0,485 | 10 / 10 | 0 / 0 | 0 / 0 |
| 0,679 | 10 / 10 | 0 / 0 | 0 / 0 |
| 0,873 | 20 / 20 | 0 / 0 | 0 / 0 |
| 0,921 | 20 / 20 | 20 / 20 | **0 / 0** |
| 0,970 | 20 / 110 | 20 / 96 | 0 / 179 |
| 1,067 | 120 / 129 | 100 / 100 | **258 / 258** |
| 1,164 | 120 / 120 | 100 / 109 | 264 / 264 |

![Effet de la charge](../results/m5/charge.png)

1. **EDF utilise mieux le processeur** : à U = 0,92 il est le seul à tout respecter.
2. **EDF s'effondre en surcharge** (effet domino) : il sert toujours la tâche la plus proche de sa
   deadline, donc souvent déjà condamnée. Toutes les tâches ratent, y compris l'alerte.
3. **DM protège l'alerte** : 0 échéance ratée pour ALR dans toutes les mesures, même à U = 1,16.
   Seules les tâches les moins prioritaires sont sacrifiées.
4. **À U = 0,97, la mesure est bien pire que la théorie.** L'explication probable est que Linux réserve par
   défaut 5 % du temps aux tâches ordinaires (`sched_rt_runtime_us = 950000`) : avec seulement 95 %
   disponibles, on est déjà en surcharge. Nous n'avons pas modifié ce réglage pour le confirmer.

## Choix pour le projet : DM
Notre alerte est rare et urgente, exactement le cas où RM échoue. DM se traduit directement en
priorités `SCHED_FIFO` fixes, et en surcharge on sait d'avance qui sera sacrifié.
EDF serait préférable si le but était de charger le processeur au maximum.

## Refaire l'expérience
```bash
python3 lab/sched.py --test     # vérifie l'analyse et le simulateur
sudo make sched                 # environ 4 min : mesures, tableaux et figures
```
