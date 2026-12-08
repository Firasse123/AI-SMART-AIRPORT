#!/usr/bin/env python3
"""Génère les fichiers de la présentation à partir du projet, pour qu'ils ne divergent jamais :
model.js (poids du réseau, depuis common/model_weights.h) et demo.html (l'interface web, alimentée par runs.json).

  python3 presentation/build.py
"""
import json
import re
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent

src = (ROOT / "common/model_weights.h").read_text(encoding="utf8")
weights = {}
for name, value in re.findall(r"static const double MODEL_(\w+)(?:\[\w+\])* = (.*?);", src, flags=re.S):
    weights[name] = json.loads(value.replace("{", "[").replace("}", "]"))
(HERE / "model.js").write_text("// Généré par build.py depuis common/model_weights.h\nconst MODEL = " + json.dumps(weights) + ";\n", encoding="utf8", newline="\n")

SHIM = """<style>
aside, #error { display:none } .page { grid-template-columns:minmax(0,1fr) }
@media (min-width:1000px) {
  .view { display:grid; grid-template-columns:minmax(0,1.55fr) minmax(0,1fr) } .facts, .two { grid-column:1/-1 } .facts { order:1 } .two { order:2 }
  #field { max-height:none } .scroll { max-height:310px } .view > .block :is(th, td):is(:nth-child(3), :nth-child(5), :nth-child(6), :nth-child(7), :nth-child(8)) { display:none }
}
#replay { display:flex; flex-wrap:wrap; gap:8px; padding:10px 24px; background:#fff; border-bottom:1px solid var(--line); align-items:center }
#replay button { width:auto } #replay button[aria-pressed=true] { background:var(--ink); color:#fff } #replay span { color:var(--soft) }
</style>
<div id="replay"><span>Exécution réelle enregistrée :</span></div>
<script>
// Rejoue runs.json à la place du serveur : même page, mêmes faits, même rythme.
{
  const real = window.fetch, bar = document.getElementById("replay");
  let data, i = 0, n = 0, t0 = 0;
  const start = k => { i = k; n++; t0 = performance.now(); [...bar.querySelectorAll("button")].forEach((b, j) => b.setAttribute("aria-pressed", j === k)); };
  const ready = real("runs.json").then(r => r.json()).then(d => { data = d;
    d.runs.forEach((r, k) => { const b = document.createElement("button"); b.textContent = r.title; b.onclick = () => start(k); bar.append(b); });
    start(Math.max(0, Math.min(d.runs.length - 1, +location.hash.slice(1) || 0))); });
  window.fetch = async url => { await ready;
    const q = new URL(url, location.href).searchParams, r = data.runs[i], t = (performance.now() - t0) / 1000;
    const total = r.facts.filter(f => f.dt <= t).length, m = Math.floor(data.start + Math.min(t, r.facts.at(-1).dt) * 1000 / data.min_ms);
    const clock = String(Math.floor(m / 60)).padStart(2, "0") + ":" + String(m % 60).padStart(2, "0");
    return { json: async () => ({ run: n, next: total, facts: r.facts.slice(+q.get("run") === n ? +q.get("since") : 0, total), policy: r.policy, clock, nodes: { A: true, B: true, C: true, D: true } }) }; };
}
</script>
"""
page = (ROOT / "web/index.html").read_text(encoding="utf8")
mark = '<div class="page">\n'
assert page.count(mark) == 1
page = page.replace(mark, SHIM + mark).replace("<!doctype html>\n", "<!doctype html>\n<!-- Généré par build.py depuis web/index.html -->\n", 1)
page = page.replace("Cliquez sur « TU701 se pose » ou lancez un scénario.", "Le premier avion arrive dans quelques secondes.")
(HERE / "demo.html").write_text(page, encoding="utf8", newline="\n")
print("model.js et demo.html générés")
