#!/usr/bin/env python3
"""M6 : ordre d'arrivée contre priorité donnée par l'IA, sur des scénarios tirés au hasard.

Chaque scénario est joué deux fois par le VRAI système distribué (une fois par politique), puis comparé
à lui-même. Usage : python lab/compare_policy.py [scénarios par niveau] [essais en parallèle]
"""
import csv
import random
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
import airport  # noqa: E402

OUT = ROOT / "results/m6"
LEVELS = {"6 avions": 0, "10 avions": 4}


def make_scenario(seed, extra):
    """Les 6 vols du programme (plus des copies), avec la même loi de retards que les données d'entraînement."""
    rng = random.Random(seed)
    plan = [line.split(",") for line in (ROOT / "data/flights.csv").read_text().splitlines() if line[0] != "#"]
    flights = [(f[0], f[1]) for f in plan] + [(f[0] + "b", f[1]) for f in rng.sample(plan, extra)]
    events = []
    for name, hour in flights:
        delay = 0 if rng.random() < 0.4 else min(60, round(rng.expovariate(1 / 16)))
        h, m = map(int, hour.split(":"))
        events.append((h * 60 + m + delay, name, delay))
    path = ROOT / f"out/alea_{extra}_{seed}.txt"
    path.parent.mkdir(exist_ok=True)
    path.write_text("".join(f"{t // 60:02d}:{t % 60:02d} ARRIVAL flight={n} delay={d}\n" for t, n, d in sorted(events)))
    return path


def one(job):
    i, level, seed, policy = job
    a = airport.run(paths[level, seed], policy=policy, port_base=10000 + 10 * i)
    m = airport.metrics(a)
    if not a.complete or m["dropped"]:
        raise RuntimeError(f"essai incomplet : {job}")
    keys = ["flights", "late_flights", "late_total", "late_max", "e2e_avg", "e2e_max", "misses"]
    return {"niveau": level, "graine": seed, "politique": policy, **{k: round(m[k], 2) for k in keys}}


def sign_test(wins, losses):
    """Probabilité d'un écart au moins aussi net si les deux politiques se valaient (bilatéral)."""
    from math import comb
    n, k = wins + losses, max(wins, losses)
    return min(1, 2 * sum(comb(n, j) for j in range(k, n + 1)) / 2 ** n) if n else 1


if __name__ == "__main__":
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 30
    parallel = int(sys.argv[2]) if len(sys.argv) > 2 else 10
    jobs = [(0, lv, s, p) for lv in LEVELS for s in range(n) for p in ("fixed", "ai")]
    jobs = [(i, *j[1:]) for i, j in enumerate(jobs)]
    paths = {(lv, s): make_scenario(s, LEVELS[lv]) for lv in LEVELS for s in range(n)}     # avant les essais : partagés
    with ThreadPoolExecutor(parallel) as ex:
        rows = list(ex.map(one, jobs))
    OUT.mkdir(parents=True, exist_ok=True)
    with open(OUT / "politiques.csv", "w", newline="\n") as f:
        w = csv.DictWriter(f, rows[0], lineterminator="\n")
        w.writeheader()
        w.writerows(rows)
    labels = {"late_max": "pire retard (min)", "late_total": "retard total (min)", "late_flights": "vols en retard (>= 15 min)",
              "e2e_avg": "événement -> décision (ms)", "misses": "deadlines ratées"}
    for lv in LEVELS:
        fixed = [r for r in rows if r["niveau"] == lv and r["politique"] == "fixed"]
        ai = [r for r in rows if r["niveau"] == lv and r["politique"] == "ai"]
        print(f"\n{lv}, {n} scénarios (moyennes){'':<8} fixe       IA   IA meilleure / égale / pire   p")
        for k, text in labels.items():
            d = [a[k] - b[k] for a, b in zip(ai, fixed)]
            eps = 2 if k in ("late_max", "late_total") else 1e-9          # sous 2 min : bruit de la période de FLT
            win, loss = sum(x < -eps for x in d), sum(x > eps for x in d)
            print(f"  {text:<32} {sum(r[k] for r in fixed) / n:8.1f} {sum(r[k] for r in ai) / n:8.1f}"
                  f"   {win:>6} / {n - win - loss} / {loss}   {sign_test(win, loss):.3f}")
