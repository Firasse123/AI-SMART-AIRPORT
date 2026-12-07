"""Génère des escales synthétiques avec leur résultat : départ en retard (>= 15 min) ou non.

Usage : python ai/generate.py [nombre] [graine]

Le modèle ne voit que ce que le système connaît à l'atterrissage. L'attente d'une équipe, les aléas
et les incidents techniques restent cachés : c'est ce qui rend la question probabiliste.
"""
import sys

import numpy as np
import pandas as pd

from ops import FEATURES, PARAMS, ROOT, turnaround_min


def generate(n=12000, seed=7):
    rng = np.random.default_rng(seed)
    pax = np.clip(rng.normal(160, 50, n), 50, 300).round()
    d = pd.DataFrame({
        "pax": pax,
        "bags": np.clip(pax * rng.normal(0.8, 0.15, n), 10, 320).round(),
        "fuel": np.clip(pax * 0.05 + rng.normal(0.5, 1.5, n), 3, 18).round(1),
        "rain": rng.binomial(1, 0.2, n),
        "remote": rng.binomial(1, 0.3, n),
    })
    d["delay"] = np.where(rng.random(n) < 0.4, 0, np.clip(rng.exponential(16 + 6 * d.rain), 0, 90)).round()
    d["sec_queue"] = np.clip(rng.gamma(2.0, 45, n), 0, 350).round()
    d["crews_free"] = rng.choice([0, 1, 2, 3], n, p=[0.25, 0.25, 0.25, 0.25])
    d["trucks_free"] = rng.choice([0, 1, 2], n, p=[0.3, 0.35, 0.35])
    # La compagnie prévoit la durée nominale de son escale plus une marge.
    nominal = turnaround_min(d.assign(rain=0, remote=0, sec_queue=0))
    d["sched_turn"] = (np.clip(nominal + rng.normal(9, 6, n), 35, 130) / 5).round() * 5

    # Réalité, en partie inconnue au moment de la prédiction
    crew_wait = np.where(d.crews_free == 0, rng.uniform(0, 24, n), 0)
    truck_wait = np.where(d.trucks_free == 0, rng.uniform(0, 18, n), 0)
    incident = np.where(rng.random(n) < 0.04, rng.exponential(15, n), 0)
    real = turnaround_min(d, crew_wait, truck_wait) + rng.normal(0, 3, n) + incident
    d["dep_delay"] = np.maximum(0, d.delay + real - d.sched_turn).round(1)
    d["late"] = (d.dep_delay >= PARAMS["LATE_MIN"]).astype(int)
    return d[FEATURES + ["dep_delay", "late"]]


if __name__ == "__main__":
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 12000
    seed = int(sys.argv[2]) if len(sys.argv) > 2 else 7
    data = generate(n, seed)
    data.to_csv(ROOT / "data/turnarounds.csv", index=False)
    print(f"data/turnarounds.csv : {n} escales, {data.late.mean():.1%} en retard au départ")
