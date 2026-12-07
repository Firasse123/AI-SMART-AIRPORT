/* Le modele C doit donner le meme risque que scikit-learn, et vite. */
#include <math.h>
#include <string.h>
#include <time.h>
#include "check.h"
#include "model.h"
#include "model_cases.h"

static double now_us(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1e6 + (double)t.tv_nsec / 1e3;
}

int main(void) {
    int n = (int)(sizeof CASES / sizeof CASES[0]);
    for (int i = 0; i < n; i++) CHECK(fabs(model_risk(CASES[i].x) - CASES[i].risk) < 1e-9);
    /* TU701 du scenario de reference : retard 25, 240 passagers, 150 personnes a la securite */
    double x[NB_FEATURES] = { 25, 75, 240, 200, 12, 150, 3, 2, 0, 0 };
    double risk = model_risk(x);
    CHECK(risk > 0.75);
    x[F_DELAY] = 0; x[F_SEC_QUEUE] = 20;
    CHECK(model_risk(x) < 0.2);
    CHECK(fallback_risk(25, 75, 240) > fallback_risk(0, 75, 240));
    CHECK(fallback_risk(500, 75, 240) == 1 && fallback_risk(0, 500, 100) == 0);
    CHECK(!strcmp(risk_level(0.75), "CRITIQUE") && !strcmp(risk_level(0.74), "MOYEN") && !strcmp(risk_level(0.1), "FAIBLE"));
    double sum = 0, max = 0;
    volatile double sink = 0;
    enum { N = 100000 };
    for (int i = 0; i < N; i++) {
        double t = now_us();
        sink += model_risk(CASES[i % n].x);
        t = now_us() - t;
        sum += t;
        if (t > max) max = t;
    }
    printf("  TU701 de reference : risque %.2f | inference C : moyenne %.2f us, maximum %.1f us sur %d appels\n",
           risk, sum / N, max, N);
    return CHECK_END("test_model");
}
