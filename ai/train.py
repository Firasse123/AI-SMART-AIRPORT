"""Entraîne, compare et exporte le modèle de risque.

Usage : python ai/train.py     (après ai/generate.py)
Produit common/model_weights.h (poids pour le C), tests/model_cases.h (contrôle C = Python)
et les résultats dans results/m2/.
"""
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
import pandas as pd
from sklearn.calibration import calibration_curve
from sklearn.ensemble import HistGradientBoostingClassifier
from sklearn.inspection import permutation_importance
from sklearn.linear_model import LogisticRegression
from sklearn.metrics import brier_score_loss, confusion_matrix, f1_score, precision_score, recall_score, roc_auc_score
from sklearn.model_selection import StratifiedKFold, cross_val_score, train_test_split
from sklearn.neural_network import MLPClassifier
from sklearn.pipeline import make_pipeline
from sklearn.preprocessing import StandardScaler

from ops import FEATURES, PARAMS, ROOT

SEED = 7
OUT = ROOT / "results/m2"
LABELS = dict(zip(FEATURES, ("retard à l'arrivée", "durée d'escale prévue", "passagers", "bagages", "carburant", "file de sécurité",
                             "équipes libres", "camions libres", "pluie", "porte éloignée")))


def c_array(values):
    return "{" + ", ".join(f"{v:.17g}" for v in values) + "}"


def export_c(pipe, cases):
    scaler, net = pipe[0], pipe[-1]
    (w1, w2), (b1, b2) = net.coefs_, net.intercepts_
    rows = ",\n    ".join(c_array(w1[:, h]) for h in range(w1.shape[1]))
    (ROOT / "common/model_weights.h").write_text(
        "/* Fichier genere par ai/train.py : ne pas modifier a la main. */\n"
        f"#define MODEL_INPUTS {w1.shape[0]}\n#define MODEL_HIDDEN {w1.shape[1]}\n"
        f"static const double MODEL_MEAN[MODEL_INPUTS] = {c_array(scaler.mean_)};\n"
        f"static const double MODEL_STD[MODEL_INPUTS] = {c_array(scaler.scale_)};\n"
        f"static const double MODEL_W[MODEL_HIDDEN][MODEL_INPUTS] = {{\n    {rows}}};\n"
        f"static const double MODEL_BIAS[MODEL_HIDDEN] = {c_array(b1)};\n"
        f"static const double MODEL_OUT[MODEL_HIDDEN] = {c_array(w2[:, 0])};\n"
        f"static const double MODEL_OUT_BIAS = {b2[0]:.17g};\n", encoding="utf-8")
    risks = pipe.predict_proba(cases)[:, 1]
    body = ",\n    ".join(f"{{{c_array(x)}, {r:.17g}}}" for x, r in zip(cases.to_numpy(float), risks))
    (ROOT / "tests/model_cases.h").write_text(
        "/* Fichier genere par ai/train.py : entrees et risques calcules par scikit-learn. */\n"
        f"static const struct {{ double x[{len(FEATURES)}], risk; }} CASES[] = {{\n    {body}}};\n", encoding="utf-8")


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    data = pd.read_csv(ROOT / "data/turnarounds.csv")
    x, y = data[FEATURES].astype(float), data["late"]
    xtr, xte, ytr, yte = train_test_split(x, y, test_size=0.2, stratify=y, random_state=SEED)
    models = {
        "Régression logistique": make_pipeline(StandardScaler(), LogisticRegression(max_iter=1000)),
        "Gradient boosting": HistGradientBoostingClassifier(random_state=SEED),
        "Réseau 10-16-1": make_pipeline(StandardScaler(), MLPClassifier(
            (16,), alpha=1e-2, max_iter=600, early_stopping=True, n_iter_no_change=25, random_state=SEED)),
    }
    folds = StratifiedKFold(5, shuffle=True, random_state=SEED)
    naive = (xte.delay >= PARAMS["LATE_MIN"]).astype(float)
    rows = [("Règle naïve (retard arrivée >= 15)", np.nan, naive)]
    for name, model in models.items():
        cv = cross_val_score(model, xtr, ytr, cv=folds, scoring="roc_auc").mean()
        rows.append((name, cv, model.fit(xtr, ytr).predict_proba(xte)[:, 1]))
    table = pd.DataFrame([{
        "modele": name, "auc_cv": cv, "auc_test": roc_auc_score(yte, p),
        "precision": precision_score(yte, p >= .5), "rappel": recall_score(yte, p >= .5),
        "f1": f1_score(yte, p >= .5), "brier": brier_score_loss(yte, p)} for name, cv, p in rows]).round(3)
    table.to_csv(OUT / "comparaison.csv", index=False)
    print(table.to_string(index=False))

    chosen = models["Réseau 10-16-1"]
    prob = chosen.predict_proba(xte)[:, 1]
    print("Matrice de confusion (réel x prédit) :\n", confusion_matrix(yte, prob >= .5))
    export_c(chosen, xte.iloc[:200])

    fig, (a, b) = plt.subplots(1, 2, figsize=(11, 4))
    for (name, _, p), color, mark in zip(rows[1:], ("#2a78d6", "#c77700", "#b8327a"), "os^"):
        true, pred = calibration_curve(yte, p, n_bins=10)
        a.plot(pred, true, marker=mark, color=color, lw=2, label=name)
    a.plot([0, 1], [0, 1], "k--", lw=1)
    a.set(title="Calibration sur le test", xlabel="risque prédit", ylabel="part réelle de retards")
    a.legend(frameon=False)
    imp = permutation_importance(chosen, xte, yte, scoring="roc_auc", n_repeats=10, random_state=SEED)
    pd.Series(imp.importances_mean, FEATURES).rename(LABELS).sort_values().plot.barh(ax=b, color="#475561", width=0.6)
    b.set(title="Importance des variables", xlabel="perte d'AUC si la variable est mélangée")
    for ax in (a, b):
        ax.spines[["top", "right"]].set_visible(False)
    fig.tight_layout()
    fig.savefig(OUT / "modele.png", dpi=200)


if __name__ == "__main__":
    main()
