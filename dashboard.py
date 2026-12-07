#!/usr/bin/env python3
"""Tableau de bord de démonstration : lance les quatre nœuds et permet d'injecter des événements à chaud.

  python3 dashboard.py [--policy fixed] [--min-ms 400] [--web 8000]     puis ouvrir http://localhost:8000

Bibliothèque standard seulement. N'écoute que sur cette machine.
"""
import argparse
import json
import re
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

import airport

EVENTS = {"ARRIVAL": r"flight=[A-Z]{2}\d{3}[a-z]?,delay=\d{1,3}", "GATE_DOWN": r"gate=G\d\d", "SEC_QUEUE": r"n=\d{1,4}",
          "WEATHER": r"rain=[01]", "CREW_DOWN": "", "TRUCK_DOWN": ""}
SCENARIOS = ("reference", "conflit", "incidents")
START = 10 * 60 + 30            # l'horloge simulée démarre à 10:30


class Demo:
    def __init__(self, o):
        self.o, self.run, self.lock, self.system = o, 0, threading.Lock(), None
        self.restart(o.policy)

    def restart(self, policy):
        if self.system:
            self.system.stop()
        self.policy, self.run = policy, self.run + 1
        self.system = airport.Airport(policy=policy, min_ms=self.o.min_ms, port_base=self.o.port)
        self.system.origin = (time.time(), START)

    def state(self, run, since):
        s = self.system
        if run != self.run:
            since = 0
        with s.lock:
            new = s.facts[since:]
            total = len(s.facts)
        facts = [{**f, "clock": s.clock(f["ts"]), "text": airport.describe(f)} for f in new]
        return {"run": self.run, "next": total, "facts": facts, "policy": self.policy, "clock": s.clock(time.time()),
                "nodes": {n: n in s.procs and s.procs[n].poll() is None for n in airport.NODES}}

    def action(self, path, d):
        with self.lock:
            if path == "/event":
                kind, body = d.get("type"), d.get("body", "")
                if kind not in EVENTS or not re.fullmatch(EVENTS[kind], body):
                    raise ValueError("événement invalide")
                self.system.send(kind, body)
            elif path == "/scenario" and d.get("name") in SCENARIOS and d.get("load") in (1, 2, 4):
                args = (f"scenarios/{d['name']}.txt", (), d["load"])
                threading.Thread(target=self.system.inject, args=args, daemon=True).start()
            elif path == "/restart" and d.get("policy") in ("ai", "fixed"):
                self.restart(d["policy"])
            elif path == "/node" and d.get("node") == "B":           # seule panne que le système sait compenser
                self.system.stop_node("B") if "B" in self.system.procs else self.system.start_node("B")
            else:
                raise ValueError("demande inconnue")


class Handler(BaseHTTPRequestHandler):
    def reply(self, code, data, kind="application/json"):
        data = data if isinstance(data, bytes) else json.dumps(data).encode()
        self.send_response(code)
        self.send_header("Content-Type", kind + "; charset=utf-8")
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        url = urlparse(self.path)
        if url.path == "/":
            self.reply(200, (airport.ROOT / "web/index.html").read_bytes(), "text/html")
        elif url.path == "/state":
            q = parse_qs(url.query)
            self.reply(200, demo.state(int(q.get("run", ["0"])[0]), int(q.get("since", ["0"])[0])))
        else:
            self.reply(404, {"error": "introuvable"})

    def do_POST(self):
        # Le type JSON est exigé : une page web tierce ne peut pas l'envoyer sans l'accord du navigateur.
        if self.headers.get("Content-Type") != "application/json":
            return self.reply(415, {"error": "JSON attendu"})
        try:
            demo.action(self.path, json.loads(self.rfile.read(int(self.headers.get("Content-Length", 0))) or b"{}"))
            self.reply(200, {"ok": True})
        except (ValueError, OSError, RuntimeError) as e:
            self.reply(400, {"error": str(e)})

    def log_message(self, *args):
        pass


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--policy", choices=["ai", "fixed"], default="ai")
    ap.add_argument("--min-ms", type=float, default=400, help="durée réelle d'une minute simulée (défaut : 400 ms)")
    ap.add_argument("--port", type=int, default=5601, help="premier port des nœuds")
    ap.add_argument("--web", type=int, default=8000, help="port de la page web")
    demo = Demo(ap.parse_args())
    print(f"Tableau de bord : http://localhost:{demo.o.web}   (Ctrl+C pour arrêter)", flush=True)
    try:
        ThreadingHTTPServer(("127.0.0.1", demo.o.web), Handler).serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        demo.system.stop()
