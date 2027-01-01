#include "app.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <ctype.h>

#define AX25_RAW_MAX 4096
#define AX25_FRAME_MAX 512
#define AX25_MARK_HZ 1200.0f
#define AX25_SPACE_HZ 2200.0f
#define AX25_BAUD 1200.0f

typedef struct {
    char call[8];
    int ssid;
    int hbit;
} Ax25Addr;

static uint16_t ax25_fcs(const uint8_t *data, int len) {
    uint16_t fcs = 0xFFFF;
    for (int i = 0; i < len; i++) {
        uint8_t b = data[i];
        for (int k = 0; k < 8; k++) {
            if ((fcs ^ b) & 1) fcs = (uint16_t)((fcs >> 1) ^ 0x8408);
            else fcs >>= 1;
            b >>= 1;
        }
    }
    return (uint16_t)(fcs ^ 0xFFFF);
}

static void ax25_upper_call(char *dst, int dst_sz, const char *src) {
    int n = 0;
    if (src) {
        while (*src == ' ' || *src == '\t') src++;
        while (*src && *src != '-' && *src != ' ' && *src != ',' && *src != '\t' && n < dst_sz - 1) {
            dst[n++] = (char)toupper((unsigned char)*src++);
        }
    }
    dst[n] = '\0';
    if (n == 0) snprintf(dst, dst_sz, "NOCALL");
}

static int ax25_parse_addr(const char *text, Ax25Addr *a, int allow_hbit) {
    memset(a, 0, sizeof(*a));
    char tmp[32];
    snprintf(tmp, sizeof(tmp), "%s", text ? text : "");
    char *p = tmp;
    while (*p == ' ') p++;
    char *dash = strchr(p, '-');
    int hbit = 0;
    if (allow_hbit) {
        char *star = strchr(p, '*');
        if (star) { hbit = 1; *star = '\0'; }
    }
    if (dash) { *dash = '\0'; a->ssid = atoi(dash + 1); }
    ax25_upper_call(a->call, sizeof(a->call), p);
    a->ssid = sd_clampi(a->ssid, 0, 15);
    a->hbit = hbit;
    return 0;
}

static int ax25_parse_digis(const char *text, Ax25Addr *digis, int max) {
    if (!text || !text[0]) return 0;
    char copy[256];
    snprintf(copy, sizeof(copy), "%s", text);
    int n = 0;
    char *p = copy;
    while (*p && n < max) {
        while (*p == ' ' || *p == ',') p++;
        if (!*p) break;
        char *start = p;
        while (*p && *p != ',') p++;
        if (*p == ',') { *p = '\0'; p++; }
        ax25_parse_addr(start, &digis[n], 1);
        if (digis[n].call[0]) n++;
    }
    return n;
}

static void ax25_encode_addr(uint8_t *out, const Ax25Addr *a, int last) {
    char call[7];
    memset(call, ' ', 6);
    int n = (int)strlen(a->call);
    if (n > 6) n = 6;
    memcpy(call, a->call, (size_t)n);
    for (int i = 0; i < 6; i++) out[i] = (uint8_t)((unsigned char)call[i] << 1);
    out[6] = (uint8_t)(0x60 | ((a->ssid & 0x0F) << 1) | (last ? 1 : 0) | (a->hbit ? 0x80 : 0));
}

static int ax25_build_frame(const char *src, int src_ssid, const char *dst, int dst_ssid,
                            const char *digis, const char *info, uint8_t *out, int max) {
    Ax25Addr sa, da, dg[8];
    ax25_parse_addr(src, &sa, 0);
    ax25_parse_addr(dst, &da, 0);
    sa.ssid = sd_clampi(src_ssid, 0, 15);
    da.ssid = sd_clampi(dst_ssid, 0, 15);
    int nd = ax25_parse_digis(digis, dg, 8);
    int addr_bytes = (2 + nd) * 7;
    if (addr_bytes + 4 > max) return -1;
    int pos = 0;
    int total_addrs = 2 + nd;
    ax25_encode_addr(out + pos, &da, total_addrs == 1); pos += 7;
    ax25_encode_addr(out + pos, &sa, total_addrs == 2); pos += 7;
    for (int i = 0; i < nd; i++) {
        ax25_encode_addr(out + pos, &dg[i], i == nd - 1);
        pos += 7;
    }
    out[pos++] = 0x03; /* UI */
    out[pos++] = 0xF0; /* no layer 3 */
    int ilen = info ? (int)strlen(info) : 0;
    int max_info = max - pos - 2;
    if (ilen > max_info) ilen = max_info;
    if (ilen < 0) ilen = 0;
    memcpy(out + pos, info ? info : "", (size_t)ilen);
    pos += ilen;
    uint16_t fcs = ax25_fcs(out, pos);
    out[pos++] = (uint8_t)(fcs & 0xFF);
    out[pos++] = (uint8_t)(fcs >> 8);
    return pos;
}

static void ax25_addr_to_string(const uint8_t *p, char *out, int out_sz, int *ssid_out, int *hbit_out, int *last_out) {
    char call[7];
    int n = 0;
    for (int i = 0; i < 6; i++) {
        char c = (char)(p[i] >> 1);
        if (c != ' ' && c >= 32 && c < 127) call[n++] = c;
    }
    call[n] = '\0';
    int ssid = (p[6] >> 1) & 0x0F;
    int last = p[6] & 1;
    int hbit = (p[6] & 0x80) ? 1 : 0;
    if (ssid) snprintf(out, out_sz, "%s-%d", call, ssid);
    else snprintf(out, out_sz, "%s", call);
    if (ssid_out) *ssid_out = ssid;
    if (hbit_out) *hbit_out = hbit;
    if (last_out) *last_out = last;
}

static int ax25_format_frame(const uint8_t *frame, int len, char *out, int out_sz) {
    if (len < 18) return -1;
    int pos = 0;
    char addrs[10][24];
    int naddr = 0;
    while (pos + 7 <= len && naddr < 10) {
        int ssid = 0, hbit = 0, last = 0;
        char a[24];
        ax25_addr_to_string(frame + pos, a, sizeof(a), &ssid, &hbit, &last);
        if (hbit) {
            int l = (int)strlen(a);
            if (l + 1 < (int)sizeof(a)) { a[l] = '*'; a[l + 1] = '\0'; }
        }
        snprintf(addrs[naddr++], sizeof(addrs[0]), "%s", a);
        pos += 7;
        if (last) break;
    }
    if (naddr < 2 || pos + 2 > len - 2) return -1;
    uint8_t ctrl = frame[pos++];
    uint8_t pid = frame[pos++];
    int ilen = len - 2 - pos;
    if (ilen < 0) ilen = 0;
    if (ilen > 512) ilen = 512;
    int w = snprintf(out, out_sz, "%s>%s", addrs[1], addrs[0]);
    for (int i = 2; i < naddr && w < out_sz - 2; i++) {
        w += snprintf(out + w, out_sz - w, ",%s", addrs[i]);
    }
    if (w < out_sz - 1) {
        w += snprintf(out + w, out_sz - w, "%c", (ctrl == 0x03 && pid == 0xF0) ? ':' : ';');
    }
    for (int i = 0; i < ilen && w < out_sz - 1; i++) {
        char c = (char)frame[pos + i];
        if (c == '\r' || c == '\n') c = ' ';
        if ((unsigned char)c < 32 || (unsigned char)c >= 127) c = '.';
        out[w++] = c;
    }
    out[w] = '\0';
    return 0;
}

/* ---------------- KISS ---------------- */

static SOCKET g_kiss_listen = INVALID_SOCKET;
static HANDLE g_kiss_thread = NULL;
static volatile int g_kiss_stop = 0;
static CRITICAL_SECTION g_kiss_lock;
static SOCKET g_kiss_clients[8];
static int g_kiss_client_count = 0;
static int g_kiss_port_num = 8001;
static bool g_kiss_wsa = false;
static INIT_ONCE g_kiss_once = INIT_ONCE_STATIC_INIT;
static uint8_t g_kiss_rxbuf[8][1024];
static int g_kiss_rxlen[8];
static int g_kiss_inframe[8];
static int g_kiss_esc[8];

static void kiss_send_frame(const uint8_t *frame, int len);
static void ax25_kiss_tx(const uint8_t *frame, int len);

static BOOL CALLBACK kiss_init_once(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once; (void)param; (void)ctx;
    InitializeCriticalSection(&g_kiss_lock);
    for (int i = 0; i < 8; i++) {
        g_kiss_clients[i] = INVALID_SOCKET;
        g_kiss_rxlen[i] = 0;
        g_kiss_inframe[i] = 0;
        g_kiss_esc[i] = 0;
    }
    return TRUE;
}

static void kiss_ensure_init(void) {
    InitOnceExecuteOnce(&g_kiss_once, kiss_init_once, NULL, NULL);
}

int kiss_port(void) { return g_kiss_port_num; }

static void kiss_send_raw(SOCKET s, const uint8_t *data, int len) {
    send(s, (const char *)data, len, 0);
}

static void kiss_send_return(SOCKET s) {
    uint8_t b[3] = {0xC0, 0xFF, 0xC0};
    kiss_send_raw(s, b, 3);
}

static void kiss_send_frame(const uint8_t *frame, int len) {
    if (len <= 0) return;
    kiss_ensure_init();
    uint8_t *buf = (uint8_t *)malloc((size_t)len * 2 + 4);
    if (!buf) return;
    int p = 0;
    buf[p++] = 0xC0;
    buf[p++] = 0x00;
    for (int i = 0; i < len; i++) {
        uint8_t b = frame[i];
        if (b == 0xC0) { buf[p++] = 0xDB; buf[p++] = 0xDC; }
        else if (b == 0xDB) { buf[p++] = 0xDB; buf[p++] = 0xDD; }
        else buf[p++] = b;
    }
    buf[p++] = 0xC0;
    EnterCriticalSection(&g_kiss_lock);
    for (int i = 0; i < 8; i++) {
        if (g_kiss_clients[i] != INVALID_SOCKET) {
            int rc = send(g_kiss_clients[i], (const char *)buf, p, 0);
            if (rc == SOCKET_ERROR) {
                closesocket(g_kiss_clients[i]);
                g_kiss_clients[i] = INVALID_SOCKET;
            }
        }
    }
    LeaveCriticalSection(&g_kiss_lock);
    free(buf);
}

static void kiss_handle_frame(SOCKET s, const uint8_t *frame, int len) {
    if (len < 1) return;
    uint8_t cmd = frame[0];
    int port = cmd >> 4;
    int type = cmd & 0x0F;
    (void)port;
    if (type == 0x00) {
        if (len > 1) ax25_kiss_tx(frame + 1, len - 1);
    } else if (type == 0x0F) {
        kiss_send_return(s);
    }
}

static DWORD WINAPI kiss_thread_proc(LPVOID arg) {
    (void)arg;
    fd_set rfds;
    struct timeval tv;
    while (!g_kiss_stop) {
        FD_ZERO(&rfds);
        FD_SET(g_kiss_listen, &rfds);
        SOCKET maxfd = g_kiss_listen;
        EnterCriticalSection(&g_kiss_lock);
        for (int i = 0; i < 8; i++) {
            if (g_kiss_clients[i] != INVALID_SOCKET) {
                FD_SET(g_kiss_clients[i], &rfds);
                if (g_kiss_clients[i] > maxfd) maxfd = g_kiss_clients[i];
            }
        }
        LeaveCriticalSection(&g_kiss_lock);
        tv.tv_sec = 0; tv.tv_usec = 200000;
        int rc = select((int)(maxfd + 1), &rfds, NULL, NULL, &tv);
        if (rc <= 0) continue;
        if (FD_ISSET(g_kiss_listen, &rfds)) {
            SOCKET c = accept(g_kiss_listen, NULL, NULL);
            if (c != INVALID_SOCKET) {
                DWORD timeout = 200;
                setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, (const char *)&timeout, sizeof(timeout));
                EnterCriticalSection(&g_kiss_lock);
                int added = 0;
                for (int i = 0; i < 8; i++) {
                    if (g_kiss_clients[i] == INVALID_SOCKET) {
                        g_kiss_clients[i] = c;
                        g_kiss_rxlen[i] = 0;
                        g_kiss_inframe[i] = 0;
                        g_kiss_esc[i] = 0;
                        added = 1;
                        break;
                    }
                }
                int count = 0;
                for (int i = 0; i < 8; i++) if (g_kiss_clients[i] != INVALID_SOCKET) count++;
                g_app.kiss_clients = count;
                LeaveCriticalSection(&g_kiss_lock);
                if (!added) closesocket(c);
            }
        }
        for (int i = 0; i < 8; i++) {
            SOCKET cs = INVALID_SOCKET;
            EnterCriticalSection(&g_kiss_lock);
            cs = g_kiss_clients[i];
            LeaveCriticalSection(&g_kiss_lock);
            if (cs == INVALID_SOCKET) continue;
            if (FD_ISSET(cs, &rfds)) {
                uint8_t tmp[256];
                int n = recv(cs, (char *)tmp, sizeof(tmp), 0);
                if (n <= 0) {
                    EnterCriticalSection(&g_kiss_lock);
                    closesocket(cs);
                    g_kiss_clients[i] = INVALID_SOCKET;
                    int count = 0;
                    for (int k = 0; k < 8; k++) if (g_kiss_clients[k] != INVALID_SOCKET) count++;
                    g_app.kiss_clients = count;
                    LeaveCriticalSection(&g_kiss_lock);
                    continue;
                }
                for (int k = 0; k < n; k++) {
                    uint8_t b = tmp[k];
                    if (b == 0xC0) {
                        if (g_kiss_inframe[i] && g_kiss_rxlen[i] > 0) {
                            kiss_handle_frame(cs, g_kiss_rxbuf[i], g_kiss_rxlen[i]);
                        }
                        g_kiss_rxlen[i] = 0;
                        g_kiss_inframe[i] = 1;
                        g_kiss_esc[i] = 0;
                    } else if (g_kiss_inframe[i]) {
                        if (b == 0xDB) {
                            g_kiss_esc[i] = 1;
                        } else {
                            if (g_kiss_esc[i]) {
                                if (b == 0xDC) b = 0xC0;
                                else if (b == 0xDD) b = 0xDB;
                                g_kiss_esc[i] = 0;
                            }
                            if (g_kiss_rxlen[i] < (int)sizeof(g_kiss_rxbuf[0])) g_kiss_rxbuf[i][g_kiss_rxlen[i]++] = b;
                        }
                    }
                }
            }
        }
    }
    return 0;
}

int kiss_start(int port) {
    if (g_kiss_thread) return 0;
    kiss_ensure_init();
    if (!g_kiss_wsa) {
        WSADATA wsa;
        WSAStartup(MAKEWORD(2, 2), &wsa);
        g_kiss_wsa = true;
    }
    int bound = -1;
    for (int tryp = port; tryp < port + 10; tryp++) {
        SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (s == INVALID_SOCKET) continue;
        int yes = 1;
        setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char *)&yes, sizeof(yes));
        struct sockaddr_in addr;
        memset(&addr, 0, sizeof(addr));
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = htons((u_short)tryp);
        if (bind(s, (struct sockaddr *)&addr, sizeof(addr)) == 0 && listen(s, 4) == 0) {
            g_kiss_listen = s;
            g_kiss_port_num = tryp;
            bound = tryp;
            break;
        }
        closesocket(s);
    }
    if (bound < 0) return -1;
    g_kiss_stop = 0;
    g_kiss_thread = CreateThread(NULL, 0, kiss_thread_proc, NULL, 0, NULL);
    return g_kiss_thread ? 0 : -1;
}

void kiss_stop(void) {
    if (!g_kiss_thread) return;
    kiss_ensure_init();
    g_kiss_stop = 1;
    if (g_kiss_listen != INVALID_SOCKET) {
        closesocket(g_kiss_listen);
        g_kiss_listen = INVALID_SOCKET;
    }
    WaitForSingleObject(g_kiss_thread, 2000);
    CloseHandle(g_kiss_thread);
    g_kiss_thread = NULL;
    EnterCriticalSection(&g_kiss_lock);
    for (int i = 0; i < 8; i++) {
        if (g_kiss_clients[i] != INVALID_SOCKET) {
            closesocket(g_kiss_clients[i]);
            g_kiss_clients[i] = INVALID_SOCKET;
        }
    }
    g_app.kiss_clients = 0;
    LeaveCriticalSection(&g_kiss_lock);
    if (g_kiss_wsa) { WSACleanup(); g_kiss_wsa = false; }
}

/* ---------------- TX modulation ---------------- */

static int ax25_modulate_full_frame(const uint8_t *full, int len, FloatBuf *out) {
    int max_bits = 32 * 8 + len * 10 + 64;
    uint8_t *bits = (uint8_t *)malloc((size_t)max_bits);
    if (!bits) return -1;
    int nb = 0;
    for (int f = 0; f < 24; f++) {
        for (int b = 0; b < 8; b++) bits[nb++] = (uint8_t)((0x7E >> b) & 1);
    }
    int ones = 0;
    for (int i = 0; i < len; i++) {
        uint8_t byte = full[i];
        for (int b = 0; b < 8; b++) {
            uint8_t bit = (uint8_t)((byte >> b) & 1);
            bits[nb++] = bit;
            if (bit) {
                ones++;
                if (ones == 5) {
                    bits[nb++] = 0;
                    ones = 0;
                }
            } else {
                ones = 0;
            }
        }
    }
    for (int f = 0; f < 4; f++) {
        for (int b = 0; b < 8; b++) bits[nb++] = (uint8_t)((0x7E >> b) & 1);
    }
    double bit_samples = (double)SR / (double)AX25_BAUD;
    double phase = 0.0, time_acc = 0.0;
    /* leading mark */
    int lead = (int)(0.02 * SR);
    for (int i = 0; i < lead; i++) {
        if (fbuf_push(out, (float)(0.78 * sin(phase))) != 0) { free(bits); return -1; }
        phase += 2.0 * M_PI * AX25_MARK_HZ / (double)SR;
    }
    int level = 1;
    for (int i = 0; i < nb; i++) {
        if (bits[i] == 0) level ^= 1;
        time_acc += bit_samples;
        int ns = (int)(time_acc + 0.5);
        time_acc -= ns;
        float f = level ? AX25_MARK_HZ : AX25_SPACE_HZ;
        double inc = 2.0 * M_PI * f / (double)SR;
        if (fbuf_reserve(out, out->len + ns) != 0) { free(bits); return -1; }
        for (int k = 0; k < ns; k++) {
            out->data[out->len++] = (float)(0.78 * sin(phase));
            phase += inc;
            if (phase > 2.0 * M_PI) phase -= 2.0 * M_PI;
        }
    }
    int tail = (int)(0.02 * SR);
    for (int i = 0; i < tail; i++) {
        if (fbuf_push(out, (float)(0.78 * sin(phase))) != 0) { free(bits); return -1; }
        phase += 2.0 * M_PI * AX25_MARK_HZ / (double)SR;
    }
    free(bits);
    return 0;
}

static int ax25_prepare_raw(const uint8_t *frame, int len, FloatBuf *out) {
    if (!frame || len < 14 || len > 400) return -1;
    uint8_t full[AX25_FRAME_MAX];
    memcpy(full, frame, (size_t)len);
    uint16_t fcs = ax25_fcs(full, len);
    full[len] = (uint8_t)(fcs & 0xFF);
    full[len + 1] = (uint8_t)(fcs >> 8);
    return ax25_modulate_full_frame(full, len + 2, out);
}

int ax25_prepare_tx(const char *src, int src_ssid, const char *dst, int dst_ssid,
                    const char *digis, const char *info, FloatBuf *out) {
    uint8_t frame[AX25_FRAME_MAX];
    int len = ax25_build_frame(src, src_ssid, dst, dst_ssid, digis, info, frame, sizeof(frame) - 2);
    if (len < 0) return -1;
    return ax25_modulate_full_frame(frame, len, out);
}

/* ---------------- RX demodulator ---------------- */

typedef struct {
    double phase_m, phase_s;
    float lpm_i, lpm_q, lps_i, lps_q, alpha;
    float bit_samples;
    float pll_phase;
    int prev_level;
    int prev_sample_level;
    int have_prev_sample;
    uint8_t raw[AX25_RAW_MAX];
    int raw_len;
    int ones;
    int capture;
    char cap[2048];
    int cap_len;
    int frames;
} Ax25Demod;

static Ax25Demod g_ax25;

static void ax25_process_raw(Ax25Demod *d) {
    uint8_t frame[AX25_FRAME_MAX];
    int nbytes = 0;
    uint8_t cur = 0;
    int bc = 0;
    for (int i = 0; i < d->raw_len; i++) {
        if (d->raw[i]) cur |= (uint8_t)(1u << bc);
        bc++;
        if (bc == 8) {
            if (nbytes < AX25_FRAME_MAX) frame[nbytes++] = cur;
            cur = 0;
            bc = 0;
        }
    }
    if (nbytes < 18) return;
    uint16_t calc = ax25_fcs(frame, nbytes - 2);
    uint16_t got = (uint16_t)(frame[nbytes - 2] | (frame[nbytes - 1] << 8));
    if (calc != got) return;
    char text[640];
    if (ax25_format_frame(frame, nbytes, text, sizeof(text)) != 0) return;
    d->frames++;
    if (d->capture) {
        if (d->cap_len + (int)strlen(text) + 2 < (int)sizeof(d->cap)) {
            strcat(d->cap, text);
            strcat(d->cap, "\n");
            d->cap_len = (int)strlen(d->cap);
        }
    } else {
        app_log_add(MODE_AX25, LOG_FRAME, text, 0, 0, 0, "AX25");
    }
    g_app.kiss_rx_frames++;
    kiss_send_frame(frame, nbytes - 2);
}

static void ax25_hdlc_bit(Ax25Demod *d, int bit) {
    if (bit) {
        d->ones++;
        if (d->raw_len < AX25_RAW_MAX) d->raw[d->raw_len++] = 1;
        if (d->ones > 6) {
            d->raw_len = 0;
            d->ones = 0;
        }
    } else {
        if (d->ones == 6) {
            if (d->raw_len >= 6) d->raw_len -= 6; else d->raw_len = 0;
            ax25_process_raw(d);
            d->raw_len = 0;
        } else if (d->ones == 5) {
            /* stuffed zero: discard */
        } else {
            if (d->raw_len < AX25_RAW_MAX) d->raw[d->raw_len++] = 0;
        }
        d->ones = 0;
    }
}

static void ax25_demod_init(Ax25Demod *d) {
    memset(d, 0, sizeof(*d));
    float cutoff = 600.0f;
    d->alpha = 1.0f - expf(-2.0f * (float)M_PI * cutoff / (float)SR);
    d->bit_samples = (float)SR / AX25_BAUD;
    d->pll_phase = 0.0f;
    d->prev_level = 1;
    d->prev_sample_level = 1;
}

static void ax25_process_sample(Ax25Demod *d, float x) {
    float cm = cosf((float)d->phase_m), sm = sinf((float)d->phase_m);
    float cs = cosf((float)d->phase_s), ss = sinf((float)d->phase_s);
    d->phase_m += 2.0 * M_PI * AX25_MARK_HZ / (double)SR;
    d->phase_s += 2.0 * M_PI * AX25_SPACE_HZ / (double)SR;
    if (d->phase_m > 2.0 * M_PI) d->phase_m -= 2.0 * M_PI;
    if (d->phase_s > 2.0 * M_PI) d->phase_s -= 2.0 * M_PI;
    float mi = x * cm, mq = -x * sm;
    float si = x * cs, sq = -x * ss;
    d->lpm_i += d->alpha * (mi - d->lpm_i);
    d->lpm_q += d->alpha * (mq - d->lpm_q);
    d->lps_i += d->alpha * (si - d->lps_i);
    d->lps_q += d->alpha * (sq - d->lps_q);
    float em = d->lpm_i * d->lpm_i + d->lpm_q * d->lpm_q;
    float es = d->lps_i * d->lps_i + d->lps_q * d->lps_q;
    int level = (em > es) ? 1 : 0;
    if (d->have_prev_sample && level != d->prev_sample_level) {
        float err = d->pll_phase - d->bit_samples * 0.5f;
        d->pll_phase -= err * 0.25f;
        while (d->pll_phase < 0.0f) d->pll_phase += d->bit_samples;
        while (d->pll_phase >= d->bit_samples) d->pll_phase -= d->bit_samples;
    }
    d->prev_sample_level = level;
    d->have_prev_sample = 1;
    d->pll_phase += 1.0f;
    if (d->pll_phase >= d->bit_samples) {
        d->pll_phase -= d->bit_samples;
        int bit = (level == d->prev_level) ? 1 : 0;
        d->prev_level = level;
        ax25_hdlc_bit(d, bit);
    }
}

static void ax25_feed_demod(Ax25Demod *d, const float *samples, int n) {
    for (int i = 0; i < n; i++) ax25_process_sample(d, samples[i]);
}

void ax25_reset(void) {
    ax25_demod_init(&g_ax25);
}

void ax25_feed(const float *samples, int n) {
    ax25_feed_demod(&g_ax25, samples, n);
}

int ax25_selftest(void) {
    const char *src = g_app.callsign[0] ? g_app.callsign : "MM3NR";
    const char *info = ">SignalDeck AX.25 loopback test";
    FloatBuf b;
    fbuf_init(&b);
    if (ax25_prepare_tx(src, 9, "APRS", 0, "WIDE1-1", info, &b) != 0) {
        app_log_add(MODE_AX25, LOG_ERROR, "AX.25 self-test could not generate signal", 0, 0, 0, "");
        fbuf_free(&b);
        return -1;
    }
    for (int i = 0; i < b.len; i++) b.data[i] += 0.01f * sd_gauss();
    Ax25Demod d;
    ax25_demod_init(&d);
    d.capture = 1;
    ax25_feed_demod(&d, b.data, b.len);
    fbuf_free(&b);
    if (d.cap_len > 0) {
        char *nl = strchr(d.cap, '\n');
        if (nl) *nl = '\0';
        app_log_add(MODE_AX25, LOG_FRAME, d.cap, 0, 0, 0, "AX25");
    }
    char expect[128];
    snprintf(expect, sizeof(expect), "%s-9>APRS,WIDE1-1:%s", src, info);
    if (strstr(d.cap, expect)) {
        app_log_add(MODE_AX25, LOG_INFO, "AX.25 1200 AFSK loopback self-test passed", 0, 0, 0, "");
        return 0;
    }
    char err[512];
    snprintf(err, sizeof(err), "AX.25 loopback self-test failed: decoded \"%s\"", d.cap);
    app_log_add(MODE_AX25, LOG_ERROR, err, 0, 0, 0, "");
    return -1;
}

/* ---------------- KISS transmit ---------------- */

static void ax25_kiss_tx(const uint8_t *frame, int len) {
    if (len < 14 || len > 400) return;
    if (g_app.mode != MODE_AX25) app_set_mode(MODE_AX25);
    char err[160];
    if (app_tx_allowed(err, sizeof(err)) != 0) {
        app_log_add(MODE_AX25, LOG_ERROR, err, 0, 0, 0, "KISS");
        return;
    }
    FloatBuf b;
    fbuf_init(&b);
    if (ax25_prepare_raw(frame, len, &b) == 0) {
        char text[640];
        uint8_t full[AX25_FRAME_MAX];
        memcpy(full, frame, (size_t)len);
        uint16_t fcs = ax25_fcs(full, len);
        full[len] = (uint8_t)(fcs & 0xFF);
        full[len + 1] = (uint8_t)(fcs >> 8);
        if (ax25_format_frame(full, len + 2, text, sizeof(text)) == 0) {
            app_log_add(MODE_AX25, LOG_TX, text, 0, 0, 0, "KISS");
        }
        app_tx_enqueue(b.data, b.len);
        g_app.kiss_tx_frames++;
    }
    fbuf_free(&b);
}
