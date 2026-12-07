# AI Smart Airport : gestion intelligente des escales

**Rapport technique, projet Systèmes temps réel, INSAT**

Équipe : *noms à compléter*. Code : <https://github.com/Firasse123/AI-SMART-AIRPORT>

## Résumé
Entre son arrivée et son départ, un avion partage des portes, des équipes bagages et des camions de
carburant avec les autres. Nous avons construit un système distribué en C qui réagit aux événements (retard, porte
en panne, file de sécurité), prédit le risque de départ en retard avec un petit réseau de neurones, et décide
qui servir d'abord.

| Résultat principal | Valeur |
|---|---|
| Alerte « porte en panne » sur un cœur chargé | 5 ms au pire, pour une deadline de 50 ms |
| Événement → décision, scénario du sujet | 28 à 93 ms selon l'instant d'arrivée, pour 350 ms exigés |
| Nombre d'avions doublé, un seul cœur chargé | toutes les décisions dans les temps (293 ms au pire) |
| Nœud IA en panne | la règle de secours prend le relais (261 ms au pire) |
| Modèle d'IA | F1 de 0,84 contre 0,71 pour une règle simple ; 0,12 µs par prédiction |
| Effet de l'IA sur les retards | le pire retard baisse de 2 min en moyenne ; le retard total ne baisse pas |

La dernière ligne est volontairement dans ce tableau : nous avons mesuré le bénéfice de l'IA, et il est modeste.

## 1. Cadrage et architecture
**Question posée à l'IA** : cet avion va-t-il repartir avec 15 minutes de retard ou plus ?
**Décision du système** : dans quel ordre attribuer 3 portes, 3 équipes bagages et 2 camions.

![Architecture : quatre nœuds et leurs messages](images/architecture.png)

Durée d'une escale = débarquement + max(bagages, carburant) + embarquement. Les formules sont dans un seul
fichier, `common/params.h`, lu par la simulation en C et par l'entraînement en Python.

**Local ou Cloud ?** L'entraînement n'a pas de deadline : il se fait hors ligne. La prédiction en a une : elle se
fait sur place, et ne dépend d'aucun réseau extérieur.

## 2. Données et modèle d'IA
Nous n'avons pas de données réelles. `ai/generate.py` crée 12 000 escales avec les formules du système, des
aléas et des incidents cachés au modèle. 80 % servent à entraîner, 20 % à tester.

| Modèle | AUC | F1 | Brier (plus bas = mieux) |
|---|---:|---:|---:|
| Règle : retard à l'arrivée ≥ 15 min | 0,775 | 0,708 | 0,177 |
| Régression logistique | 0,949 | 0,821 | 0,082 |
| Gradient boosting | 0,961 | 0,854 | 0,072 |
| **Réseau de neurones 10-16-1 (retenu)** | 0,961 | 0,841 | 0,072 |

![Calibration et importance des variables](../results/m2/modele.png)

Le gradient boosting a un F1 un peu meilleur. Nous avons gardé le réseau parce que son calcul est une suite fixe
d'opérations, exportée en C pur, donc de durée prévisible. Un test vérifie que le C et Python donnent le même
risque à 10⁻⁹ près.

## 3. Tâches temps réel
| Tâche | Rôle | Type | T | D | C | Priorité |
|---|---|---|---:|---:|---:|---:|
| **ALR** | retirer une porte en panne | sporadique | 500 ms | 50 ms | 5 ms | 90 |
| **FLT** | surveiller les vols | périodique | 100 ms | 100 ms | 20 ms | 80 |
| **DEC** | décider | sporadique | 200 ms | 100 ms | 15 ms | 78 |
| **GND** | surveiller le sol | périodique | 200 ms | 150 ms | 20 ms | 75 |
| **AI** | prédire le risque | sporadique | 200 ms | 200 ms | 20 ms | 70 |

Les threads POSIX utilisent `SCHED_FIFO`, des réveils à date absolue, la mémoire verrouillée et des
mutex à héritage de priorité. C est un pire cas supposé, volontairement large : le vrai calcul prend moins de 1 ms.

Cinq tâches et quatre threads de fond sur un seul cœur, 10 s : **0 deadline ratée avec les priorités, 142
sans**.

## 4. Synchronisation
| Ressource | Protection | Raison |
|---|---|---|
| Portes | sémaphore compteur + mutex | compter les portes libres ; rendre indivisible « choisir puis marquer » |
| Équipes, camions | moniteur à priorités | un sémaphore ne permet pas de choisir qui passe |
| Files de messages | deux sémaphores + mutex | producteur / consommateur borné |

Deux vols demandent une porte au même instant, 1 000 fois :

| Version | Même porte donnée à deux vols |
|---|---:|
| Sans protection | 1 fois |
| Sans protection, avec 50 µs entre le choix et le marquage | 1 000 fois |
| Avec sémaphore et mutex, mêmes 50 µs | **0 fois** |

L'erreur est rare sans l'attente ajoutée : c'est ce qui la rend dangereuse. L'héritage de priorité a aussi été mesuré :
l'alerte attend 9 ms au lieu de 109 ms quand une tâche lente tient le verrou.

## 5. RM, DM et EDF
**Exemple à la main** : ALR (C 5, T 100, D 20), FLT (20, 50, 50), GND (10, 100, 100). U = 0,55.

- RM place FLT devant ALR : R(ALR) = 5 + 20 = **25 ms > 20, deadline ratée**.
- DM place ALR devant : R = 5, 25 et 35 ms, tout passe. EDF aussi.

![Diagramme temporel](../results/m5/gantt_exemple.png)

Nous avons ensuite augmenté la charge des vraies tâches, par simulation et avec de vrais threads :

![Effet de la charge](../results/m5/charge.png)

- À U = 0,92, seul EDF respecte tout. Simulation et mesure donnent exactement les mêmes nombres d'échecs.
- Au-delà de 1, EDF s'effondre (96 % d'échecs à U = 1,07) et l'alerte échoue aussi. Avec DM, l'alerte n'échoue jamais.
- À U = 0,97, la mesure est bien pire que la simulation. Linux réserve par défaut 5 % du temps aux tâches
  ordinaires, ce qui est l'explication probable.

**Nous avons choisi DM** : notre tâche la plus urgente est rare, le cas où RM échoue, et en surcharge on sait
d'avance qui sera sacrifié.

## 6. Ordonnancement assisté par l'IA
Il y a deux niveaux. Les **tâches** ont des priorités fixes, qui garantissent les deadlines. Les **vols** sont ordonnés
par le risque prédit, qui ne garantit rien : c'est une préférence. Le compilateur refuse qu'une priorité donnée par l'IA
atteigne celle d'une tâche. Chaque minute d'attente ajoute 0,01 à la priorité pour éviter la famine.

Comparaison sur 100 scénarios aléatoires par niveau, chacun joué par le vrai système avec les deux politiques :

| Moyenne | Ordre d'arrivée | IA | p (test des signes) |
|---|---:|---:|---:|
| 6 avions, pire retard | 54,3 min | **52,3 min** | 0,02 |
| 6 avions, retard total | 128,3 min | 128,8 min | 0,30 |
| 10 avions, pire retard | 130,5 min | 127,3 min | 0,12 |
| 10 avions, retard total | 532,2 min | 539,1 min | 0,05 |
| Vols en retard (6 / 10 avions) | 3,0 / 7,0 | 3,0 / 7,0 | 1 |

L'IA protège un peu les vols les plus menacés, aux dépens des autres. Elle ne réduit ni le retard total ni le
nombre de vols en retard. Quand les trois portes sont prises, l'attente (environ 40 min) dépasse la marge d'un vol,
quel que soit l'ordre. L'ordre de passage répartit les ressources, il n'en crée pas.

## 7. Distribution
Quatre processus communiquent par TCP. Chaque message a un identifiant, un type, une origine et un horodatage.
Une tâche temps réel dépose son message dans une file et repart : elle n'attend jamais le réseau. Les adresses se
règlent par variables d'environnement, pour placer les nœuds sur plusieurs machines.

| Messages par seconde | Aller-retour moyen |
|---:|---:|
| 1 000 | 0,26 ms |
| 10 000 | 0,11 ms |
| 100 000 | 0,15 ms |
| 200 000 (saturation) | 107 ms |

Le système échange quelques dizaines de messages par seconde, loin de la saturation. Si B ne répond pas en
150 ms, C décide avec une règle simple.

## 8. Intégration
![Tableau de bord](images/tableau-de-bord.png)

Essais sur **un seul cœur**, chaque tâche consommant réellement son temps C. Temps de réponse maximal en ms :

| Essai | ALR (50) | FLT (100) | DEC (100) | GND (150) | AI (200) | Décision (350) |
|---|---:|---:|---:|---:|---:|---:|
| 5 avions | 5 | 21 | 35 | 63 | 133 | 164 |
| 10 avions | 5 | 21 | 59 | 67 | **475** | 293 |
| 20 avions | 5 | 26 | **197** | **643** | **1 546** | **415** |
| 5 avions sans le nœud IA | 5 | 21 | 51 | 54 | | 261 |

La surcharge est payée par les tâches les moins prioritaires, l'alerte n'est jamais touchée. Cet essai nous a aussi
révélé un vrai défaut. Le nombre de prédictions demandées grandissait avec le nombre d'avions en attente,
jusqu'à bloquer les escales. Il est maintenant borné.

## 9. Limites
- **Données simulées.** Les scores du modèle ne disent rien d'un vrai aéroport.
- **WSL2 n'est pas un système temps réel strict.** Nos temps maximaux sont des observations, pas des garanties.
- **Les hypothèses du calcul peuvent être violées** : deux avions simultanés activent AI plusieurs fois en 200 ms.
- **Seul le nœud IA est remplacé en cas de panne.** Si A, C ou D s'arrête, les escales en cours ne reprennent pas.
- **Réseau mesuré sur une seule machine**, sans chiffrement ni authentification.

## 10. Reproduire
Voir le [README](../README.md). Détails de chaque milestone : [1](01-cadrage.md), [2](02-ia.md), [3](03-temps-reel.md),
[4](04-synchronisation.md), [5](05-ordonnancement.md), [6](06-ordonnancement-ia.md), [7](07-distribution.md),
[8](08-integration.md).
