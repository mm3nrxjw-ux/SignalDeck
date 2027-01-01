#include <winsock2.h>
#include <ws2tcpip.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define MAX_CLIENTS 16
#define BUF_SZ 4096

typedef struct {
    SOCKET s;
    char buf[BUF_SZ];
    int len;
} Client;

static FILE *g_log = NULL;
static int g_ptt = 0;
static double g_swr = 1.2;
static double g_power = 0.5;
static double g_alc = 0.3;
static long long g_freq = 14074000;
static char g_mode[16] = "USB";
static int g_passband = 2400;
static long long g_split_freq = 0;
static int g_split = 0;

static void log_cmd(const char *cmd) {
    if (!g_log) return;
    time_t t = time(NULL);
    struct tm *tm = localtime(&t);
    char ts[32];
    strftime(ts, sizeof(ts), "%H:%M:%S", tm);
    fprintf(g_log, "%s %s\n", ts, cmd);
    fflush(g_log);
}

static void send_all(SOCKET s, const char *data) {
    int len = (int)strlen(data);
    int sent = 0;
    while (sent < len) {
        int n = send(s, data + sent, len - sent, 0);
        if (n <= 0) return;
        sent += n;
    }
}

static void handle_cmd(Client *c, char *cmd) {
    while (*cmd == ' ' || *cmd == '\t') cmd++;
    size_t n = strlen(cmd);
    while (n > 0 && (cmd[n - 1] == ' ' || cmd[n - 1] == '\t' || cmd[n - 1] == '\r')) cmd[--n] = '\0';
    if (!cmd[0]) return;
    log_cmd(cmd);
    char out[256];
    if (strcmp(cmd, "\\get_freq") == 0 || strcmp(cmd, "f") == 0) {
        snprintf(out, sizeof(out), "%lld\n", g_freq);
        send_all(c->s, out);
    } else if (strcmp(cmd, "\\get_mode") == 0 || strcmp(cmd, "m") == 0) {
        snprintf(out, sizeof(out), "%s\n%d\n", g_mode, g_passband);
        send_all(c->s, out);
    } else if (strcmp(cmd, "\\get_ptt") == 0 || strcmp(cmd, "t") == 0) {
        snprintf(out, sizeof(out), "%d\n", g_ptt);
        send_all(c->s, out);
    } else if (strcmp(cmd, "\\get_level RFPOWER") == 0) {
        snprintf(out, sizeof(out), "%.3f\n", g_power);
        send_all(c->s, out);
    } else if (strcmp(cmd, "\\get_level SWR") == 0) {
        snprintf(out, sizeof(out), "%.3f\n", g_swr);
        send_all(c->s, out);
    } else if (strcmp(cmd, "\\get_level ALC") == 0) {
        snprintf(out, sizeof(out), "%.3f\n", g_alc);
        send_all(c->s, out);
    } else if (strncmp(cmd, "\\set_ptt", 8) == 0) {
        int v = atoi(cmd + 8);
        g_ptt = v ? 1 : 0;
        send_all(c->s, "RPRT 0\n");
    } else if (strncmp(cmd, "\\set_freq", 9) == 0) {
        g_freq = atoll(cmd + 9);
        send_all(c->s, "RPRT 0\n");
    } else if (strncmp(cmd, "\\set_mode", 9) == 0) {
        char m[16] = "";
        int pb = 0;
        if (sscanf(cmd + 9, "%15s %d", m, &pb) >= 1) {
            snprintf(g_mode, sizeof(g_mode), "%s", m);
            if (pb > 0) g_passband = pb;
        }
        send_all(c->s, "RPRT 0\n");
    } else if (strncmp(cmd, "\\set_split_freq", 15) == 0) {
        g_split_freq = atoll(cmd + 15);
        send_all(c->s, "RPRT 0\n");
    } else if (strncmp(cmd, "\\set_split_vfo", 14) == 0) {
        int v = atoi(cmd + 14);
        g_split = v ? 1 : 0;
        send_all(c->s, "RPRT 0\n");
    } else if (strncmp(cmd, "\\set_split_mode", 15) == 0 || strncmp(cmd, "\\set_level", 10) == 0 ||
               strncmp(cmd, "\\set_rit", 8) == 0 || strncmp(cmd, "\\set_xit", 8) == 0) {
        send_all(c->s, "RPRT 0\n");
    } else if (strncmp(cmd, "\\mock_swr", 9) == 0) {
        g_swr = atof(cmd + 9);
        send_all(c->s, "RPRT 0\n");
    } else if (strncmp(cmd, "\\mock_power", 11) == 0) {
        g_power = atof(cmd + 11);
        send_all(c->s, "RPRT 0\n");
    } else if (strncmp(cmd, "\\mock_alc", 9) == 0) {
        g_alc = atof(cmd + 9);
        send_all(c->s, "RPRT 0\n");
    } else if (strcmp(cmd, "\\get_split_vfo") == 0) {
        snprintf(out, sizeof(out), "%d\n%s\n", g_split, g_split ? "TX" : "VFOA");
        send_all(c->s, out);
    } else {
        send_all(c->s, "RPRT -1\n");
    }
}

int main(int argc, char **argv) {
    int port = argc > 1 ? atoi(argv[1]) : 4532;
    if (argc > 2) g_swr = atof(argv[2]);
    if (port <= 0 || port > 65535) port = 4532;
    const char *logpath = argc > 3 ? argv[3] : "mock_rig.log";
    g_log = fopen(logpath, "a");
    if (g_log) {
        time_t t = time(NULL);
        fprintf(g_log, "--- mock_rigctld start port %d swr %.2f ---\n", port, g_swr);
        fflush(g_log);
    }

    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return 1;
    SOCKET ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (ls == INVALID_SOCKET) return 1;
    int yes = 1;
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, (const char *)&yes, sizeof(yes));
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons((u_short)port);
    if (bind(ls, (struct sockaddr *)&addr, sizeof(addr)) == SOCKET_ERROR) {
        fprintf(stderr, "bind failed: %d\n", WSAGetLastError());
        return 1;
    }
    if (listen(ls, 8) == SOCKET_ERROR) return 1;
    printf("mock_rigctld listening on 127.0.0.1:%d (SWR %.2f)\n", port, g_swr);
    fflush(stdout);

    Client clients[MAX_CLIENTS];
    for (int i = 0; i < MAX_CLIENTS; i++) { clients[i].s = INVALID_SOCKET; clients[i].len = 0; }

    for (;;) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(ls, &rfds);
        SOCKET maxfd = ls;
        for (int i = 0; i < MAX_CLIENTS; i++) {
            if (clients[i].s != INVALID_SOCKET) {
                FD_SET(clients[i].s, &rfds);
                if (clients[i].s > maxfd) maxfd = clients[i].s;
            }
        }
        struct timeval tv;
        tv.tv_sec = 0;
        tv.tv_usec = 200000;
        int rc = select((int)(maxfd + 1), &rfds, NULL, NULL, &tv);
        if (rc < 0) break;
        if (rc == 0) continue;
        if (FD_ISSET(ls, &rfds)) {
            SOCKET cs = accept(ls, NULL, NULL);
            if (cs != INVALID_SOCKET) {
                int placed = 0;
                for (int i = 0; i < MAX_CLIENTS; i++) {
                    if (clients[i].s == INVALID_SOCKET) {
                        clients[i].s = cs;
                        clients[i].len = 0;
                        placed = 1;
                        log_cmd("[client connected]");
                        break;
                    }
                }
                if (!placed) closesocket(cs);
            }
        }
        for (int i = 0; i < MAX_CLIENTS; i++) {
            if (clients[i].s == INVALID_SOCKET || !FD_ISSET(clients[i].s, &rfds)) continue;
            int room = BUF_SZ - 1 - clients[i].len;
            if (room <= 0) { clients[i].len = 0; room = BUF_SZ - 1; }
            int n = recv(clients[i].s, clients[i].buf + clients[i].len, room, 0);
            if (n <= 0) {
                closesocket(clients[i].s);
                clients[i].s = INVALID_SOCKET;
                clients[i].len = 0;
                log_cmd("[client disconnected]");
                continue;
            }
            clients[i].len += n;
            clients[i].buf[clients[i].len] = '\0';
            char *start = clients[i].buf;
            char *nl;
            while ((nl = strchr(start, '\n')) != NULL) {
                *nl = '\0';
                handle_cmd(&clients[i], start);
                start = nl + 1;
            }
            int rem = (int)(clients[i].buf + clients[i].len - start);
            if (rem > 0) memmove(clients[i].buf, start, rem);
            clients[i].len = rem;
            clients[i].buf[rem] = '\0';
        }
    }
    if (g_log) fclose(g_log);
    return 0;
}
