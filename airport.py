#!/usr/bin/env python3
"""Lance le système complet (nœuds A, B, C, D et injecteur), puis affiche la chronologie et le bilan.

  python3 airport.py                                   scénario de référence
  python3 airport.py -x TU701.delay=40 -x n=200        changer les valeurs sans recompiler
  python3 airport.py -s scenarios/conflit.txt --policy fixed
  python3 airport.py --load 2                          deux fois plus d'avions
  python3 airport.py --without B                       le nœud IA est en panne
  sudo python3 airport.py --cpu 0 --burn 1             SCHED_FIFO, un seul cœur, temps C réellement consommés

Bibliothèque standard seulement. Réutilisé par dashboard.py, tests/test_system.py et lab/.
"""
import argparse
import os
import re
import signal
import socket
import subprocess
import sys
import threading
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent
NODES = "ABCD"


def define(name, path="common/params.h"):
    return float(re.search(rf"#define\s+{name}\s+([\d.]+)", (ROOT / path).read_text(encoding="utf8"))[1])


# Un kill doit aussi arrêter les nœuds : SIGTERM devient une sortie normale, qui exécute les « finally ».
signal.signal(signal.SIGTERM, lambda *_: sys.exit(1))

LATE_MIN = define("LATE_MIN")


class Airport:
    """Les quatre processus. Chaque ligne de leur journal devient un dictionnaire dans self.facts."""

    def __init__(self, policy="ai", min_ms=50, port_base=5601, cpu=None, burn=0, without=""):
        self.facts, self.lock, self.min_ms = [], threading.Lock(), min_ms
        self.origin = None                       # (temps réel, minute simulée) du premier événement
        self.env = {**os.environ, "POLICY": policy, "MIN_MS": str(min_ms), "PORT_BASE": str(port_base), "RT_BURN": str(burn)}
        if cpu is not None:
            self.env["RT_CPU"] = str(cpu)
        self.procs, self.readers = {}, {}
        for node in NODES:
            if node not in without:
                self.start_node(node)
        if not self.wait(lambda: sum(f["fact"] == "READY" for f in self.facts) == len(self.procs), 5):
            self.stop()
            raise RuntimeError("un nœud n'a pas démarré (déjà lancé ailleurs ? essayer un autre --port)")

    def start_node(self, node):
        p = subprocess.Popen([ROOT / f"bin/node_{node.lower()}"], cwd=ROOT, env=self.env, stdout=subprocess.PIPE, text=True)
        self.procs[node] = p
        self.readers[node] = threading.Thread(target=self._read, args=(p,), daemon=True)
        self.readers[node].start()

    def stop_node(self, node):
        """Arrêt propre : le nœud écrit son bilan avant de partir."""
        p = self.procs.pop(node)
        p.terminate()
        try:
            p.wait(3)
        except subprocess.TimeoutExpired:
            p.kill()
            p.wait()
        self.readers.pop(node).join(2)

    def stop(self):
        for node in list(self.procs):
            self.stop_node(node)

    def _read(self, p):
        for line in p.stdout:
            ts, node, fact, *rest = line.rstrip("\n").split(" ", 3)
            f = dict(kv.split("=", 1) for kv in re.split(r",(?=\w+=)", rest[0]) if "=" in kv) if rest else {}
            f.update(ts=int(ts) / 1e6, node=node, fact=fact)
            self._add(f)

    def all(self, *kinds):
        with self.lock:
            return sorted((f for f in self.facts if f["fact"] in kinds), key=lambda f: f["ts"])

    def wait(self, condition, seconds):
        end = time.time() + seconds
        while time.time() < end:
            if condition():
                return True
            time.sleep(0.02)
        return condition()

    def inject(self, scenario, overrides=(), load=1):
        """Joue un scénario jusqu'au dernier événement."""
        cmd = [ROOT / "bin/injector", "-s", scenario, "-m", str(self.min_ms), "-l", str(load)]
        for x in overrides:
            cmd += ["-x", x]
        p = subprocess.Popen(cmd, cwd=ROOT, env=self.env, stdout=subprocess.PIPE, text=True)
        for line in p.stdout:
            m = re.match(r"(\d\d):(\d\d)\s+-> (\w)\s+(\w+)\s*(.*)", line)
            if not m:
                continue
            now = time.time()
            self.origin = self.origin or (now, int(m[1]) * 60 + int(m[2]))
            self._add({"ts": now, "node": "SIM", "fact": "EVENT", "type": m[4], "body": m[5]})
        if p.wait():
            raise RuntimeError("l'injecteur a échoué")

    def send(self, kind, body=""):
        """Envoie un seul événement à chaud (boutons du tableau de bord)."""
        node = "A" if kind in ("ARRIVAL", "GATE_DOWN") else "D"
        host, port = self.env.get(f"NODE_{node}", f"127.0.0.1:{int(self.env['PORT_BASE']) + ord(node) - ord('A')}").rsplit(":", 1)
        now = time.time()
        with socket.create_connection((host, int(port)), 1) as s:
            s.sendall(f"{int(now * 1000)};{kind};SIM;{int(now * 1e9)};{body}\n".encode())
        self._add({"ts": now, "node": "SIM", "fact": "EVENT", "type": kind, "body": body})

    def _add(self, f):
        with self.lock:
            self.facts.append(f)

    def finished(self):
        """Tous les avions annoncés et acceptés sont repartis."""
        landed = {f["flight"] for f in self.all("LANDED")}
        expected = sum(f["type"] == "ARRIVAL" for f in self.all("EVENT"))
        return len(self.all("DEPART")) >= len(landed) and len(self.all("LANDED", "REJECT")) >= expected

    def clock(self, ts):
        """Heure simulée d'un fait."""
        if not self.origin:
            return "--:--"
        m = self.origin[1] + (ts - self.origin[0]) * 1000 / self.min_ms
        return f"{int(m // 60) % 24:02d}:{int(m % 60):02d}"


def run(scenario="scenarios/reference.txt", overrides=(), load=1, timeout=120, **options):
    """Une expérience complète ; retourne l'Airport arrêté, avec tous ses faits."""
    a = Airport(**options)
    try:
        a.inject(scenario, overrides, load)
        a.complete = a.wait(a.finished, timeout)
    finally:
        a.stop()
    return a


TEXT = {
    "EVENT": "ÉVÉNEMENT {type} {body}",
    "ALERT": "ALERTE : porte {gate} retirée en {r_ms} ms (deadline {d_ms} ms)",
    "LANDED": "{flight} au sol avec {delay} min de retard",
    "RISK": "{flight} : risque de départ en retard {risk} ({level})",
    "TIMEOUT": "{flight} : l'IA n'a pas répondu en {ms} ms, règle de secours",
    "DECIDE": "décision pour {flight} : priorité {prio} (source : {source})",
    "DECIDED": "{flight} : {e2e_ms} ms entre l'événement et la décision (exigence {d_ms} ms)",
    "REPRIO": "{flight} : nouvelle priorité {prio} (risque {risk})",
    "GATE": "porte {gate} pour {flight} (prévue {planned}), attente {wait_min} min",
    "SERVICE": "{flight} : {what} pendant {min} min, attente {wait_min} min",
    "DEPART": "DÉPART de {flight} : escale de {turn} min pour {planned} prévues, retard {late} min",
    "GROUND": "sol : {type}, sécurité {sec}, pluie {rain}, équipes {crews}, camions {trucks}",
    "REJECT": "REFUSÉ : {why}", "LINK_DOWN": "liaison perdue avec {dest}", "LINK_UP": "liaison rétablie avec {dest}",
    "LOST": "message {type} perdu vers {dest}", "FULL": "file pleine, {type} refusé", "READY": "prêt, {mode}",
}


def describe(f):
    return TEXT[f["fact"]].format_map(f) if f["fact"] in TEXT else ""


def metrics(a):
    """Chiffres clés d'une expérience."""
    dep = a.all("DEPART")
    late = [float(f["late"]) for f in dep]
    e2e = [float(f["e2e_ms"]) for f in a.all("DECIDED")]
    tasks = {f["name"]: f for f in a.all("TASK")}
    net = {f["node"]: f for f in a.all("NET")}.values()          # dernières valeurs cumulées de chaque nœud
    return {
        "flights": len(dep), "late_flights": sum(x >= LATE_MIN for x in late), "late_total": sum(late),
        "late_max": max(late, default=0), "e2e_avg": sum(e2e) / len(e2e) if e2e else 0, "e2e_max": max(e2e, default=0),
        "misses": sum(int(t["miss"]) for t in tasks.values()), "tasks": tasks,
        "messages": sum(int(n["received"]) for n in net), "dropped": sum(int(n["dropped"]) for n in net),
        "lat_max": max((float(n["lat_max"]) for n in net), default=0),
    }


def report(a):
    t0 = a.origin[0] if a.origin else 0
    print("\n heure       +ms  nœud  fait")
    for f in a.all(*TEXT):
        if f["fact"] != "READY":
            print(f" {a.clock(f['ts'])} {(f['ts'] - t0) * 1000:9.1f}  {f['node']:<4}  {describe(f)}")
    m = metrics(a)
    print("\n tâche  type/T ms  D ms  prio     N   C max ms   R max ms  fautes")
    for name in ("ALR", "FLT", "DEC", "GND", "AI"):
        if name in m["tasks"]:
            t = m["tasks"][name]
            print(f" {name:<6} {t['t']:>8} {t['d']:>6} {t['prio']:>5} {t['n']:>5} {t['c_max']:>10} {t['r_max']:>10} {t['miss']:>7}")
    print(f"\n Vols repartis          {m['flights']}, dont {m['late_flights']} avec {LATE_MIN:.0f} min de retard ou plus")
    print(f" Retard au départ       total {m['late_total']:.0f} min, maximum {m['late_max']:.0f} min")
    print(f" Événement -> décision  moyenne {m['e2e_avg']:.1f} ms, maximum {m['e2e_max']:.1f} ms")
    print(f" Messages               {m['messages']} reçus, {m['dropped']} perdus, latence maximale {m['lat_max']:.2f} ms")
    print(f" Mode                   {a.all('READY')[0]['mode']}")


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("-s", "--scenario", default="scenarios/reference.txt")
    ap.add_argument("-x", dest="overrides", action="append", default=[], metavar="[VOL.]clé=valeur")
    ap.add_argument("--load", type=int, default=1, help="nombre de copies de chaque avion (1 à 25)")
    ap.add_argument("--policy", choices=["ai", "fixed"], default="ai", help="ai : priorité = risque ; fixed : ordre d'arrivée")
    ap.add_argument("--without", default="", metavar="NŒUDS", help="ne pas lancer ces nœuds, par exemple B")
    ap.add_argument("--min-ms", type=float, default=50, help="durée réelle d'une minute simulée")
    ap.add_argument("--port", type=int, default=5601)
    ap.add_argument("--cpu", type=int, help="placer toutes les tâches sur ce cœur")
    ap.add_argument("--burn", type=float, default=0, help="1 : chaque tâche consomme son temps réservé C")
    ap.add_argument("--timeout", type=float, default=120)
    o = ap.parse_args()
    if not all((ROOT / f"bin/node_{n}").exists() for n in "abcd"):
        sys.exit("Compiler d'abord : make")
    try:
        result = run(o.scenario, o.overrides, o.load, o.timeout, policy=o.policy, min_ms=o.min_ms, port_base=o.port,
                     cpu=o.cpu, burn=o.burn, without=o.without.upper())
    except (RuntimeError, KeyboardInterrupt) as e:
        sys.exit(f"Arrêt : {e}")
    report(result)
    if not result.complete:
        sys.exit("\nAttention : tous les avions ne sont pas repartis avant la fin du délai.")
