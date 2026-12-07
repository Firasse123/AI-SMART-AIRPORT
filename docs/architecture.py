"""Dessine docs/images/architecture.png. Usage : .venv/bin/python docs/architecture.py"""
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

BOX = {"S": (0.9, 2.5, "Événements\n(injecteur)"), "A": (4.0, 4.2, "A : vols et portes\nALR, FLT"),
       "B": (8.6, 4.2, "B : IA embarquée\nAI"), "C": (8.6, 0.8, "C : décision\nDEC"),
       "D": (4.0, 0.8, "D : opérations au sol\nGND, escales"), "T": (12.2, 4.2, "Entraînement\nPython, hors ligne")}
# début, fin, texte, position du texte, style
ARROWS = [((1.5, 2.95), (3.1, 3.75), "avion posé,\nporte en panne", (1.5, 3.65), "-"),
          ((1.5, 2.05), (3.0, 1.25), "sécurité, pluie,\npannes", (1.5, 1.35), "-"),
          ((5.2, 4.2), (7.5, 4.2), "variables du vol", (6.3, 4.42), "-"),
          ((8.9, 3.7), (8.9, 1.3), "risque", (9.35, 2.5), "-"),
          ((5.0, 3.7), (8.3, 1.3), "vol annoncé,\nporte obtenue", (7.75, 2.1), "-"),
          ((7.7, 1.3), (4.4, 3.7), "demande\nde porte", (4.75, 3.0), "-"),
          ((4.6, 1.3), (7.9, 3.7), "contexte", (5.1, 1.75), "-"),
          ((7.7, 0.95), (5.5, 0.95), "début d'escale, priorité", (6.6, 1.14), "-"),
          ((5.5, 0.6), (7.7, 0.6), "escale finie", (6.6, 0.4), "-"),
          ((11.0, 4.2), (9.7, 4.2), "poids", (10.35, 4.42), "--")]

fig, ax = plt.subplots(figsize=(12, 5))
for start, end, text, at, style in ARROWS:
    ax.annotate("", end, start, zorder=1,
                arrowprops=dict(arrowstyle="-|>", linestyle=style, color="#5b6875", shrinkA=0, shrinkB=0, lw=1.4))
    ax.text(*at, text, ha="center", va="center", fontsize=9, color="#17222e", zorder=1.5, bbox=dict(fc="white", ec="none", pad=1))
for key, (x, y, text) in BOX.items():
    node = key in "ABCD"
    ax.text(x, y, text, ha="center", va="center", fontsize=11, color="white" if node else "#17222e", zorder=2,
            bbox=dict(boxstyle="round,pad=0.6", fc="#0b4f6c" if node else "#eef1f4", ec="#0b4f6c"))
ax.set(xlim=(0, 13.3), ylim=(0.2, 4.8))
ax.axis("off")
fig.savefig(Path(__file__).parent / "images/architecture.png", dpi=150, bbox_inches="tight")
