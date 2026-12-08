"""Étude RM, DM et EDF sur un processeur : analyse, simulation et comparaison avec les mesures.

Usage : python lab/sched.py            (écrit results/m5/)
        python lab/sched.py --test     (vérifications)
Les tâches viennent de common/tasks.h, le même tableau que le système en ligne.
Temps en microsecondes entières : pas d'erreur d'arrondi, résultats reproductibles.
"""
import csv
import math
import re
import sys
from pathlib import Path
from typing import NamedTuple

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "results/m5"
POLICIES = ("RM", "DM", "EDF")
COLORS = ("#2a78d6", "#c77700", "#b8327a")       # une par politique, distinguables par un daltonien


class Task(NamedTuple):
    name: str
    c: int
    t: int
    d: int


def ms(name, c, t, d=None):
    return Task(name, round(c * 1000), t * 1000, (d or t) * 1000)


# Exemple assez petit pour être fait à la main (hyperpériode 100 ms)
MANUAL = [ms("ALR", 5, 100, 20), ms("FLT", 20, 50), ms("GND", 10, 100)]


def system_tasks(factor=1.0):
    """Tâches du système, avec les temps d'exécution multipliés par factor."""
    rows = re.findall(r'\{ "(\w+)",.*?(?:PERIODIC|SPORADIC),\s*(\d+),\s*(\d+),\s*(\d+),',
                      (ROOT / "common/tasks.h").read_text(encoding="utf-8"))
    return [ms(n, int(c) * factor, int(t), int(d)) for n, t, d, c in rows]


def utilization(tasks):
    return sum(x.c / x.t for x in tasks)


def static_order(tasks, policy):
    return sorted(tasks, key=lambda x: x.t if policy == "RM" else x.d)      # tri stable : égalités départagées


def response_times(tasks, policy):
    """Pire temps de réponse à priorités fixes : R = C + somme(ceil(R / Tj) * Cj). None si R > D."""
    order, out = static_order(tasks, policy), {}
    for i, task in enumerate(order):
        r, prev = task.c, 0
        while r != prev and r <= task.d:
            prev, r = r, task.c + sum(math.ceil(r / hp.t) * hp.c for hp in order[:i])
        out[task.name] = r if r <= task.d else None
    return out


def edf_feasible(tasks):
    """Critère de demande processeur (D <= T) : h(L) <= L à chaque échéance de l'hyperpériode."""
    if utilization(tasks) > 1 + 1e-12:
        return False
    h = math.lcm(*(x.t for x in tasks))
    return all(sum(max(0, (L - x.d) // x.t + 1) * x.c for x in tasks) <= L
               for L in sorted({k * x.t + x.d for x in tasks for k in range(h // x.t)}))


def simulate(tasks, policy, horizon):
    """Préemptif, toutes les tâches libérées à 0. Un travail en retard est terminé quand même.

    Retourne (segments exécutés, travaux) ; travail = [tâche, libération, échéance, reste, fin].
    """
    rank = {t.name: i for i, t in enumerate(static_order(tasks, policy))}
    index = {t.name: i for i, t in enumerate(tasks)}
    jobs = sorted(([t, r, r + t.d, t.c, None] for t in tasks for r in range(0, horizon, t.t)), key=lambda j: j[1])
    key = (lambda j: (j[2], index[j[0].name], j[1])) if policy == "EDF" else (lambda j: (rank[j[0].name], j[1]))
    now, ready, i, segments = 0, [], 0, []
    while now < horizon:
        while i < len(jobs) and jobs[i][1] <= now:
            ready.append(jobs[i])
            i += 1
        nxt = jobs[i][1] if i < len(jobs) else horizon
        if not ready:
            now = nxt
            continue
        job = min(ready, key=key)
        run = min(job[3], nxt - now, horizon - now)
        if segments and segments[-1][0] == job[0].name and segments[-1][2] == now:
            segments[-1][2] = now + run
        else:
            segments.append([job[0].name, now, now + run])
        job[3] -= run
        now += run
        if not job[3]:
            job[4] = now
            ready.remove(job)
    return segments, jobs


def misses(jobs, horizon):
    """Échéances ratées par tâche, parmi celles qui tombent dans la fenêtre."""
    out = {}
    for task, _, deadline, _, end in jobs:
        out.setdefault(task.name, [0, 0])
        if deadline <= horizon:
            out[task.name][1] += 1
            out[task.name][0] += end is None or end > deadline
    return out


def gantt(tasks, horizon, path, title):
    import matplotlib.pyplot as plt
    fig, axes = plt.subplots(3, 1, figsize=(10, 1.5 + 1.35 * len(tasks)), sharex=True)
    for ax, policy in zip(axes, POLICIES):
        segments, jobs = simulate(tasks, policy, horizon)
        y = {t.name: len(tasks) - 1 - i for i, t in enumerate(tasks)}
        for name, a, b in segments:
            ax.barh(y[name], (b - a) / 1000, left=a / 1000, height=0.5, color="#ffcb05" if name == "ALR" else "#475561", edgecolor="#14202b", lw=0.6)
        late = 0
        for task, release, deadline, _, end in jobs:
            bad = deadline <= horizon and (end is None or end > deadline)
            late += bad
            ax.plot(release / 1000, y[task.name] - 0.36, "k^", ms=5, clip_on=False)
            ax.plot(deadline / 1000, y[task.name] + 0.36, marker="v", color="#c8102e" if bad else "#8a96a1", ms=9 if bad else 5, ls="", clip_on=False)
        ax.set(yticks=list(y.values()), yticklabels=list(y), ylim=(-0.6, len(tasks) - 0.4), xlim=(0, horizon / 1000))
        ax.set_title(f"{policy} : {late} échéance(s) ratée(s)", loc="left", fontsize=11, fontweight="bold", color="#c8102e" if late else "#14202b")
        ax.spines[["top", "right"]].set_visible(False)
        ax.grid(axis="x", alpha=0.3)
    axes[-1].set_xlabel("temps (ms)      ▲ libération    ▼ échéance (rouge : ratée)")
    fig.suptitle(title)
    fig.tight_layout()
    fig.savefig(path, dpi=200)
    plt.close(fig)


def load_study(factors, horizon=10_000_000):
    rows = []
    for f in factors:
        tasks = system_tasks(f)
        row = {"facteur": f, "U": round(utilization(tasks), 3)}
        for policy in POLICIES:
            m = misses(simulate(tasks, policy, horizon)[1], horizon)
            row[policy + "_ratees"] = sum(a for a, _ in m.values())
            row[policy + "_ALR"] = m["ALR"][0]
            row["total"] = sum(b for _, b in m.values())
        rows.append(row)
    return rows


def save(rows, path):
    with path.open("w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, rows[0], lineterminator="\n")
        w.writeheader()
        w.writerows(rows)


def describe(tasks, title):
    print(f"\n{title}   U = {utilization(tasks):.3f}")
    print(f"  {'tâche':6}{'C':>6}{'T':>6}{'D':>6}   R sous RM   R sous DM")
    rm, dm = response_times(tasks, "RM"), response_times(tasks, "DM")
    show = lambda r: "   > D !" if r is None else f"{r / 1000:8g}"
    for t in tasks:
        print(f"  {t.name:6}{t.c / 1000:6g}{t.t / 1000:6g}{t.d / 1000:6g}{show(rm[t.name]):>12}{show(dm[t.name]):>12}")
    print(f"  EDF ordonnançable (demande processeur) : {'oui' if edf_feasible(tasks) else 'non'}")


def main():
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    OUT.mkdir(parents=True, exist_ok=True)
    describe(MANUAL, "Exemple à la main")
    describe(system_tasks(), "Tâches du système")
    gantt(MANUAL, 100_000, OUT / "gantt_exemple.png", "Exemple : ALR est rare (T = 100) mais urgente (D = 20)")
    gantt(system_tasks(), 200_000, OUT / "gantt_systeme.png", "Tâches du système, 200 premières ms")
    rows = load_study([round(1 + 0.1 * i, 1) for i in range(15)])
    save(rows, OUT / "charge_simulation.csv")
    print("\nCharge croissante, 10 s simulées (échéances ratées) :")
    for r in rows:
        print("  U = {U:5.3f}   RM {RM_ratees:4}   DM {DM_ratees:4}   EDF {EDF_ratees:4}   sur {total}".format(**r))

    real = OUT / "charge_reelle.csv"
    measured = list(csv.DictReader(real.open(encoding="utf-8"))) if real.exists() else []
    fig, ax = plt.subplots(figsize=(9, 4.2))
    for i, p in enumerate(POLICIES):
        ax.plot([r["U"] for r in rows], [100 * r[p + "_ratees"] / r["total"] for r in rows], color=COLORS[i], lw=2,
                ls=("-", "--", "-.")[i], label=f"{p} simulé")
        pts = [(float(r["U"]), 100 * int(r["ratees"]) / int(r["total"])) for r in measured if r["politique"] == p]
        if pts:
            ax.plot(*zip(*pts), "o^s"[i], color=COLORS[i], mew=1.8, ms=8, mfc="none", label=f"{p} mesuré (threads POSIX)")
    ax.axvline(1, color="k", lw=0.8, ls=":")
    ax.set(xlabel="charge du processeur U", ylabel="échéances ratées (%)", title="Effet de la charge sur RM, DM et EDF")
    ax.grid(alpha=0.3)
    ax.spines[["top", "right"]].set_visible(False)
    ax.legend(fontsize=9, frameon=False)
    fig.tight_layout()
    fig.savefig(OUT / "charge.png", dpi=200)


def self_test():
    assert len(system_tasks()) == 5 and abs(utilization(system_tasks()) - 0.485) < 1e-9
    rm, dm = response_times(MANUAL, "RM"), response_times(MANUAL, "DM")
    assert rm["ALR"] is None and dm == {"ALR": 5000, "FLT": 25000, "GND": 35000}
    # L'analyse et la simulation doivent donner le même pire cas (instant critique : tout est libéré à 0)
    for tasks in (MANUAL, system_tasks(), system_tasks(1.3)):
        h = math.lcm(*(t.t for t in tasks))
        for policy, rta in (("RM", response_times(tasks, "RM")), ("DM", response_times(tasks, "DM"))):
            _, jobs = simulate(tasks, policy, h)
            for t in tasks:
                if rta[t.name] is not None:
                    assert max(j[4] - j[1] for j in jobs if j[0] is t) == rta[t.name], (policy, t.name)
        m = misses(simulate(tasks, "EDF", h)[1], h)
        assert edf_feasible(tasks) == (sum(a for a, _ in m.values()) == 0)
    # Exemple classique : EDF réussit là où RM échoue (U = 0,971)
    classic = [ms("A", 2, 5), ms("B", 4, 7)]
    assert edf_feasible(classic) and response_times(classic, "RM")["B"] is None
    print("sched.py : vérifications réussies")


if __name__ == "__main__":
    self_test() if "--test" in sys.argv else main()
