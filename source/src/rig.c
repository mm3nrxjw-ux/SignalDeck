#include "app.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <setupapi.h>
#include <hidsdi.h>
#include <stdarg.h>

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "hid.lib")

#define RIG_PTT_NONE 0
#define RIG_PTT_RIGCTLD 1
#define RIG_PTT_SERIAL_DTR 2
#define RIG_PTT_SERIAL_RTS 3
#define RIG_PTT_CM108 4

typedef struct {
    int enabled;
    char host[64];
    int port;
    int split;
    double split_offset_khz;
    int ptt_mode;
    char ptt_port[32];
    int ptt_invert;
    int ptt_tail_ms;

    int connected;
    int ptt;
    int hw_ready;
    double freq_hz;
    double tx_freq_hz;
    char mode[16];
    double power;
    double swr;
    double alc;
    int has_power;
    int has_swr;
    int has_alc;
    char rig_name[64];
    char error[160];

    int pending_freq;
    int pending_mode;
    int pending_split;
    double want_freq_mhz;
    ModeId want_mode;
    int want_split;
    double want_split_offset_khz;
    int reopen;
    int swr_warned;
} RigState;

static RigState R;
static CRITICAL_SECTION g_rig_lock;
static HANDLE g_rig_thread = NULL;
static HANDLE g_rig_stop = NULL;
static int g_rig_inited = 0;
static int g_rig_wsa = 0;

static uint64_t now_ms(void) { return (uint64_t)GetTickCount64(); }

static int ptt_mode_from_string(const char *s) {
    if (!s) return RIG_PTT_RIGCTLD;
    if (_stricmp(s, "none") == 0) return RIG_PTT_NONE;
    if (_stricmp(s, "rigctld") == 0 || _stricmp(s, "cat") == 0) return RIG_PTT_RIGCTLD;
    if (_stricmp(s, "serial_dtr") == 0 || _stricmp(s, "dtr") == 0) return RIG_PTT_SERIAL_DTR;
    if (_stricmp(s, "serial_rts") == 0 || _stricmp(s, "rts") == 0) return RIG_PTT_SERIAL_RTS;
    if (_stricmp(s, "cm108") == 0 || _stricmp(s, "hid") == 0) return RIG_PTT_CM108;
    return RIG_PTT_RIGCTLD;
}

const char *rig_ptt_mode_name(int mode) {
    switch (mode) {
        case RIG_PTT_NONE: return "none";
        case RIG_PTT_RIGCTLD: return "rigctld";
        case RIG_PTT_SERIAL_DTR: return "serial_dtr";
        case RIG_PTT_SERIAL_RTS: return "serial_rts";
        case RIG_PTT_CM108: return "cm108";
        default: return "none";
    }
}

static void set_error(const char *fmt, ...) {
    char buf[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    EnterCriticalSection(&g_rig_lock);
    snprintf(R.error, sizeof(R.error), "%s", buf);
    LeaveCriticalSection(&g_rig_lock);
}

static void clear_error(void) {
    EnterCriticalSection(&g_rig_lock);
    R.error[0] = '\0';
    LeaveCriticalSection(&g_rig_lock);
}

/* ---------------- rigctld TCP ---------------- */

static SOCKET rig_tcp_connect(const char *host, int port, int timeout_ms) {
    struct addrinfo hints;
    struct addrinfo *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    char portstr[16];
    snprintf(portstr, sizeof(portstr), "%d", port);
    if (getaddrinfo(host && host[0] ? host : "127.0.0.1", portstr, &hints, &res) != 0 || !res) return INVALID_SOCKET;
    SOCKET s = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (s == INVALID_SOCKET) { freeaddrinfo(res); return INVALID_SOCKET; }
    u_long nb = 1;
    ioctlsocket(s, FIONBIO, &nb);
    int rc = connect(s, res->ai_addr, (int)res->ai_addrlen);
    if (rc == SOCKET_ERROR) {
        int e = WSAGetLastError();
        if (e != WSAEWOULDBLOCK && e != WSAEINPROGRESS) {
            closesocket(s); freeaddrinfo(res); return INVALID_SOCKET;
        }
        fd_set wfds, efds;
        FD_ZERO(&wfds); FD_ZERO(&efds);
        FD_SET(s, &wfds); FD_SET(s, &efds);
        struct timeval tv;
        tv.tv_sec = timeout_ms / 1000;
        tv.tv_usec = (timeout_ms % 1000) * 1000;
        int sel = select((int)(s + 1), NULL, &wfds, &efds, &tv);
        if (sel <= 0 || FD_ISSET(s, &efds)) { closesocket(s); freeaddrinfo(res); return INVALID_SOCKET; }
        int soerr = 0, slen = sizeof(soerr);
        getsockopt(s, SOL_SOCKET, SO_ERROR, (char *)&soerr, &slen);
        if (soerr != 0) { closesocket(s); freeaddrinfo(res); return INVALID_SOCKET; }
    }
    freeaddrinfo(res);
    nb = 0;
    ioctlsocket(s, FIONBIO, &nb);
    DWORD tv = 350;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&tv, sizeof(tv));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&tv, sizeof(tv));
    return s;
}

static int rig_read_line(SOCKET s, char *buf, int sz) {
    int n = 0;
    if (sz <= 0) return -1;
    buf[0] = '\0';
    while (n < sz - 1) {
        char c;
        int r = recv(s, &c, 1, 0);
        if (r <= 0) return -1;
        if (c == '\r') continue;
        if (c == '\n') { buf[n] = '\0'; return n; }
        buf[n++] = c;
    }
    buf[n] = '\0';
    return n;
}

static int rig_cmd(SOCKET s, const char *cmd, char *resp, int resp_sz) {
    if (!s || s == INVALID_SOCKET) return -1;
    char line[512];
    int len = snprintf(line, sizeof(line), "%s\n", cmd);
    int sent = 0;
    while (sent < len) {
        int n = send(s, line + sent, len - sent, 0);
        if (n <= 0) return -1;
        sent += n;
    }
    if (resp && resp_sz > 0) {
        if (rig_read_line(s, resp, resp_sz) < 0) return -1;
        return 0;
    }
    char tmp[128];
    return rig_read_line(s, tmp, sizeof(tmp)) < 0 ? -1 : 0;
}

static int rig_rprt_ok(const char *resp) {
    if (!resp) return 0;
    if (strncmp(resp, "RPRT", 4) == 0) {
        int v = atoi(resp + 4);
        return v == 0;
    }
    return 1;
}

static void rig_close_socket(SOCKET *ps, int send_ptt_off) {
    if (!ps || *ps == INVALID_SOCKET) return;
    if (send_ptt_off) {
        char resp[128];
        if (rig_cmd(*ps, "\\set_ptt 0", resp, sizeof(resp)) != 0) { /* ignore */ }
    }
    closesocket(*ps);
    *ps = INVALID_SOCKET;
}

static const char *rig_mode_for(ModeId mode, double dial_mhz, int *passband) {
    int vhf = dial_mhz >= 50.0;
    if ((mode == MODE_AX25 || mode == MODE_SSTV) && vhf) {
        *passband = 12000;
        return "FM";
    }
    *passband = 2400;
    return "USB";
}

static int rig_apply_pending(SOCKET s, double freq_mhz, ModeId mode, int split, double offset_khz, double *out_tx_hz) {
    int passband = 2400;
    const char *ms = rig_mode_for(mode, freq_mhz, &passband);
    long long rx_hz = (long long)llround(freq_mhz * 1000000.0);
    long long tx_hz = rx_hz + (long long)llround(offset_khz * 1000.0);
    char cmd[160], resp[160];
    snprintf(cmd, sizeof(cmd), "\\set_freq %lld", rx_hz);
    if (rig_cmd(s, cmd, resp, sizeof(resp)) != 0) return -1;
    if (!rig_rprt_ok(resp)) set_error("rigctld rejected set_freq: %s", resp);
    snprintf(cmd, sizeof(cmd), "\\set_mode %s %d", ms, passband);
    if (rig_cmd(s, cmd, resp, sizeof(resp)) != 0) return -1;
    if (!rig_rprt_ok(resp)) set_error("rigctld rejected set_mode: %s", resp);
    if (split) {
        snprintf(cmd, sizeof(cmd), "\\set_split_freq %lld", tx_hz);
        if (rig_cmd(s, cmd, resp, sizeof(resp)) != 0) return -1;
        snprintf(cmd, sizeof(cmd), "\\set_split_mode %s %d", ms, passband);
        if (rig_cmd(s, cmd, resp, sizeof(resp)) != 0) return -1;
        if (rig_cmd(s, "\\set_split_vfo 1 TX", resp, sizeof(resp)) != 0) return -1;
        *out_tx_hz = (double)tx_hz;
    } else {
        if (rig_cmd(s, "\\set_split_vfo 0 VFOA", resp, sizeof(resp)) != 0) return -1;
        *out_tx_hz = (double)rx_hz;
    }
    EnterCriticalSection(&g_rig_lock);
    R.freq_hz = (double)rx_hz;
    R.tx_freq_hz = *out_tx_hz;
    snprintf(R.mode, sizeof(R.mode), "%s", ms);
    LeaveCriticalSection(&g_rig_lock);
    return 0;
}

static int rig_poll(SOCKET s) {
    char resp[160], line2[128];
    if (rig_cmd(s, "\\get_freq", resp, sizeof(resp)) != 0) return -1;
    if (strncmp(resp, "RPRT", 4) != 0) {
        double f = atof(resp);
        if (f > 0) { EnterCriticalSection(&g_rig_lock); R.freq_hz = f; LeaveCriticalSection(&g_rig_lock); }
    }
    if (rig_cmd(s, "\\get_mode", resp, sizeof(resp)) != 0) return -1;
    if (strncmp(resp, "RPRT", 4) != 0) {
        EnterCriticalSection(&g_rig_lock);
        snprintf(R.mode, sizeof(R.mode), "%.15s", resp);
        LeaveCriticalSection(&g_rig_lock);
        if (rig_read_line(s, line2, sizeof(line2)) < 0) return -1;
    }
    if (rig_cmd(s, "\\get_ptt", resp, sizeof(resp)) != 0) return -1;
    if (strncmp(resp, "RPRT", 4) != 0) {
        EnterCriticalSection(&g_rig_lock);
        R.ptt = atoi(resp) ? 1 : 0;
        LeaveCriticalSection(&g_rig_lock);
    }
    const char *levels[3] = { "RFPOWER", "SWR", "ALC" };
    for (int i = 0; i < 3; i++) {
        char cmd[64];
        snprintf(cmd, sizeof(cmd), "\\get_level %s", levels[i]);
        if (rig_cmd(s, cmd, resp, sizeof(resp)) != 0) return -1;
        int ok = rig_rprt_ok(resp) && strncmp(resp, "RPRT", 4) != 0;
        double v = ok ? atof(resp) : 0.0;
        EnterCriticalSection(&g_rig_lock);
        if (i == 0) { R.has_power = ok; R.power = v; }
        else if (i == 1) { R.has_swr = ok; R.swr = v; }
        else { R.has_alc = ok; R.alc = v; }
        LeaveCriticalSection(&g_rig_lock);
    }
    return 0;
}

/* ---------------- PTT hardware ---------------- */

static HANDLE rig_open_serial(const char *port, char *err, int err_sz) {
    char name[64];
    if (!port || !port[0]) { snprintf(err, err_sz, "No serial port configured"); return INVALID_HANDLE_VALUE; }
    if (_strnicmp(port, "\\\\.\\", 4) == 0) snprintf(name, sizeof(name), "%s", port);
    else snprintf(name, sizeof(name), "\\\\.\\%s", port);
    HANDLE h = CreateFileA(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        snprintf(err, err_sz, "Cannot open %s (error %lu)", port, (unsigned long)GetLastError());
        return INVALID_HANDLE_VALUE;
    }
    DCB dcb;
    memset(&dcb, 0, sizeof(dcb));
    dcb.DCBlength = sizeof(dcb);
    if (!GetCommState(h, &dcb)) {
        snprintf(err, err_sz, "GetCommState failed on %s", port);
        CloseHandle(h);
        return INVALID_HANDLE_VALUE;
    }
    dcb.BaudRate = 9600;
    dcb.ByteSize = 8;
    dcb.Parity = NOPARITY;
    dcb.StopBits = ONESTOPBIT;
    dcb.fBinary = TRUE;
    dcb.fDtrControl = DTR_CONTROL_DISABLE;
    dcb.fRtsControl = RTS_CONTROL_DISABLE;
    dcb.fOutxCtsFlow = FALSE;
    dcb.fOutxDsrFlow = FALSE;
    dcb.fOutX = FALSE;
    dcb.fInX = FALSE;
    if (!SetCommState(h, &dcb)) {
        snprintf(err, err_sz, "SetCommState failed on %s", port);
        CloseHandle(h);
        return INVALID_HANDLE_VALUE;
    }
    return h;
}

static void rig_serial_ptt(HANDLE h, int mode, int invert, int on) {
    if (h == INVALID_HANDLE_VALUE) return;
    int assert = on ? !invert : invert;
    if (mode == RIG_PTT_SERIAL_DTR) EscapeCommFunction(h, assert ? SETDTR : CLRDTR);
    else if (mode == RIG_PTT_SERIAL_RTS) EscapeCommFunction(h, assert ? SETRTS : CLRRTS);
}

static HANDLE rig_open_cm108(char *err, int err_sz) {
    GUID guid;
    HidD_GetHidGuid(&guid);
    HDEVINFO set = SetupDiGetClassDevsA(&guid, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) { snprintf(err, err_sz, "HID enumeration failed"); return INVALID_HANDLE_VALUE; }
    HANDLE found = INVALID_HANDLE_VALUE;
    for (DWORD i = 0; i < 32 && found == INVALID_HANDLE_VALUE; i++) {
        SP_DEVICE_INTERFACE_DATA ifd;
        memset(&ifd, 0, sizeof(ifd));
        ifd.cbSize = sizeof(ifd);
        if (!SetupDiEnumDeviceInterfaces(set, NULL, &guid, i, &ifd)) break;
        DWORD need = 0;
        SetupDiGetDeviceInterfaceDetailA(set, &ifd, NULL, 0, &need, NULL);
        if (need == 0) continue;
        SP_DEVICE_INTERFACE_DETAIL_DATA_A *det = (SP_DEVICE_INTERFACE_DETAIL_DATA_A *)malloc(need + 8);
        if (!det) continue;
        memset(det, 0, need + 8);
        det->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_A);
        if (SetupDiGetDeviceInterfaceDetailA(set, &ifd, det, need, &need, NULL)) {
            HANDLE h = CreateFileA(det->DevicePath, GENERIC_READ | GENERIC_WRITE,
                                   FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
            if (h != INVALID_HANDLE_VALUE) {
                HIDD_ATTRIBUTES attr;
                memset(&attr, 0, sizeof(attr));
                attr.Size = sizeof(attr);
                if (HidD_GetAttributes(h, &attr)) {
                    int match = 0;
                    if (attr.VendorID == 0x0D8C && attr.ProductID >= 0x0008 && attr.ProductID <= 0x000F) match = 1;
                    if (attr.VendorID == 0x0D8C && attr.ProductID == 0x013C) match = 1;
                    if (attr.VendorID == 0x0C76 && (attr.ProductID == 0x1605 || attr.ProductID == 0x1607 || attr.ProductID == 0x160B)) match = 1;
                    if (match) found = h;
                    else CloseHandle(h);
                } else {
                    CloseHandle(h);
                }
            }
        }
        free(det);
    }
    SetupDiDestroyDeviceInfoList(set);
    if (found == INVALID_HANDLE_VALUE) snprintf(err, err_sz, "CM108 HID device not found");
    return found;
}

static int rig_cm108_ptt(HANDLE h, int invert, int on) {
    if (h == INVALID_HANDLE_VALUE) return -1;
    unsigned char rep[5];
    memset(rep, 0, sizeof(rep));
    int bit = on ? !invert : invert;
    rep[2] = (unsigned char)(bit ? 0x04 : 0x00);
    rep[3] = 0x04;
    rep[4] = 0x00;
    if (HidD_SetOutputReport(h, rep, sizeof(rep))) return 0;
    if (HidD_SetFeature(h, rep, sizeof(rep))) return 0;
    return -1;
}

/* ---------------- thread ---------------- */

static void rig_trip(const char *why) {
    app_tx_clear();
    if (g_app.freedv_ptt) freedv_ptt_set(false, g_app.freedv_mode_id);
    g_app.tx_tripped = 1;
    g_app.tx_armed = 0;
    char msg[256];
    snprintf(msg, sizeof(msg), "TX watchdog tripped: %s", why);
    app_log_add(g_app.mode, LOG_ERROR, msg, 0, 0, 0, "");
    app_set_status("%s", msg);
}

static DWORD WINAPI rig_thread_proc(LPVOID arg) {
    (void)arg;
    SOCKET sock = INVALID_SOCKET;
    HANDLE serial = INVALID_HANDLE_VALUE;
    HANDLE hid = INVALID_HANDLE_VALUE;
    char conn_host[64] = "";
    int conn_port = 0;
    uint64_t next_retry = 0;
    uint64_t last_poll = 0;
    uint64_t tail_until = 0;
    uint64_t wd_ms = 0;
    uint64_t input_lost_ms = 0;
    int last_ptt = 0;
    int last_hw_mode = -1;
    int last_hw_invert = 0;
    int ptt_mode = RIG_PTT_NONE;
    int ptt_invert = 0;

    for (;;) {
        if (WaitForSingleObject(g_rig_stop, 50) != WAIT_TIMEOUT) break;

        int enabled, split, ptt_tail_ms, port;
        char host[64], ptt_port[32];
        int pending_freq, pending_mode, pending_split, reopen;
        double want_freq, want_offset;
        ModeId want_mode;
        EnterCriticalSection(&g_rig_lock);
        enabled = R.enabled;
        snprintf(host, sizeof(host), "%s", R.host);
        port = R.port;
        split = R.split;
        want_offset = R.want_split_offset_khz;
        ptt_mode = R.ptt_mode;
        snprintf(ptt_port, sizeof(ptt_port), "%s", R.ptt_port);
        ptt_invert = R.ptt_invert;
        ptt_tail_ms = R.ptt_tail_ms;
        pending_freq = R.pending_freq;
        pending_mode = R.pending_mode;
        pending_split = R.pending_split;
        want_freq = R.want_freq_mhz;
        want_mode = R.want_mode;
        reopen = R.reopen;
        R.reopen = 0;
        LeaveCriticalSection(&g_rig_lock);

        if (reopen) {
            if (last_ptt) {
                if (ptt_mode == RIG_PTT_SERIAL_DTR || ptt_mode == RIG_PTT_SERIAL_RTS) rig_serial_ptt(serial, last_hw_mode, last_hw_invert, 0);
                if (ptt_mode == RIG_PTT_CM108) rig_cm108_ptt(hid, last_hw_invert, 0);
            }
            if (serial != INVALID_HANDLE_VALUE) { CloseHandle(serial); serial = INVALID_HANDLE_VALUE; }
            if (hid != INVALID_HANDLE_VALUE) { CloseHandle(hid); hid = INVALID_HANDLE_VALUE; }
            char err[160] = "";
            int ready = 0;
            if (ptt_mode == RIG_PTT_SERIAL_DTR || ptt_mode == RIG_PTT_SERIAL_RTS) {
                serial = rig_open_serial(ptt_port, err, sizeof(err));
                if (serial != INVALID_HANDLE_VALUE) {
                    rig_serial_ptt(serial, ptt_mode, ptt_invert, 0);
                    ready = 1;
                }
            } else if (ptt_mode == RIG_PTT_CM108) {
                hid = rig_open_cm108(err, sizeof(err));
                if (hid != INVALID_HANDLE_VALUE) {
                    rig_cm108_ptt(hid, ptt_invert, 0);
                    ready = 1;
                }
            } else if (ptt_mode == RIG_PTT_NONE) {
                ready = 1;
            }
            EnterCriticalSection(&g_rig_lock);
            R.hw_ready = ready;
            if (!ready && err[0]) snprintf(R.error, sizeof(R.error), "%s", err);
            else if (ready && R.error[0] && !strstr(R.error, "rigctld")) R.error[0] = '\0';
            LeaveCriticalSection(&g_rig_lock);
            last_hw_mode = ptt_mode;
            last_hw_invert = ptt_invert;
            if (last_ptt) {
                if (ptt_mode == RIG_PTT_SERIAL_DTR || ptt_mode == RIG_PTT_SERIAL_RTS) rig_serial_ptt(serial, ptt_mode, ptt_invert, 1);
                if (ptt_mode == RIG_PTT_CM108) rig_cm108_ptt(hid, ptt_invert, 1);
            }
        }

        uint64_t now = now_ms();

        /* rigctld connection management */
        if (!enabled) {
            if (sock != INVALID_SOCKET) {
                rig_close_socket(&sock, last_ptt);
                EnterCriticalSection(&g_rig_lock);
                R.connected = 0;
                R.has_power = R.has_swr = R.has_alc = 0;
                R.ptt = 0;
                LeaveCriticalSection(&g_rig_lock);
                last_ptt = 0;
            }
        } else {
            if (sock != INVALID_SOCKET && (strcmp(conn_host, host) != 0 || conn_port != port)) {
                rig_close_socket(&sock, last_ptt);
                EnterCriticalSection(&g_rig_lock);
                R.connected = 0;
                R.ptt = 0;
                LeaveCriticalSection(&g_rig_lock);
                last_ptt = 0;
            }
            if (sock == INVALID_SOCKET && now >= next_retry) {
                SOCKET s = rig_tcp_connect(host, port, 400);
                if (s != INVALID_SOCKET) {
                    sock = s;
                    snprintf(conn_host, sizeof(conn_host), "%s", host);
                    conn_port = port;
                    EnterCriticalSection(&g_rig_lock);
                    R.connected = 1;
                    snprintf(R.rig_name, sizeof(R.rig_name), "%s:%d", host, port);
                    R.error[0] = '\0';
                    R.pending_freq = 1;
                    R.pending_mode = 1;
                    R.pending_split = 1;
                    pending_freq = pending_mode = pending_split = 1;
                    LeaveCriticalSection(&g_rig_lock);
                    clear_error();
                    last_poll = 0;
                } else {
                    EnterCriticalSection(&g_rig_lock);
                    R.connected = 0;
                    if (R.error[0] == '\0' || strstr(R.error, "rigctld")) snprintf(R.error, sizeof(R.error), "rigctld unreachable at %s:%d", host, port);
                    LeaveCriticalSection(&g_rig_lock);
                    next_retry = now + 1500;
                }
            }
            if (sock != INVALID_SOCKET) {
                if (pending_freq || pending_mode || pending_split) {
                    double txhz = 0;
                    if (rig_apply_pending(sock, want_freq, want_mode, split, want_offset, &txhz) != 0) {
                        rig_close_socket(&sock, 0);
                        EnterCriticalSection(&g_rig_lock);
                        R.connected = 0;
                        R.ptt = 0;
                        snprintf(R.error, sizeof(R.error), "rigctld connection lost");
                        LeaveCriticalSection(&g_rig_lock);
                        next_retry = now + 1500;
                        last_ptt = 0;
                    } else {
                        EnterCriticalSection(&g_rig_lock);
                        R.pending_freq = 0;
                        R.pending_mode = 0;
                        R.pending_split = 0;
                        LeaveCriticalSection(&g_rig_lock);
                    }
                }
                if (sock != INVALID_SOCKET && (last_poll == 0 || now - last_poll >= 500)) {
                    last_poll = now;
                    if (rig_poll(sock) != 0) {
                        rig_close_socket(&sock, 0);
                        EnterCriticalSection(&g_rig_lock);
                        R.connected = 0;
                        R.ptt = 0;
                        snprintf(R.error, sizeof(R.error), "rigctld connection lost");
                        LeaveCriticalSection(&g_rig_lock);
                        next_retry = now + 1500;
                        last_ptt = 0;
                    }
                }
            }
        }

        /* watchdog */
        int tx_len = 0, in_dev = -2, hw_in = 0;
        EnterCriticalSection(&g_app.audio.lock);
        tx_len = g_app.audio.tx_len;
        in_dev = g_app.audio.in_dev;
        hw_in = g_app.audio.hw_in_open ? 1 : 0;
        LeaveCriticalSection(&g_app.audio.lock);
        ModeId cur_mode = g_app.mode;
        int pre_delay = 0;
        if (cur_mode == MODE_FT8) pre_delay = tx_len > (int)(15.25 * SR);
        else if (cur_mode == MODE_FT4) pre_delay = tx_len > (int)(7.75 * SR);
        else if (cur_mode == MODE_WSPR) pre_delay = tx_len > (int)(120.25 * SR);
        int actual_tx = ((tx_len > 0) && !pre_delay) || g_app.freedv_ptt;
        if (actual_tx && !g_app.tx_tripped) wd_ms += 50;
        else wd_ms = 0;
        if (g_app.tx_watchdog_s > 0 && wd_ms > (uint64_t)g_app.tx_watchdog_s * 1000ULL && !g_app.tx_tripped) {
            rig_trip("transmission exceeded the configured limit");
            wd_ms = 0;
            actual_tx = 0;
        }
        if (actual_tx && in_dev != -2 && in_dev >= -1 && !hw_in) input_lost_ms += 50;
        else input_lost_ms = 0;
        if (input_lost_ms > 1500 && !g_app.tx_tripped) {
            rig_trip("audio input device is unavailable");
            input_lost_ms = 0;
            actual_tx = 0;
        }

        /* PTT state machine */
        int want_ptt = actual_tx && !g_app.tx_tripped;
        if (want_ptt) tail_until = now + (uint64_t)(ptt_tail_ms < 0 ? 0 : ptt_tail_ms);
        int ptt_on = want_ptt || (now < tail_until);
        if (g_app.tx_tripped) ptt_on = 0;
        if (ptt_on != last_ptt) {
            int applied = 0;
            if (ptt_mode == RIG_PTT_RIGCTLD) {
                if (sock != INVALID_SOCKET) {
                    char cmd[32], resp[128];
                    snprintf(cmd, sizeof(cmd), "\\set_ptt %d", ptt_on ? 1 : 0);
                    if (rig_cmd(sock, cmd, resp, sizeof(resp)) != 0) {
                        rig_close_socket(&sock, 0);
                        EnterCriticalSection(&g_rig_lock);
                        R.connected = 0;
                        R.ptt = 0;
                        snprintf(R.error, sizeof(R.error), "rigctld connection lost");
                        LeaveCriticalSection(&g_rig_lock);
                        next_retry = now + 1500;
                    } else if (!rig_rprt_ok(resp)) {
                        set_error("rigctld rejected PTT: %s", resp);
                        if (ptt_on) {
                            app_tx_clear();
                            if (g_app.freedv_ptt) freedv_ptt_set(false, g_app.freedv_mode_id);
                            app_log_add(g_app.mode, LOG_ERROR, "rigctld rejected PTT - transmission cancelled", 0, 0, 0, "");
                        }
                    } else {
                        applied = 1;
                    }
                }
            } else if (ptt_mode == RIG_PTT_SERIAL_DTR || ptt_mode == RIG_PTT_SERIAL_RTS) {
                if (serial != INVALID_HANDLE_VALUE) {
                    rig_serial_ptt(serial, ptt_mode, ptt_invert, ptt_on);
                    applied = 1;
                }
            } else if (ptt_mode == RIG_PTT_CM108) {
                if (hid != INVALID_HANDLE_VALUE) {
                    if (rig_cm108_ptt(hid, ptt_invert, ptt_on) == 0) applied = 1;
                    else set_error("CM108 HID PTT write failed");
                }
            } else {
                applied = 0;
            }
            last_ptt = applied ? ptt_on : 0;
            EnterCriticalSection(&g_rig_lock);
            R.ptt = last_ptt;
            LeaveCriticalSection(&g_rig_lock);
        }

        /* SWR warning */
        int swr_warn = 0;
        double swr_val = 0.0;
        EnterCriticalSection(&g_rig_lock);
        if (R.has_swr && R.swr > 3.0 && last_ptt && !R.swr_warned) {
            R.swr_warned = 1;
            swr_warn = 1;
            swr_val = R.swr;
        } else if (!last_ptt) {
            R.swr_warned = 0;
        }
        LeaveCriticalSection(&g_rig_lock);
        if (swr_warn) {
            char msg[128];
            snprintf(msg, sizeof(msg), "High SWR %.1f:1 while transmitting", swr_val);
            app_log_add(g_app.mode, LOG_ERROR, msg, 0, 0, 0, "");
            app_set_status("%s", msg);
        }
    }

    /* shutdown: release PTT and close everything */
    if (last_ptt) {
        if (ptt_mode == RIG_PTT_RIGCTLD && sock != INVALID_SOCKET) {
            char resp[128];
            rig_cmd(sock, "\\set_ptt 0", resp, sizeof(resp));
        } else if (ptt_mode == RIG_PTT_SERIAL_DTR || ptt_mode == RIG_PTT_SERIAL_RTS) {
            rig_serial_ptt(serial, ptt_mode, ptt_invert, 0);
        } else if (ptt_mode == RIG_PTT_CM108) {
            rig_cm108_ptt(hid, ptt_invert, 0);
        }
    }
    if (sock != INVALID_SOCKET) closesocket(sock);
    if (serial != INVALID_HANDLE_VALUE) CloseHandle(serial);
    if (hid != INVALID_HANDLE_VALUE) CloseHandle(hid);
    EnterCriticalSection(&g_rig_lock);
    R.connected = 0;
    R.ptt = 0;
    LeaveCriticalSection(&g_rig_lock);
    return 0;
}

/* ---------------- public API ---------------- */

void rig_init(void) {
    if (g_rig_inited) return;
    InitializeCriticalSection(&g_rig_lock);
    memset(&R, 0, sizeof(R));
    R.enabled = 0;
    strcpy(R.host, "127.0.0.1");
    R.port = 4532;
    R.split = 0;
    R.split_offset_khz = 0.0;
    R.ptt_mode = RIG_PTT_RIGCTLD;
    strcpy(R.ptt_port, "COM3");
    R.ptt_invert = 0;
    R.ptt_tail_ms = 150;
    R.want_freq_mhz = 14.074;
    R.want_mode = MODE_FT8;
    R.want_split = 0;
    R.want_split_offset_khz = 0.0;
    R.hw_ready = 0;
    R.reopen = 1;
    R.pending_freq = 1;
    R.pending_mode = 1;
    R.pending_split = 1;
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) == 0) g_rig_wsa = 1;
    g_rig_stop = CreateEventA(NULL, TRUE, FALSE, NULL);
    g_rig_inited = 1;
    g_rig_thread = CreateThread(NULL, 0, rig_thread_proc, NULL, 0, NULL);
}

void rig_stop(void) {
    if (!g_rig_inited) return;
    if (g_rig_stop) SetEvent(g_rig_stop);
    if (g_rig_thread) {
        WaitForSingleObject(g_rig_thread, 4000);
        CloseHandle(g_rig_thread);
        g_rig_thread = NULL;
    }
    if (g_rig_stop) { CloseHandle(g_rig_stop); g_rig_stop = NULL; }
    if (g_rig_wsa) { WSACleanup(); g_rig_wsa = 0; }
    g_rig_inited = 0;
}

void rig_configure(const char *host, int port, int enabled, int split, double split_offset_khz,
                   const char *ptt_mode, const char *ptt_port, int ptt_invert, int ptt_tail_ms) {
    if (!g_rig_inited) return;
    EnterCriticalSection(&g_rig_lock);
    R.enabled = enabled ? 1 : 0;
    if (host && host[0]) snprintf(R.host, sizeof(R.host), "%.63s", host);
    if (port > 0 && port < 65536) R.port = port;
    R.split = split ? 1 : 0;
    if (split_offset_khz > -1000.0 && split_offset_khz < 1000.0) R.split_offset_khz = split_offset_khz;
    R.want_split = R.split;
    R.want_split_offset_khz = R.split_offset_khz;
    int new_mode = ptt_mode_from_string(ptt_mode);
    int new_invert = ptt_invert ? 1 : 0;
    char new_port[32];
    snprintf(new_port, sizeof(new_port), "%s", (ptt_port && ptt_port[0]) ? ptt_port : R.ptt_port);
    if (new_mode != R.ptt_mode || new_invert != R.ptt_invert || strcmp(new_port, R.ptt_port) != 0) {
        R.ptt_mode = new_mode;
        R.ptt_invert = new_invert;
        snprintf(R.ptt_port, sizeof(R.ptt_port), "%.31s", new_port);
        R.reopen = 1;
    }
    if (ptt_tail_ms < 0) ptt_tail_ms = 0;
    if (ptt_tail_ms > 5000) ptt_tail_ms = 5000;
    R.ptt_tail_ms = ptt_tail_ms;
    R.pending_freq = 1;
    R.pending_mode = 1;
    R.pending_split = 1;
    LeaveCriticalSection(&g_rig_lock);
}

void rig_sync_frequency(double dial_mhz) {
    if (!g_rig_inited || dial_mhz <= 0.0) return;
    EnterCriticalSection(&g_rig_lock);
    R.want_freq_mhz = dial_mhz;
    R.pending_freq = 1;
    R.pending_split = 1;
    LeaveCriticalSection(&g_rig_lock);
}

void rig_sync_mode(ModeId mode) {
    if (!g_rig_inited) return;
    EnterCriticalSection(&g_rig_lock);
    R.want_mode = mode;
    R.pending_mode = 1;
    R.pending_freq = 1;
    R.pending_split = 1;
    LeaveCriticalSection(&g_rig_lock);
}

int rig_test_connection(const char *host, int port, char *out, int out_sz) {
    if (out && out_sz > 0) out[0] = '\0';
    if (!host || !host[0]) host = "127.0.0.1";
    if (port <= 0 || port > 65535) port = 4532;
    SOCKET s = rig_tcp_connect(host, port, 700);
    if (s == INVALID_SOCKET) {
        if (out) snprintf(out, out_sz, "Could not connect to rigctld at %s:%d", host, port);
        return -1;
    }
    char resp[160];
    if (rig_cmd(s, "\\get_freq", resp, sizeof(resp)) != 0) {
        closesocket(s);
        if (out) snprintf(out, out_sz, "Connected, but rigctld did not answer get_freq");
        return -1;
    }
    double f = rig_rprt_ok(resp) ? atof(resp) : 0.0;
    char mode[64] = "";
    if (rig_cmd(s, "\\get_mode", resp, sizeof(resp)) == 0 && rig_rprt_ok(resp)) {
        snprintf(mode, sizeof(mode), "%.31s", resp);
        char pb[64];
        rig_read_line(s, pb, sizeof(pb));
    }
    closesocket(s);
    if (f <= 0.0) {
        if (out) snprintf(out, out_sz, "Connected to rigctld, but get_freq returned an error");
        return -1;
    }
    if (out) snprintf(out, out_sz, "Connected: %.4f MHz %s", f / 1000000.0, mode[0] ? mode : "");
    return 0;
}

int rig_tx_ready(char *err, int err_sz) {
    if (err && err_sz > 0) err[0] = '\0';
    if (!g_rig_inited) return 0;
    EnterCriticalSection(&g_rig_lock);
    int mode = R.ptt_mode;
    int enabled = R.enabled;
    int connected = R.connected;
    int ready = R.hw_ready;
    char error[160];
    snprintf(error, sizeof(error), "%s", R.error);
    LeaveCriticalSection(&g_rig_lock);
    if (mode == RIG_PTT_NONE) return 0;
    if (mode == RIG_PTT_RIGCTLD) {
        if (!enabled) return 0;
        if (connected) return 0;
        if (err) snprintf(err, err_sz, "rigctld is not connected%s%s", error[0] ? ": " : "", error);
        return -1;
    }
    if (ready) return 0;
    if (err) snprintf(err, err_sz, "PTT device not ready%s%s", error[0] ? ": " : "", error);
    return -1;
}

void rig_get_snapshot(RigSnapshot *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!g_rig_inited) {
        strcpy(out->host, "127.0.0.1");
        out->port = 4532;
        strcpy(out->ptt_mode, "rigctld");
        strcpy(out->ptt_port, "COM3");
        out->ptt_tail_ms = 150;
        out->hw_ready = 0;
        return;
    }
    EnterCriticalSection(&g_rig_lock);
    out->enabled = R.enabled;
    out->connected = R.connected;
    out->split = R.split;
    snprintf(out->host, sizeof(out->host), "%s", R.host);
    out->port = R.port;
    out->split_offset_khz = R.split_offset_khz;
    snprintf(out->ptt_mode, sizeof(out->ptt_mode), "%s", rig_ptt_mode_name(R.ptt_mode));
    snprintf(out->ptt_port, sizeof(out->ptt_port), "%s", R.ptt_port);
    out->ptt_invert = R.ptt_invert;
    out->ptt_tail_ms = R.ptt_tail_ms;
    out->freq_hz = R.freq_hz;
    out->tx_freq_hz = R.tx_freq_hz;
    snprintf(out->mode, sizeof(out->mode), "%s", R.mode);
    out->ptt = R.ptt;
    out->power = R.power;
    out->swr = R.swr;
    out->alc = R.alc;
    out->has_power = R.has_power;
    out->has_swr = R.has_swr;
    out->has_alc = R.has_alc;
    out->hw_ready = R.hw_ready;
    snprintf(out->rig_name, sizeof(out->rig_name), "%s", R.rig_name);
    snprintf(out->error, sizeof(out->error), "%s", R.error);
    LeaveCriticalSection(&g_rig_lock);
}
