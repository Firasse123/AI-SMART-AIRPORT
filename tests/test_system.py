#!/usr/bin/env python3
"""Test d'intégration : les quatre vrais processus, sur des scénarios complets (environ 20 s)."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import airport  # noqa: E402

PORT = 5901
failures = total = 0


def check(ok, text):
    global failures, total
    total += 1
    if not ok:
        failures += 1
        print("  ECHEC :", text)


def gates_are_exclusive(a):
    """Rejoue le journal : une porte n'est jamais donnée à deux vols, ni après sa panne."""
    owner, down = {}, set()
    for f in a.all("GATE", "DEPART", "ALERT"):
        if f["fact"] == "ALERT":
            down.add(f["gate"])
        elif f["fact"] == "GATE":
            if f["gate"] in owner.values() or f["gate"] in down:
                return False
            owner[f["flight"]] = f["gate"]
        else:
            owner.pop(f["flight"])
    return not owner


# 1. Démonstration du sujet : TU701 25 min en retard, G12 en panne, 150 personnes à la sécurité
a = airport.run(port_base=PORT)
m = airport.metrics(a)
risk, gate, dep = a.all("RISK")[0], a.all("GATE")[0], a.all("DEPART")[0]
check(a.complete and m["flights"] == 1, "TU701 doit repartir")
check(risk["level"] == "CRITIQUE" and 0.9 < float(risk["risk"]) <= 1, "risque critique attendu")
check(gate["gate"] == "G15" and gate["planned"] == "G12", "G15 doit remplacer G12")
check(float(a.all("DECIDED")[0]["e2e_ms"]) < 350, "décision en moins de 350 ms")
# 77,75 min par les formules de params.h, plus l'attente de FLT (au plus 2 min) et l'imprécision du système
check(77.7 < float(dep["turn"]) < 82, f"durée d'escale conforme aux formules, lu {dep['turn']}")
check(abs(float(dep["late"]) - (25 + float(dep["turn"]) - 75)) < 0.11, "retard = retard initial + escale - prévu")

# 2. Surcharge : 12 avions, incidents, aucune porte partagée, tous servis
a = airport.run("scenarios/incidents.txt", load=2, port_base=PORT + 10, min_ms=20)
m = airport.metrics(a)
check(a.complete and m["flights"] == 10, f"les 10 avions doivent repartir, lu {m['flights']}")
check(gates_are_exclusive(a), "une porte donnée deux fois ou après sa panne")
check(m["dropped"] == 0, "aucun message perdu")

# 3. Nœud IA absent : la règle de secours décide
a = airport.run(without="B", port_base=PORT + 20)
check(a.complete, "TU701 doit repartir sans l'IA")
check(len(a.all("TIMEOUT")) >= 1 and a.all("DECIDE")[0]["source"] == "regle", "règle de secours attendue")
check(150 <= float(a.all("DECIDED")[0]["e2e_ms"]) < 350, "décision après le délai de garde et avant 350 ms")

# 4. Événements invalides puis même vol deux fois de suite
s = airport.Airport(port_base=PORT + 30, min_ms=5)
try:
    s.send("ARRIVAL", "flight=XX999,delay=5")
    s.send("ARRIVAL", "flight=TU704,delay=abc")
    s.send("GATE_DOWN", "gate=G99")
    check(s.wait(lambda: len(s.all("REJECT")) == 3, 2), "trois événements refusés")
    for i in (1, 2):
        s.send("ARRIVAL", "flight=TU704,delay=0")
        check(s.wait(lambda n=i: len(s.all("DEPART")) == n, 5), f"rotation {i} de TU704")
        s.wait(lambda: False, 0.2)               # laisse la porte se libérer
finally:
    s.stop()
check(len(s.all("TASK")) >= 5, "bilan des tâches à l'arrêt")

print(f"test_system : {total - failures}/{total} verifications reussies")
sys.exit(failures != 0)
