#define _GNU_SOURCE
#include "msg.h"
#include <errno.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const char *const NAMES[MSG_COUNT] = {
    "NONE", "ARRIVAL", "GATE_DOWN", "SEC_QUEUE", "CREW_DOWN", "TRUCK_DOWN", "WEATHER",
    "PREDICT", "FLIGHT", "CONTEXT", "RISK", "GATE_REQ", "GATE_OK", "START", "PRIO", "DONE",
    "GATE_FREE", "FORGET", "PING", "PONG"
};

const char *msg_name(msg_type_t t) { return t > MSG_NONE && t < MSG_COUNT ? NAMES[t] : "?"; }

msg_type_t msg_type(const char *name) {
    for (int i = 1; i < MSG_COUNT; i++) if (!strcmp(NAMES[i], name)) return (msg_type_t)i;
    return MSG_NONE;
}

int msg_make(msg_t *m, msg_type_t t, const char *origin, const char *fmt, ...) {
    static atomic_ullong next_id = 1;
    struct timespec ts;
    memset(m, 0, sizeof *m);
    clock_gettime(CLOCK_REALTIME, &ts);
    m->id = atomic_fetch_add(&next_id, 1);
    m->type = t;
    m->ts_ns = (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
    snprintf(m->origin, sizeof m->origin, "%s", origin);
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(m->body, sizeof m->body, fmt, ap);
    va_end(ap);
    return n < 0 || (size_t)n >= sizeof m->body ? -1 : 0;
}

int msg_format(const msg_t *m, char *line, size_t n) {
    int k = snprintf(line, n, "%llu;%s;%s;%llu;%s\n", (unsigned long long)m->id, msg_name(m->type),
                     m->origin, (unsigned long long)m->ts_ns, m->body);
    return k < 0 || (size_t)k >= n ? -1 : k;
}

int msg_parse(const char *line, msg_t *m) {
    char name[16];
    unsigned long long id, ts;
    int pos = 0;
    memset(m, 0, sizeof *m);
    if (sscanf(line, "%llu;%15[A-Z_];%7[A-Z];%llu;%n", &id, name, m->origin, &ts, &pos) != 4 || !pos) return -1;
    size_t len = strcspn(line + pos, "\r\n");
    if (len >= sizeof m->body) return -1;
    memcpy(m->body, line + pos, len);
    m->id = id;
    m->ts_ns = ts;
    m->type = msg_type(name);
    return m->type == MSG_NONE ? -1 : 0;
}

int msg_str(const msg_t *m, const char *key, char *out, size_t n) {
    size_t kl = strlen(key);
    for (const char *s = m->body; s; s = strchr(s, ',') ? strchr(s, ',') + 1 : NULL)
        if (!strncmp(s, key, kl) && s[kl] == '=') {
            size_t len = strcspn(s + kl + 1, ",");
            if (len >= n) return -1;
            memcpy(out, s + kl + 1, len);
            out[len] = 0;
            return 0;
        }
    return -1;
}

double msg_num(const msg_t *m, const char *key, double def) {
    char b[32], *end;
    if (msg_str(m, key, b, sizeof b) || !b[0]) return def;
    double v = strtod(b, &end);
    return *end || v != v ? def : v;
}

uint64_t msg_u64(const msg_t *m, const char *key, uint64_t def) {
    char b[32], *end;
    if (msg_str(m, key, b, sizeof b) || b[0] < '0' || b[0] > '9') return def;
    errno = 0;
    unsigned long long v = strtoull(b, &end, 10);
    return *end || errno ? def : v;
}
