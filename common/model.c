#include "model.h"
#include <math.h>
#include "model_weights.h"
#include "params.h"

_Static_assert(MODEL_INPUTS == NB_FEATURES, "model_weights.h ne correspond pas a model.h : relancer ai/train.py");

double model_risk(const double x[NB_FEATURES]) {
    double out = MODEL_OUT_BIAS;
    for (int h = 0; h < MODEL_HIDDEN; h++) {
        double s = MODEL_BIAS[h];
        for (int i = 0; i < MODEL_INPUTS; i++) s += MODEL_W[h][i] * (x[i] - MODEL_MEAN[i]) / MODEL_STD[i];
        out += MODEL_OUT[h] * (s > 0 ? s : 0);       /* ReLU */
    }
    return 1.0 / (1.0 + exp(-out));
}

double fallback_risk(double delay, double sched_turn, double pax) {
    /* Escale nominale estimee avec les seuls passagers (0,8 bagage chacun), puis pente lineaire. */
    double need = DEBOARD_BASE + DEBOARD_PAX * pax + BAGS_BASE + BAGS_BAG * 0.8 * pax + BOARD_BASE + BOARD_PAX * pax;
    double r = 0.5 + (delay + need - sched_turn - LATE_MIN) / 30.0;
    return r < 0 ? 0 : r > 1 ? 1 : r;
}

const char *risk_level(double r) { return r >= RISK_CRITICAL ? "CRITIQUE" : r >= RISK_MEDIUM ? "MOYEN" : "FAIBLE"; }
