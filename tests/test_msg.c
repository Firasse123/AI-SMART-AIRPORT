#include <string.h>
#include "check.h"
#include "msg.h"

int main(void) {
    msg_t a, b;
    char line[MSG_LINE], s[16];
    CHECK(msg_make(&a, MSG_ARRIVAL, "SIM", "flight=%s,delay=%d", "TU701", 25) == 0);
    CHECK(msg_format(&a, line, sizeof line) > 0);
    CHECK(msg_parse(line, &b) == 0);
    CHECK(a.id == b.id && a.ts_ns == b.ts_ns && b.type == MSG_ARRIVAL && !strcmp(b.origin, "SIM"));
    CHECK(msg_str(&b, "flight", s, sizeof s) == 0 && !strcmp(s, "TU701"));
    CHECK(msg_num(&b, "delay", -1) == 25);
    CHECK(msg_num(&b, "lay", -1) == -1);              /* pas de correspondance partielle de cle */
    CHECK(msg_str(&b, "flight", s, 3) == -1);         /* tampon trop petit : refuse, pas tronque */
    msg_make(&a, MSG_START, "C", "t0=18446744073709551615,x=abc");
    CHECK(msg_u64(&a, "t0", 0) == UINT64_MAX);        /* pas d'arrondi en virgule flottante */
    CHECK(msg_num(&a, "x", 7) == 7);
    CHECK(msg_parse("n'importe quoi", &b) == -1);
    CHECK(msg_parse("1;INCONNU;SIM;5;a=1", &b) == -1);
    CHECK(msg_parse("1;PING;SIM;5;\n", &b) == 0 && !b.body[0]);
    char big[400];
    memset(big, 'x', sizeof big - 1); big[sizeof big - 1] = 0;
    CHECK(msg_make(&a, MSG_PING, "SIM", "%s", big) == -1);
    for (int t = 1; t < MSG_COUNT; t++) CHECK(msg_type(msg_name((msg_type_t)t)) == (msg_type_t)t);
    return CHECK_END("test_msg");
}
