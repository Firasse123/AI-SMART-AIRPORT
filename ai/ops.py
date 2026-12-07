"""Durées d'escale. Les constantes viennent de common/params.h, le même fichier que le code C."""
import re
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
PARAMS = {name: float(value) for name, value in
          re.findall(r"^#define\s+(\w+)\s+([\d.]+)", (ROOT / "common/params.h").read_text(), re.M)}

# Ordre figé : c'est aussi celui de l'enum C dans common/model.h.
FEATURES = ["delay", "sched_turn", "pax", "bags", "fuel",
            "sec_queue", "crews_free", "trucks_free", "rain", "remote"]


def turnaround_min(d, crew_wait=0.0, truck_wait=0.0):
    """Durée d'une escale en minutes (d : DataFrame ou dict de valeurs)."""
    p = PARAMS
    weather = np.where(np.asarray(d["rain"]) > 0, p["RAIN_FACTOR"], 1.0)
    deboard = p["DEBOARD_BASE"] + p["DEBOARD_PAX"] * d["pax"] + p["REMOTE_MIN"] * d["remote"]
    bags = (p["BAGS_BASE"] + p["BAGS_BAG"] * d["bags"]) * weather + crew_wait
    fuel = (p["FUEL_BASE"] + p["FUEL_TON"] * d["fuel"]) * weather + truck_wait
    security = np.maximum(0, d["sec_queue"] / p["SEC_RATE"] - p["SEC_FREE"])
    board = p["BOARD_BASE"] + p["BOARD_PAX"] * d["pax"] + security
    return deboard + np.maximum(bags, fuel) + board
