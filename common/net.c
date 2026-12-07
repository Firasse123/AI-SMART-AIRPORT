#define _GNU_SOURCE
#include "net.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include "queue.h"
#include "rt.h"

#define NB_NODES    4
#define RETRY_MS    2000     /* premier contact ou coupure : on insiste (ordre de demarrage quelconque) */
#define CONNECT_MS  200

typedef struct { queue_t out; pthread_t th; int fd, down; char dest; } peer_t;
static peer_t peers[NB_NODES];
static char   me;
static void (*handler)(const msg_t *);
void (*net_on_link)(char dest, int up);

static pthread_mutex_t st_mu = PTHREAD_MUTEX_INITIALIZER;
static net_stats_t st;
static double lat_sum;

static void address(char node, char host[64], char port[8], int *remote) {
    char var[8] = "NODE_?";
    var[5] = node;
    const char *env = getenv(var), *base = getenv("PORT_BASE"), *colon = env ? strrchr(env, ':') : NULL;
    snprintf(port, 8, "%d", (base ? atoi(base) : 5601) % 60000 + node - 'A');
    snprintf(host, 64, "127.0.0.1");
    if (colon) {
        snprintf(host, 64, "%.*s", (int)(colon - env), env);
        snprintf(port, 8, "%.5s", colon + 1);
    }
    *remote = colon != NULL;
}

int net_connect(char dest, int timeout_ms) {
    char host[64], port[8];
    int remote, one = 1, err = 0;
    socklen_t len = sizeof err;
    address(dest, host, port, &remote);
    struct addrinfo hints = { .ai_family = AF_INET, .ai_socktype = SOCK_STREAM }, *ai;
    if (getaddrinfo(host, port, &hints, &ai)) return -1;
    int fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) { freeaddrinfo(ai); return -1; }
    int rc = connect(fd, ai->ai_addr, ai->ai_addrlen);
    freeaddrinfo(ai);
    if (rc && errno == EINPROGRESS) {
        struct pollfd p = { .fd = fd, .events = POLLOUT };
        rc = poll(&p, 1, timeout_ms) == 1 && !getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) && !err ? 0 : -1;
    }
    if (rc) { close(fd); return -1; }
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) & ~O_NONBLOCK);
    struct timeval tv = { .tv_usec = 500000 };
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);     /* petits messages : pas de regroupement */
    return fd;
}

static int send_all(int fd, const char *b, size_t n) {
    while (n) {
        ssize_t k = send(fd, b, n, MSG_NOSIGNAL);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) return -1;
        b += k; n -= (size_t)k;
    }
    return 0;
}

/* --- Envoi ------------------------------------------------------------------------------------- */
static void set_down(peer_t *p, int down) {
    if (p->down != down) { p->down = down; if (net_on_link) net_on_link(p->dest, !down); }
}

static int deliver(peer_t *p, const char *line, size_t n) {
    uint64_t limit = mono_ns() + (p->down ? 0 : RETRY_MS * MS);      /* deja en panne : un seul essai */
    for (;;) {
        char c;
        /* Si le correspondant a ferme, send() reussirait encore une fois et le message serait perdu. */
        if (p->fd >= 0 && recv(p->fd, &c, 1, MSG_PEEK | MSG_DONTWAIT) == 0) { close(p->fd); p->fd = -1; }
        if (p->fd < 0) p->fd = net_connect(p->dest, CONNECT_MS);
        if (p->fd >= 0) {
            if (!send_all(p->fd, line, n)) { set_down(p, 0); return 0; }
            close(p->fd); p->fd = -1;
        }
        if (mono_ns() >= limit) { set_down(p, 1); return -1; }
        sleep_until(mono_ns() + 20 * MS);
    }
}

static void *sender(void *arg) {
    peer_t *p = arg;
    item_t it;
    char line[MSG_LINE];
    while (!queue_pop(&p->out, &it)) {
        int n = msg_format(&it.msg, line, sizeof line), ok = n > 0 && !deliver(p, line, (size_t)n);
        pthread_mutex_lock(&st_mu);
        if (ok) st.sent++; else st.dropped++;
        pthread_mutex_unlock(&st_mu);
    }
    if (p->fd >= 0) close(p->fd);
    return NULL;
}

int net_send(char dest, const msg_t *m) {
    if (dest < 'A' || dest >= 'A' + NB_NODES || queue_push(&peers[dest - 'A'].out, m)) {
        pthread_mutex_lock(&st_mu); st.dropped++; pthread_mutex_unlock(&st_mu);
        return -1;
    }
    return 0;
}

/* --- Reception --------------------------------------------------------------------------------- */
static void receive(int fd, const char *line) {
    msg_t m;
    if (msg_parse(line, &m)) {
        pthread_mutex_lock(&st_mu); st.invalid++; pthread_mutex_unlock(&st_mu);
        return;
    }
    if (m.type == MSG_PING) {                   /* mesure reseau : reponse immediate sur la meme connexion */
        char out[MSG_LINE];
        m.type = MSG_PONG;
        int n = msg_format(&m, out, sizeof out);
        if (n > 0) send_all(fd, out, (size_t)n);
        return;
    }
    struct timespec now;
    clock_gettime(CLOCK_REALTIME, &now);
    double lat = ((double)now.tv_sec * 1e9 + (double)now.tv_nsec - (double)m.ts_ns) / 1e6;
    pthread_mutex_lock(&st_mu);
    st.received++;
    lat_sum += lat;
    if (lat > st.lat_max_ms) st.lat_max_ms = lat;
    pthread_mutex_unlock(&st_mu);
    handler(&m);
}

static void *reader(void *arg) {
    int fd = (int)(intptr_t)arg, skip = 0;
    char buf[8192];
    size_t have = 0;
    for (;;) {
        ssize_t k = recv(fd, buf + have, sizeof buf - 1 - have, 0);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) break;
        have += (size_t)k;
        buf[have] = 0;
        char *s = buf, *nl;
        while ((nl = memchr(s, '\n', have - (size_t)(s - buf)))) {
            *nl = 0;
            if (!skip) receive(fd, s);
            skip = 0;
            s = nl + 1;
        }
        have -= (size_t)(s - buf);
        memmove(buf, s, have);
        if (have == sizeof buf - 1) { have = 0; skip = 1; }          /* ligne demesuree : ignoree en entier */
    }
    close(fd);
    return NULL;
}

static void *acceptor(void *arg) {
    int srv = (int)(intptr_t)arg, one = 1;
    for (;;) {
        int fd = accept4(srv, NULL, NULL, SOCK_CLOEXEC);
        if (fd < 0) { if (errno != EINTR) sleep_until(mono_ns() + 10 * MS); continue; }
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
        pthread_t th;
        if (rt_spawn(&th, PRIO_NET, reader, (void *)(intptr_t)fd)) close(fd); else pthread_detach(th);
    }
    return NULL;
}

int net_start(char self, void (*on_msg)(const msg_t *)) {
    me = self;
    handler = on_msg;
    if (self != 'S') {
        char host[64], port[8];
        int remote, one = 1, srv = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
        address(self, host, port, &remote);
        struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons((uint16_t)atoi(port)),
                                 .sin_addr.s_addr = htonl(remote ? INADDR_ANY : INADDR_LOOPBACK) };
        setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
        if (srv < 0 || bind(srv, (struct sockaddr *)&a, sizeof a) || listen(srv, 64)) {
            fprintf(stderr, "noeud %c, port %s : %s\n", self, port, strerror(errno));
            return -1;
        }
        pthread_t th;
        if (rt_spawn(&th, PRIO_NET, acceptor, (void *)(intptr_t)srv)) return -1;
        pthread_detach(th);
    }
    for (int i = 0; i < NB_NODES; i++) {
        peers[i].fd = -1; peers[i].down = 0; peers[i].dest = (char)('A' + i);
        queue_init(&peers[i].out);
        if (peers[i].dest != self && rt_spawn(&peers[i].th, PRIO_NET, sender, &peers[i])) return -1;
    }
    return 0;
}

void net_stats(net_stats_t *s) {
    pthread_mutex_lock(&st_mu);
    *s = st;
    s->lat_avg_ms = st.received ? lat_sum / (double)st.received : 0;
    pthread_mutex_unlock(&st_mu);
}

void net_stop(void) {
    for (int i = 0; i < NB_NODES; i++) if (peers[i].dest != me) queue_close(&peers[i].out);
    for (int i = 0; i < NB_NODES; i++) if (peers[i].dest != me) pthread_join(peers[i].th, NULL);
}
