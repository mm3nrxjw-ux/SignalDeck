#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#pragma comment(lib, "ws2_32.lib")

static SOCKET g_sock = INVALID_SOCKET;

static int send_all(SOCKET s, const void *data, int len) {
    const char *p = (const char *)data;
    while (len > 0) {
        int n = send(s, p, len, 0);
        if (n <= 0) return -1;
        p += n; len -= n;
    }
    return 0;
}

static int recv_all(SOCKET s, void *data, int len) {
    char *p = (char *)data;
    while (len > 0) {
        int n = recv(s, p, len, 0);
        if (n <= 0) return -1;
        p += n; len -= n;
    }
    return 0;
}

static const char b64tab[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static void b64_encode(const uint8_t *in, int len, char *out) {
    int o = 0;
    for (int i = 0; i < len; i += 3) {
        uint32_t v = (uint32_t)in[i] << 16;
        if (i + 1 < len) v |= (uint32_t)in[i + 1] << 8;
        if (i + 2 < len) v |= in[i + 2];
        out[o++] = b64tab[(v >> 18) & 63];
        out[o++] = b64tab[(v >> 12) & 63];
        out[o++] = (i + 1 < len) ? b64tab[(v >> 6) & 63] : '=';
        out[o++] = (i + 2 < len) ? b64tab[v & 63] : '=';
    }
    out[o] = 0;
}

static int b64_val(int c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

static uint8_t *b64_decode(const char *in, int *out_len) {
    int n = (int)strlen(in);
    uint8_t *out = (uint8_t *)malloc((size_t)n + 4);
    if (!out) return NULL;
    int o = 0;
    uint32_t acc = 0;
    int bits = 0;
    for (int i = 0; i < n; i++) {
        int v = b64_val((unsigned char)in[i]);
        if (v < 0) continue;
        acc = (acc << 6) | (uint32_t)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out[o++] = (uint8_t)((acc >> bits) & 0xFF);
        }
    }
    *out_len = o;
    return out;
}

static SOCKET ws_connect(const char *host, int port, const char *path) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return INVALID_SOCKET;
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons((u_short)port);
    a.sin_addr.s_addr = inet_addr(host);
    if (connect(s, (struct sockaddr *)&a, sizeof(a)) != 0) { closesocket(s); return INVALID_SOCKET; }
    DWORD tv = 6000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&tv, sizeof(tv));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&tv, sizeof(tv));
    uint8_t key[16];
    for (int i = 0; i < 16; i++) key[i] = (uint8_t)(rand() & 0xFF);
    char keyb64[32];
    b64_encode(key, 16, keyb64);
    char req[1024];
    int n = snprintf(req, sizeof(req),
                     "GET %s HTTP/1.1\r\nHost: %s:%d\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                     "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n",
                     path, host, port, keyb64);
    if (send_all(s, req, n) != 0) { closesocket(s); return INVALID_SOCKET; }
    char resp[2048];
    int got = 0;
    while (got < (int)sizeof(resp) - 1) {
        int r = recv(s, resp + got, 1, 0);
        if (r <= 0) break;
        got++;
        resp[got] = 0;
        if (got >= 4 && strcmp(resp + got - 4, "\r\n\r\n") == 0) break;
    }
    if (!strstr(resp, "101")) { closesocket(s); return INVALID_SOCKET; }
    return s;
}

static int ws_send(SOCKET s, int opcode, const void *data, int len) {
    uint8_t hdr[14];
    int h = 0;
    hdr[h++] = (uint8_t)(0x80 | (opcode & 0x0F));
    if (len < 126) hdr[h++] = (uint8_t)(0x80 | len);
    else if (len <= 65535) {
        hdr[h++] = 0x80 | 126;
        hdr[h++] = (uint8_t)(len >> 8);
        hdr[h++] = (uint8_t)(len & 0xFF);
    } else {
        hdr[h++] = 0x80 | 127;
        uint64_t l = (uint64_t)len;
        for (int i = 7; i >= 0; i--) hdr[h++] = (uint8_t)((l >> (i * 8)) & 0xFF);
    }
    uint8_t mask[4];
    for (int i = 0; i < 4; i++) mask[i] = (uint8_t)(rand() & 0xFF);
    memcpy(hdr + h, mask, 4);
    h += 4;
    if (send_all(s, hdr, h) != 0) return -1;
    uint8_t *buf = (uint8_t *)malloc((size_t)len + 8);
    if (!buf) return -1;
    for (int i = 0; i < len; i++) buf[i] = ((const uint8_t *)data)[i] ^ mask[i & 3];
    int rc = send_all(s, buf, len);
    free(buf);
    return rc;
}

static int ws_recv_msg(SOCKET s, char **out) {
    char *acc = NULL;
    int acc_len = 0;
    for (;;) {
        uint8_t h[2];
        if (recv_all(s, h, 2) != 0) { free(acc); return -1; }
        int fin = h[0] & 0x80;
        int opcode = h[0] & 0x0F;
        int masked = h[1] & 0x80;
        uint64_t len = h[1] & 0x7F;
        if (len == 126) {
            uint8_t e[2];
            if (recv_all(s, e, 2) != 0) { free(acc); return -1; }
            len = ((uint64_t)e[0] << 8) | e[1];
        } else if (len == 127) {
            uint8_t e[8];
            if (recv_all(s, e, 8) != 0) { free(acc); return -1; }
            len = 0;
            for (int i = 0; i < 8; i++) len = (len << 8) | e[i];
        }
        uint8_t mask[4] = {0, 0, 0, 0};
        if (masked) { if (recv_all(s, mask, 4) != 0) { free(acc); return -1; } }
        if (len > 32 * 1024 * 1024) { free(acc); return -1; }
        uint8_t *payload = (uint8_t *)malloc((size_t)len + 1);
        if (!payload) { free(acc); return -1; }
        if (len > 0 && recv_all(s, payload, (int)len) != 0) { free(payload); free(acc); return -1; }
        if (masked) for (uint64_t i = 0; i < len; i++) payload[i] ^= mask[i & 3];
        payload[len] = 0;
        if (opcode == 0x9) {
            ws_send(s, 0xA, payload, (int)len);
            free(payload);
            continue;
        }
        if (opcode == 0x8) { free(payload); free(acc); return -1; }
        if (opcode == 0x1 || opcode == 0x2 || opcode == 0x0) {
            char *nb = (char *)realloc(acc, (size_t)acc_len + (size_t)len + 1);
            if (!nb) { free(payload); free(acc); return -1; }
            acc = nb;
            memcpy(acc + acc_len, payload, (size_t)len);
            acc_len += (int)len;
            acc[acc_len] = 0;
            free(payload);
            if (fin) { *out = acc; return acc_len; }
        } else {
            free(payload);
        }
    }
}

static int cdp_call(SOCKET s, int id, const char *method, const char *params_json, char **response) {
    char *msg = NULL;
    int n = 0;
    if (params_json) {
        n = snprintf(NULL, 0, "{\"id\":%d,\"method\":\"%s\",\"params\":%s}", id, method, params_json);
        msg = (char *)malloc((size_t)n + 1);
        snprintf(msg, (size_t)n + 1, "{\"id\":%d,\"method\":\"%s\",\"params\":%s}", id, method, params_json);
    } else {
        n = snprintf(NULL, 0, "{\"id\":%d,\"method\":\"%s\"}", id, method);
        msg = (char *)malloc((size_t)n + 1);
        snprintf(msg, (size_t)n + 1, "{\"id\":%d,\"method\":\"%s\"}", id, method);
    }
    if (!msg) return -1;
    int rc = ws_send(s, 1, msg, n);
    free(msg);
    if (rc != 0) return -1;
    char idpat[32];
    snprintf(idpat, sizeof(idpat), "\"id\":%d", id);
    for (int tries = 0; tries < 200; tries++) {
        char *m = NULL;
        if (ws_recv_msg(s, &m) < 0) return -1;
        if (strstr(m, idpat)) {
            if (response) *response = m; else free(m);
            return 0;
        }
        free(m);
    }
    return -1;
}

static int http_get(const char *host, int port, const char *path, char *out, int out_sz) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return -1;
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons((u_short)port);
    a.sin_addr.s_addr = inet_addr(host);
    if (connect(s, (struct sockaddr *)&a, sizeof(a)) != 0) { closesocket(s); return -1; }
    DWORD tv = 3000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&tv, sizeof(tv));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&tv, sizeof(tv));
    char req[512];
    int n = snprintf(req, sizeof(req), "GET %s HTTP/1.1\r\nHost: %s:%d\r\nConnection: close\r\n\r\n", path, host, port);
    send_all(s, req, n);
    int got = 0;
    while (got < out_sz - 1) {
        int r = recv(s, out + got, out_sz - 1 - got, 0);
        if (r <= 0) break;
        got += r;
    }
    out[got] = 0;
    closesocket(s);
    return got;
}

static int extract_ws_url(const char *json, char *out, int out_sz) {
    const char *p = strstr(json, "\"type\": \"page\"");
    if (!p) p = strstr(json, "\"type\":\"page\"");
    if (!p) return -1;
    const char *w = strstr(p, "\"webSocketDebuggerUrl\"");
    if (!w) return -1;
    const char *c = strchr(w, ':');
    if (!c) return -1;
    const char *q1 = strchr(c, '"');
    if (!q1) return -1;
    const char *q2 = strchr(q1 + 1, '"');
    if (!q2) return -1;
    int len = (int)(q2 - q1 - 1);
    if (len >= out_sz) len = out_sz - 1;
    memcpy(out, q1 + 1, (size_t)len);
    out[len] = 0;
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "Usage: cdp_shot <url> <out.png> [wait_ms] [js_to_eval]\n");
        return 1;
    }
    const char *url = argv[1];
    const char *outpath = argv[2];
    int wait_ms = argc > 3 ? atoi(argv[3]) : 2500;
    const char *eval_js = argc > 4 ? argv[4] : NULL;

    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    srand((unsigned)GetTickCount());
    int port = 9400 + (int)(GetTickCount() % 400);
    char profile[MAX_PATH];
    snprintf(profile, sizeof(profile), "C:\\Users\\mm3nr\\capy\\work\\SignalDeck-build\\cdp-profile-%d", port);
    char cmd[2048];
    snprintf(cmd, sizeof(cmd),
             "\"C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe\" --headless=new --disable-gpu --no-sandbox "
             "--disable-frame-rate-limit --disable-gpu-vsync --disable-background-timer-throttling "
             "--disable-renderer-backgrounding --disable-backgrounding-occluded-windows "
             "--disable-features=CalculateNativeWinOcclusion "
             "--no-first-run --no-default-browser-check --hide-scrollbars --remote-debugging-port=%d "
             "--user-data-dir=\"%s\" --window-size=1440,900 about:blank", port, profile);
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof(si));
    memset(&pi, 0, sizeof(pi));
    si.cb = sizeof(si);
    SECURITY_ATTRIBUTES sa;
    memset(&sa, 0, sizeof(sa));
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE hNul = CreateFileA("NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.hStdInput = hNul;
    si.hStdOutput = hNul;
    si.hStdError = hNul;
    si.wShowWindow = SW_HIDE;
    BOOL started = CreateProcessA(NULL, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
    if (hNul != INVALID_HANDLE_VALUE) CloseHandle(hNul);
    if (!started) {
        fprintf(stderr, "cdp_shot: could not start Chrome\n");
        return 1;
    }
    char json[16384];
    int ok = 0;
    for (int i = 0; i < 60; i++) {
        Sleep(150);
        if (http_get("127.0.0.1", port, "/json/list", json, sizeof(json)) > 0 && strstr(json, "webSocketDebuggerUrl")) { ok = 1; break; }
    }
    if (!ok) {
        fprintf(stderr, "cdp_shot: Chrome debug endpoint did not come up\n");
        TerminateProcess(pi.hProcess, 1);
        return 1;
    }
    fprintf(stderr, "cdp_shot: debug endpoint ready\n");
    char wsurl[512];
    if (extract_ws_url(json, wsurl, sizeof(wsurl)) != 0) {
        fprintf(stderr, "cdp_shot: no page target\n");
        TerminateProcess(pi.hProcess, 1);
        return 1;
    }
    const char *ws = strstr(wsurl, "ws://");
    const char *slash = ws ? strchr(ws + 5, '/') : NULL;
    if (!ws || !slash) { fprintf(stderr, "cdp_shot: bad ws url %s\n", wsurl); TerminateProcess(pi.hProcess, 1); return 1; }
    char hostport[128];
    int hl = (int)(slash - (ws + 5));
    if (hl > (int)sizeof(hostport) - 1) hl = (int)sizeof(hostport) - 1;
    memcpy(hostport, ws + 5, (size_t)hl);
    hostport[hl] = 0;
    char *colon = strchr(hostport, ':');
    int wsport = 80;
    if (colon) { *colon = 0; wsport = atoi(colon + 1); }
    SOCKET s = ws_connect(hostport, wsport, slash);
    if (s == INVALID_SOCKET) { fprintf(stderr, "cdp_shot: ws connect failed\n"); TerminateProcess(pi.hProcess, 1); return 1; }
    fprintf(stderr, "cdp_shot: ws connected %s\n", wsurl);

    cdp_call(s, 1, "Page.enable", NULL, NULL);
    fprintf(stderr, "cdp_shot: page enabled\n");
    char params[2048];
    snprintf(params, sizeof(params), "{\"url\":\"%s\"}", url);
    cdp_call(s, 2, "Page.navigate", params, NULL);
    fprintf(stderr, "cdp_shot: navigated\n");
    Sleep((DWORD)wait_ms);
    fprintf(stderr, "cdp_shot: waited\n");
    if (eval_js && eval_js[0]) {
        char *esc = (char *)malloc(strlen(eval_js) * 2 + 64);
        int e = 0;
        for (const char *p = eval_js; *p; p++) {
            if (*p == '"' || *p == '\\') esc[e++] = '\\';
            if (*p == '\n') { esc[e++] = '\\'; esc[e++] = 'n'; continue; }
            esc[e++] = *p;
        }
        esc[e] = 0;
        char ep[8192];
        snprintf(ep, sizeof(ep), "{\"expression\":\"%s\",\"returnByValue\":true}", esc);
        char *resp = NULL;
        if (cdp_call(s, 3, "Runtime.evaluate", ep, &resp) == 0 && resp) {
            char *v = strstr(resp, "\"value\":");
            if (v) {
                printf("EVAL: %s\n", v);
            }
            free(resp);
        }
        free(esc);
        Sleep(600);
    }
    char *shot = NULL;
    if (cdp_call(s, 4, "Page.captureScreenshot", "{\"format\":\"png\"}", &shot) != 0 || !shot) {
        fprintf(stderr, "cdp_shot: captureScreenshot failed\n");
        closesocket(s);
        TerminateProcess(pi.hProcess, 1);
        return 1;
    }
    const char *dp = strstr(shot, "\"data\":\"");
    if (!dp) { fprintf(stderr, "cdp_shot: no data in response\n"); free(shot); closesocket(s); TerminateProcess(pi.hProcess, 1); return 1; }
    dp += 8;
    const char *de = strchr(dp, '"');
    if (!de) { fprintf(stderr, "cdp_shot: bad data\n"); free(shot); closesocket(s); TerminateProcess(pi.hProcess, 1); return 1; }
    int blen = (int)(de - dp);
    char *b64 = (char *)malloc((size_t)blen + 1);
    memcpy(b64, dp, (size_t)blen);
    b64[blen] = 0;
    int png_len = 0;
    uint8_t *png = b64_decode(b64, &png_len);
    FILE *f = fopen(outpath, "wb");
    if (!f || !png) { fprintf(stderr, "cdp_shot: cannot write %s\n", outpath); }
    else { fwrite(png, 1, (size_t)png_len, f); fclose(f); printf("Wrote %s (%d bytes)\n", outpath, png_len); }
    free(png); free(b64); free(shot);
    closesocket(s);
    char kill[128];
    snprintf(kill, sizeof(kill), "taskkill /PID %lu /T /F >nul 2>&1", (unsigned long)pi.dwProcessId);
    system(kill);
    TerminateProcess(pi.hProcess, 0);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    WSACleanup();
    return 0;
}
