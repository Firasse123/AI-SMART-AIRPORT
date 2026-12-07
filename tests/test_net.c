/* Deux vrais processus : le parent est le noeud A, l'enfant le noeud B, tue puis relance. */
#define _GNU_SOURCE
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include "check.h"
#include "net.h"
#include "rt.h"

static atomic_int got, disorder, ups, downs;
static atomic_ullong last;

static void on_a(const msg_t *m) {
    uint64_t n = msg_u64(m, "n", 0);
    if (n <= atomic_load(&last)) atomic_fetch_add(&disorder, 1);
    atomic_store(&last, n);
    atomic_fetch_add(&got, 1);
}
static void echo_b(const msg_t *m) {            /* B renvoie le corps a A */
    msg_t r;
    msg_make(&r, MSG_RISK, "B", "%s", m->body);
    net_send('A', &r);
}
static void on_link(char d, int up) { (void)d; atomic_fetch_add(up ? &ups : &downs, 1); }

static pid_t start_b(void) {
    pid_t p = fork();
    if (!p) { if (net_start('B', echo_b)) _exit(1); for (;;) pause(); }
    return p;
}
static void send_n(int from, int to) {
    for (int i = from; i <= to; i++) { msg_t m; msg_make(&m, MSG_PREDICT, "A", "n=%d", i); net_send('B', &m); }
}
static int wait_got(int n, int ms) {
    for (; ms > 0 && atomic_load(&got) < n; ms -= 10) usleep(10000);
    return atomic_load(&got) == n;
}

int main(void) {
    setenv("PORT_BASE", "5701", 1);
    net_on_link = on_link;
    pid_t b = start_b();
    CHECK(!net_start('A', on_a));
    send_n(1, 200);
    CHECK(wait_got(200, 3000));
    CHECK(atomic_load(&disorder) == 0);

    /* Ligne invalide puis message valide sur la meme connexion : la connexion survit. */
    int fd = net_connect('A', 500);
    const char *raw = "n'importe quoi\n201;RISK;B;1;n=201\n5;PING;X;9;k=1\n";
    char ans[64] = "";
    CHECK(fd >= 0 && send(fd, raw, strlen(raw), 0) == (ssize_t)strlen(raw));
    CHECK(wait_got(201, 1000));
    CHECK(recv(fd, ans, sizeof ans - 1, 0) > 0 && !strcmp(ans, "5;PONG;X;9;k=1\n"));
    close(fd);
    net_stats_t s;
    net_stats(&s);
    CHECK(s.invalid == 1 && s.dropped == 0);

    /* B est tue : l'emetteur ne bloque pas, la panne est signalee, puis la liaison revient. */
    kill(b, SIGKILL); waitpid(b, NULL, 0);
    uint64_t t0 = mono_ns();
    send_n(202, 211);
    CHECK(mono_ns() - t0 < 20 * MS);
    usleep(2600000);
    CHECK(atomic_load(&downs) == 1);
    net_stats(&s);
    CHECK(s.dropped == 10);
    b = start_b();
    usleep(200000);
    send_n(212, 231);
    CHECK(wait_got(221, 3000));
    CHECK(atomic_load(&ups) == 1);
    kill(b, SIGKILL); waitpid(b, NULL, 0);
    return CHECK_END("test_net");
}
