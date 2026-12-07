/* check.h - Mini-outil de test : CHECK(condition), puis return CHECK_END("nom"). */
#ifndef CHECK_H
#define CHECK_H
#include <stdio.h>
static int check_fail, check_total;
#define CHECK(c) do { check_total++; if (!(c)) { check_fail++; \
    printf("  ECHEC %s:%d : %s\n", __FILE__, __LINE__, #c); } } while (0)
#define CHECK_END(name) (printf("%s : %d/%d verifications reussies\n", name, \
    check_total - check_fail, check_total), check_fail != 0)
#endif
