#!/usr/bin/env python3
"""Enregistre de vraies exécutions des quatre nœuds, rejouées par la présentation en ligne (demo.html).

  sudo python3 presentation/record.py      (environ 3 min ; sans sudo, les priorités temps réel sont absentes)
"""
import json
import sys
import time
from argparse import Namespace
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import airport                  # noqa: E402
import dashboard                # noqa: E402

MIN_MS = 400


def record(title, policy, flights, play):
    demo = dashboard.Demo(Namespace(policy=policy, min_ms=MIN_MS, port=5801))
    s = demo.system
    try:
        time.sleep(1)
        play(s)
        end = time.time() + 120
        while len(s.all("DEPART")) < flights and time.time() < end:
            time.sleep(.2)
        time.sleep(2)
        facts = demo.state(0, 0)["facts"]
    finally:
        s.stop()
    for f in facts:
        f["dt"] = round(f["ts"] - s.origin[0], 4)
    left = sum(f["fact"] == "DEPART" for f in facts)
    print(f"{title} : {len(facts)} faits, {left} départs sur {flights}", flush=True)
    assert left == flights
    return {"title": title, "policy": policy, "facts": sorted(facts, key=lambda f: f["ts"])}


def subject(s):
    s.send("GATE_DOWN", "gate=G12")
    time.sleep(3)
    s.send("SEC_QUEUE", "n=150")
    time.sleep(3)
    s.send("ARRIVAL", "flight=TU701,delay=25")


def conflict(s):
    s.inject("scenarios/conflit.txt", (), 1)


runs = [record("Scénario du sujet", "ai", 1, subject), record("Conflit, priorité par l'IA", "ai", 6, conflict),
        record("Conflit, ordre d'arrivée", "fixed", 6, conflict)]
(HERE / "runs.json").write_text(json.dumps({"min_ms": MIN_MS, "start": dashboard.START, "runs": runs}, ensure_ascii=False, separators=(",", ":")), encoding="utf8")
