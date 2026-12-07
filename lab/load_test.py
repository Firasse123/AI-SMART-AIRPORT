#!/usr/bin/env python3
"""M8 : le système complet sous charge. À lancer en root (SCHED_FIFO). Environ 4 min.

Conditions dures : les quatre nœuds sur un seul cœur, chaque tâche consomme son temps réservé C.
Scénario « incidents » avec 1, 2 et 4 copies de chaque avion, puis sans le nœud IA. Pire cas de 3 essais.
"""
import csv
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
import airport  # noqa: E402

CASES = [("normal, machine libre", dict()), ("charge x1", dict(cpu=0, burn=1)), ("charge x2", dict(cpu=0, burn=1, load=2)),
         ("charge x4", dict(cpu=0, burn=1, load=4)), ("charge x1 sans B", dict(cpu=0, burn=1, without="B"))]
TASKS = ["ALR", "FLT", "DEC", "GND", "AI"]
REPEAT = 3

rows = []
for label, options in CASES:
    row = {"essai": label, "avions": 0, "messages": 0, "e2e_max": 0, "e2e_hors": 0, "secours": 0}
    row |= {f"{t}_{k}": 0 for t in TASKS for k in ("n", "r_max", "fautes")}
    for _ in range(REPEAT):
        a = airport.run("scenarios/incidents.txt", **options)
        if not a.complete:
            sys.exit(f"{label} : des avions ne sont pas repartis")
        if "FIFO" not in a.all("READY")[0]["mode"]:
            sys.exit("Lancer en root : sans SCHED_FIFO, les priorités ne sont pas appliquées")
        m = airport.metrics(a)
        e2e = a.all("DECIDED")
        row["avions"] = m["flights"]
        row["messages"] = max(row["messages"], m["messages"])
        row["e2e_max"] = max(row["e2e_max"], round(m["e2e_max"], 1))
        row["e2e_hors"] += sum(float(f["e2e_ms"]) > float(f["d_ms"]) for f in e2e)
        row["secours"] += sum(f["source"] != "IA" for f in a.all("DECIDE"))
        for t, d in m["tasks"].items():
            row[f"{t}_n"] += int(d["n"])
            row[f"{t}_r_max"] = max(row[f"{t}_r_max"], round(float(d["r_max"]), 1))
            row[f"{t}_fautes"] += int(d["miss"])
    rows.append(row)
    print(f"{label:<22} {row['avions']:>3} avions  décision max {row['e2e_max']:>6} ms, hors exigence {row['e2e_hors']}/{row['avions'] * REPEAT}, "
          f"secours {row['secours']}")
    print("   " + "   ".join(f"{t} {row[f'{t}_r_max']} ms ({row[f'{t}_fautes']}/{row[f'{t}_n']})" for t in TASKS), flush=True)

out = ROOT / "results/m8"
out.mkdir(parents=True, exist_ok=True)
with open(out / "charge.csv", "w", newline="\n", encoding="utf8") as f:
    w = csv.DictWriter(f, rows[0], lineterminator="\n")
    w.writeheader()
    w.writerows(rows)
