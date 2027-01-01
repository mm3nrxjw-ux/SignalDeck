#include "app.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <process.h>
#include "cJSON.h"
#include "web_assets.h"

#pragma comment(lib, "ws2_32.lib")

#define SSE_MAX 8

static SOCKET g_listen = INVALID_SOCKET;
static HANDLE g_server_thread = NULL;
static HANDLE g_bcast_thread = NULL;
static HANDLE g_stop_evt = NULL;
static volatile int g_running = 0;
static int g_port = 8787;
static bool g_wsa = false;
static CRITICAL_SECTION g_sse_lock;
static SOCKET g_sse[SSE_MAX];
static volatile int g_sse_alive[SSE_MAX];
static int g_sse_count = 0;

static void send_all(SOCKET s, const void *data, int len) {
    const char *p = (const char *)data;
    int left = len;
    while (left > 0) {
        int n = send(s, p, left, 0);
        if (n <= 0) break;
        p += n;
        left -= n;
    }
}

static void send_response(SOCKET s, int status, const char *status_text, const char *ctype,
                          const void *body, int body_len, const char *extra_headers) {
    char hdr[1024];
    int n = snprintf(hdr, sizeof(hdr),
                     "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %d\r\n"
                     "Cache-Control: no-store\r\nConnection: close\r\n%s\r\n",
                     status, status_text, ctype, body_len, extra_headers ? extra_headers : "");
    send_all(s, hdr, n);
    if (body && body_len > 0) send_all(s, body, body_len);
}

static void send_json(SOCKET s, cJSON *obj) {
    char *txt = cJSON_PrintUnformatted(obj);
    if (!txt) txt = cJSON_Print(obj);
    if (!txt) {
        send_response(s, 500, "Internal Server Error", "application/json", "{\"ok\":false}", 12, NULL);
        return;
    }
    send_response(s, 200, "OK", "application/json", txt, (int)strlen(txt), NULL);
    cJSON_free(txt);
}

static void sse_remove_locked(int idx) {
    if (idx >= 0 && idx < SSE_MAX && g_sse_alive[idx]) {
        if (g_sse[idx] != INVALID_SOCKET) closesocket(g_sse[idx]);
        g_sse[idx] = INVALID_SOCKET;
        g_sse_alive[idx] = 0;
        if (g_sse_count > 0) g_sse_count--;
    }
}

static void sse_send_all(const char *data, int len) {
    if (g_sse_count <= 0) return;
    EnterCriticalSection(&g_sse_lock);
    for (int i = 0; i < SSE_MAX; i++) {
        if (!g_sse_alive[i]) continue;
        int sent = 0;
        int ok = 1;
        while (sent < len) {
            int n = send(g_sse[i], data + sent, len - sent, 0);
            if (n <= 0) { ok = 0; break; }
            sent += n;
        }
        if (!ok) sse_remove_locked(i);
    }
    LeaveCriticalSection(&g_sse_lock);
}

void server_broadcast_event(const char *json) {
    if (!json || g_sse_count <= 0) return;
    int n = (int)strlen(json);
    char *buf = (char *)malloc((size_t)n + 16);
    if (!buf) return;
    int len = snprintf(buf, (size_t)n + 16, "data: %s\n\n", json);
    sse_send_all(buf, len);
    free(buf);
}

void app_broadcast_log(ModeId mode, const LogEntry *e) {
    server_broadcast_log(mode, e);
}

void server_broadcast_log(ModeId mode, const LogEntry *e) {
    if (g_sse_count <= 0) return;
    cJSON *root = cJSON_CreateObject();
    if (!root) return;
    cJSON_AddStringToObject(root, "type", "log");
    cJSON_AddStringToObject(root, "mode", mode_id(mode));
    cJSON *en = cJSON_CreateObject();
    cJSON_AddNumberToObject(en, "id", e->id);
    cJSON_AddStringToObject(en, "time", e->time);
    cJSON_AddNumberToObject(en, "kind", e->kind);
    cJSON_AddNumberToObject(en, "snr", e->snr);
    cJSON_AddNumberToObject(en, "dt", e->dt);
    cJSON_AddNumberToObject(en, "df", e->df);
    cJSON_AddStringToObject(en, "extra", e->extra);
    cJSON_AddStringToObject(en, "text", e->text);
    cJSON_AddItemToObject(root, "entry", en);
    char *txt = cJSON_PrintUnformatted(root);
    if (txt) {
        server_broadcast_event(txt);
        cJSON_free(txt);
    }
    cJSON_Delete(root);
}

static void broadcast_spectrum(void) {
    if (g_sse_count <= 0) return;
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "type", "spectrum");
    cJSON *arr = cJSON_CreateArray();
    EnterCriticalSection(&g_app.spectrum_lock);
    for (int i = 0; i < SPECTRUM_BINS; i++) {
        cJSON_AddItemToArray(arr, cJSON_CreateNumber((int)(g_app.spectrum[i] + 0.5f)));
    }
    LeaveCriticalSection(&g_app.spectrum_lock);
    cJSON_AddItemToObject(root, "bins", arr);
    EnterCriticalSection(&g_app.spectrum_lock);
    cJSON_AddNumberToObject(root, "span_hz", g_app.spec_span_hz);
    cJSON_AddNumberToObject(root, "fft_size", g_app.spec_fft_size);
    cJSON_AddNumberToObject(root, "avg", g_app.spec_avg);
    LeaveCriticalSection(&g_app.spectrum_lock);
    char *txt = cJSON_PrintUnformatted(root);
    if (txt) { server_broadcast_event(txt); cJSON_free(txt); }
    cJSON_Delete(root);
}

static void add_ftx_json(cJSON *root) {
    int iterations = 25, candidates = 140, min_score = 10;
    ftx_get_config(&iterations, &candidates, &min_score);
    cJSON *ftx = cJSON_CreateObject();
    cJSON_AddNumberToObject(ftx, "iterations", iterations);
    cJSON_AddNumberToObject(ftx, "candidates", candidates);
    cJSON_AddNumberToObject(ftx, "min_score", min_score);
    cJSON_AddBoolToObject(ftx, "last_slot_valid", ftx_last_slot_valid());
    cJSON_AddItemToObject(root, "ftx", ftx);
}

void server_broadcast_status(void) {
    if (g_sse_count <= 0) return;
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "type", "status");
    cJSON_AddStringToObject(root, "mode", mode_id(g_app.mode));
    cJSON_AddStringToObject(root, "mode_label", mode_label(g_app.mode));
    AudioState *a = &g_app.audio;
    EnterCriticalSection(&a->lock);
    int tx_len = a->tx_len;
    float rx_level = a->rx_level;
    float tx_level = a->tx_level;
    int in_dev = a->in_dev, out_dev = a->out_dev;
    bool hw_in = a->hw_in_open, hw_out = a->hw_out_open;
    int dev_version = a->dev_version;
    char backend_name[48];
    snprintf(backend_name, sizeof(backend_name), "%s", a->backend_name);
    float rx_db = a->rx_db, tx_db = a->tx_db, out_db = a->out_db;
    float rx_peak_db = a->rx_peak_db, tx_peak_db = a->tx_peak_db, out_peak_db = a->out_peak_db;
    float slice_a_db = a->slice_a_db, slice_b_db = a->slice_b_db;
    float smeter_offset = a->smeter_offset_db;
    int agc_enabled = a->agc_enabled, limiter_enabled = a->limiter_enabled;
    int bp_enabled = a->bp_enabled, notch_enabled = a->notch_enabled, nr_enabled = a->nr_enabled;
    int dual_enabled = a->dual_enabled, iq_enabled = a->iq_enabled;
    float dual_offset = a->slice_b_offset_hz, dual_width = a->slice_b_width_hz;
    LeaveCriticalSection(&a->lock);
    cJSON_AddBoolToObject(root, "tx_active", tx_len > 0);
    cJSON_AddNumberToObject(root, "tx_queued", tx_len);
    cJSON_AddNumberToObject(root, "tx_seconds", (double)tx_len / SR);
    cJSON_AddNumberToObject(root, "rx_level", rx_level);
    cJSON_AddNumberToObject(root, "tx_level", tx_level);
    cJSON_AddNumberToObject(root, "rx_db", rx_db);
    cJSON_AddNumberToObject(root, "rx_peak_db", rx_peak_db);
    cJSON_AddNumberToObject(root, "tx_db", tx_db);
    cJSON_AddNumberToObject(root, "tx_peak_db", tx_peak_db);
    cJSON_AddNumberToObject(root, "out_db", out_db);
    cJSON_AddNumberToObject(root, "out_peak_db", out_peak_db);
    cJSON_AddNumberToObject(root, "rx_dbm", rx_db - 55.0 + smeter_offset);
    cJSON_AddNumberToObject(root, "slice_a_db", slice_a_db);
    cJSON_AddNumberToObject(root, "slice_b_db", slice_b_db);
    cJSON_AddNumberToObject(root, "dual_offset_hz", dual_offset);
    cJSON_AddNumberToObject(root, "dual_width_hz", dual_width);
    cJSON_AddNumberToObject(root, "in_dev", in_dev);
    cJSON_AddNumberToObject(root, "out_dev", out_dev);
    cJSON_AddBoolToObject(root, "hw_in", hw_in);
    cJSON_AddBoolToObject(root, "hw_out", hw_out);
    cJSON_AddNumberToObject(root, "audio_dev_version", dev_version);
    cJSON_AddStringToObject(root, "audio_backend", backend_name);
    cJSON_AddBoolToObject(root, "agc_enabled", agc_enabled);
    cJSON_AddBoolToObject(root, "limiter_enabled", limiter_enabled);
    cJSON_AddBoolToObject(root, "bp_enabled", bp_enabled);
    cJSON_AddBoolToObject(root, "notch_enabled", notch_enabled);
    cJSON_AddBoolToObject(root, "nr_enabled", nr_enabled);
    cJSON_AddBoolToObject(root, "dual_enabled", dual_enabled);
    cJSON_AddBoolToObject(root, "iq_enabled", iq_enabled);
    cJSON_AddBoolToObject(root, "rec_active", audio_rec_active());
    cJSON_AddNumberToObject(root, "rec_seconds", audio_rec_seconds());
    cJSON_AddBoolToObject(root, "rec_has_data", audio_rec_has_data());
    EnterCriticalSection(&g_app.sstv_lock);
    float sstv_prog = g_app.sstv_progress;
    int sstv_ver = g_app.sstv_version;
    LeaveCriticalSection(&g_app.sstv_lock);
    cJSON_AddNumberToObject(root, "sstv_progress", sstv_prog);
    cJSON_AddNumberToObject(root, "sstv_version", sstv_ver);
    cJSON_AddNumberToObject(root, "freedv_sync", g_app.freedv_sync);
    cJSON_AddNumberToObject(root, "freedv_snr", g_app.freedv_snr);
    cJSON_AddNumberToObject(root, "freedv_ptt", g_app.freedv_ptt);
    cJSON_AddNumberToObject(root, "kiss_clients", g_app.kiss_clients);
    cJSON_AddNumberToObject(root, "kiss_port", kiss_port());
    cJSON_AddNumberToObject(root, "kiss_rx", g_app.kiss_rx_frames);
    cJSON_AddNumberToObject(root, "kiss_tx", g_app.kiss_tx_frames);
    RigSnapshot rs;
    rig_get_snapshot(&rs);
    cJSON_AddBoolToObject(root, "rig_enabled", rs.enabled);
    cJSON_AddBoolToObject(root, "rig_connected", rs.connected);
    cJSON_AddBoolToObject(root, "rig_split", rs.split);
    cJSON_AddBoolToObject(root, "rig_ptt", rs.ptt);
    cJSON_AddBoolToObject(root, "rig_hw_ready", rs.hw_ready);
    cJSON_AddNumberToObject(root, "rig_freq_hz", rs.freq_hz);
    cJSON_AddNumberToObject(root, "rig_tx_freq_hz", rs.tx_freq_hz);
    cJSON_AddStringToObject(root, "rig_mode", rs.mode);
    cJSON_AddNumberToObject(root, "rig_power", rs.power);
    cJSON_AddNumberToObject(root, "rig_swr", rs.swr);
    cJSON_AddNumberToObject(root, "rig_alc", rs.alc);
    cJSON_AddBoolToObject(root, "rig_has_power", rs.has_power);
    cJSON_AddBoolToObject(root, "rig_has_swr", rs.has_swr);
    cJSON_AddBoolToObject(root, "rig_has_alc", rs.has_alc);
    cJSON_AddStringToObject(root, "rig_error", rs.error);
    cJSON_AddStringToObject(root, "rig_name", rs.rig_name);
    cJSON_AddStringToObject(root, "rig_ptt_mode", rs.ptt_mode);
    cJSON_AddBoolToObject(root, "tx_armed", g_app.tx_armed);
    cJSON_AddBoolToObject(root, "tx_require_arm", g_app.tx_require_arm);
    cJSON_AddBoolToObject(root, "tx_tripped", g_app.tx_tripped);
    cJSON_AddNumberToObject(root, "tx_watchdog_s", g_app.tx_watchdog_s);
    double now = sd_utc_now();
    cJSON_AddNumberToObject(root, "utc", now);
    double period = 0.0;
    if (g_app.mode == MODE_FT8) period = 15.0;
    else if (g_app.mode == MODE_FT4) period = 7.5;
    else if (g_app.mode == MODE_WSPR) period = 120.0;
    cJSON_AddNumberToObject(root, "slot_period", period);
    cJSON_AddNumberToObject(root, "slot_into", period > 0 ? sd_wrap_utc(now, period) : 0.0);
    cJSON_AddStringToObject(root, "status", g_app.status_msg);
    add_ftx_json(root);
    cJSON_AddItemToObject(root, "qso", qso_build_json());
    char *txt = cJSON_PrintUnformatted(root);
    if (txt) { server_broadcast_event(txt); cJSON_free(txt); }
    cJSON_Delete(root);
}

static DWORD WINAPI broadcast_thread_proc(LPVOID arg) {
    (void)arg;
    int tick = 0;
    while (WaitForSingleObject(g_stop_evt, 100) == WAIT_TIMEOUT) {
        qso_tick(sd_utc_now());
        if (g_sse_count <= 0) { tick++; continue; }
        broadcast_spectrum();
        if ((tick % 2) == 0) server_broadcast_status();
        if ((tick % 100) == 0) {
            const char *ping = ": ping\n\n";
            sse_send_all(ping, (int)strlen(ping));
        }
        tick++;
    }
    return 0;
}

static const char *query_get(const char *query, const char *key, char *out, int out_sz) {
    out[0] = '\0';
    if (!query) return out;
    int klen = (int)strlen(key);
    const char *p = query;
    while (*p) {
        if (strncmp(p, key, (size_t)klen) == 0 && p[klen] == '=') {
            const char *v = p + klen + 1;
            int i = 0;
            while (*v && *v != '&' && i < out_sz - 1) {
                if (*v == '+') out[i++] = ' ';
                else if (*v == '%' && v[1] && v[2]) {
                    char hex[3] = {v[1], v[2], 0};
                    out[i++] = (char)strtol(hex, NULL, 16);
                    v += 2;
                } else out[i++] = *v;
                v++;
            }
            out[i] = '\0';
            return out;
        }
        const char *amp = strchr(p, '&');
        if (!amp) break;
        p = amp + 1;
    }
    return out;
}

static const char *json_string(cJSON *root, const char *key, const char *def) {
    cJSON *it = cJSON_GetObjectItemCaseSensitive(root, key);
    if (it && cJSON_IsString(it) && it->valuestring) return it->valuestring;
    return def;
}

static int json_int(cJSON *root, const char *key, int def) {
    cJSON *it = cJSON_GetObjectItemCaseSensitive(root, key);
    if (it && cJSON_IsNumber(it)) return (int)it->valuedouble;
    return def;
}

static double json_double(cJSON *root, const char *key, double def) {
    cJSON *it = cJSON_GetObjectItemCaseSensitive(root, key);
    if (it && cJSON_IsNumber(it)) return it->valuedouble;
    return def;
}

static int json_bool(cJSON *root, const char *key, int def) {
    cJSON *it = cJSON_GetObjectItemCaseSensitive(root, key);
    if (it && cJSON_IsBool(it)) return cJSON_IsTrue(it) ? 1 : 0;
    if (it && cJSON_IsNumber(it)) return it->valuedouble != 0.0;
    return def;
}

static void cmd_error(cJSON *resp, const char *msg) {
    cJSON_DeleteItemFromObjectCaseSensitive(resp, "ok");
    cJSON_AddBoolToObject(resp, "ok", 0);
    cJSON_AddStringToObject(resp, "error", msg);
}

static int check_tx_allowed(cJSON *resp) {
    char err[160];
    if (app_tx_allowed(err, sizeof(err)) != 0) {
        cmd_error(resp, err);
        return -1;
    }
    return 0;
}

static int queue_with_delay(const FloatBuf *audio, double delay_s) {
    if (delay_s < 0) delay_s = 0;
    int delay_samples = (int)(delay_s * SR);
    if (delay_samples > 0) {
        float *sil = (float *)calloc((size_t)delay_samples, sizeof(float));
        if (!sil) return -1;
        app_tx_enqueue(sil, delay_samples);
        free(sil);
    }
    app_tx_enqueue(audio->data, audio->len);
    return 0;
}

static int decode_audio_buffer(ModeId mode, const float *data, int len, const char *query, int *count, char *info, int info_sz);

static int handle_command(cJSON *root, cJSON *resp) {
    const char *action = json_string(root, "action", "");
    if (!action[0]) { cmd_error(resp, "missing action"); return -1; }
    if (strcmp(action, "set_mode") == 0) {
        ModeId m = mode_from_string(json_string(root, "mode", "ft8"));
        app_set_mode(m);
        return 0;
    }
    if (strcmp(action, "set_audio") == 0) {
        int in_dev = json_int(root, "input", g_app.audio.in_dev);
        int out_dev = json_int(root, "output", g_app.audio.out_dev);
        double noise = json_double(root, "noise", g_app.audio.loop_noise);
        EnterCriticalSection(&g_app.audio.lock);
        g_app.audio.in_dev = in_dev;
        g_app.audio.out_dev = out_dev;
        g_app.audio.loop_noise = sd_clampf((float)noise, 0.0f, 1.0f);
        LeaveCriticalSection(&g_app.audio.lock);
        audio_request_reconfigure();
        app_log_add(g_app.mode, LOG_INFO, in_dev == -2 ? "Audio input: internal loopback" : "Audio devices reconfigured", 0, 0, 0, "");
        return 0;
    }
    if (strcmp(action, "audio_config") == 0) {
        AudioState *a = &g_app.audio;
        EnterCriticalSection(&a->lock);
        int old_backend = a->backend, old_iq = a->iq_enabled;
        int backend = json_int(root, "backend", a->backend);
        if (backend < 0 || backend > 3) backend = 0;
        a->backend = backend;
        a->in_gain_db = sd_clampf((float)json_double(root, "in_gain_db", a->in_gain_db), -24.0f, 36.0f);
        a->out_gain_db = sd_clampf((float)json_double(root, "out_gain_db", a->out_gain_db), -24.0f, 12.0f);
        a->agc_enabled = json_bool(root, "agc", a->agc_enabled) ? 1 : 0;
        a->agc_target_db = sd_clampf((float)json_double(root, "agc_target_db", a->agc_target_db), -40.0f, -3.0f);
        a->agc_max_gain_db = sd_clampf((float)json_double(root, "agc_max_gain_db", a->agc_max_gain_db), 0.0f, 48.0f);
        a->limiter_enabled = json_bool(root, "limiter", a->limiter_enabled) ? 1 : 0;
        a->limiter_ceiling_db = sd_clampf((float)json_double(root, "limiter_ceiling_db", a->limiter_ceiling_db), -12.0f, 0.0f);
        a->bp_enabled = json_bool(root, "bp", a->bp_enabled) ? 1 : 0;
        a->bp_low_hz = sd_clampf((float)json_double(root, "bp_low_hz", a->bp_low_hz), 50.0f, 3500.0f);
        a->bp_high_hz = sd_clampf((float)json_double(root, "bp_high_hz", a->bp_high_hz), 100.0f, 7500.0f);
        if (a->bp_high_hz < a->bp_low_hz + 50.0f) a->bp_high_hz = a->bp_low_hz + 50.0f;
        a->notch_enabled = json_bool(root, "notch", a->notch_enabled) ? 1 : 0;
        a->notch_freq_hz = sd_clampf((float)json_double(root, "notch_freq_hz", a->notch_freq_hz), 50.0f, 3500.0f);
        a->notch_q = sd_clampf((float)json_double(root, "notch_q", a->notch_q), 0.5f, 80.0f);
        a->nr_enabled = json_bool(root, "nr", a->nr_enabled) ? 1 : 0;
        a->nr_strength = sd_clampf((float)json_double(root, "nr_strength", a->nr_strength), 0.0f, 1.0f);
        a->smeter_offset_db = sd_clampf((float)json_double(root, "smeter_offset_db", a->smeter_offset_db), -40.0f, 40.0f);
        a->dual_enabled = json_bool(root, "dual", a->dual_enabled) ? 1 : 0;
        a->slice_b_offset_hz = sd_clampf((float)json_double(root, "slice_b_offset_hz", a->slice_b_offset_hz), 50.0f, 3500.0f);
        a->slice_b_width_hz = sd_clampf((float)json_double(root, "slice_b_width_hz", a->slice_b_width_hz), 50.0f, 3000.0f);
        a->slice_b_monitor_gain = sd_clampf((float)json_double(root, "slice_b_monitor_gain", a->slice_b_monitor_gain), 0.0f, 2.0f);
        a->iq_enabled = json_bool(root, "iq", a->iq_enabled) ? 1 : 0;
        a->iq_sideband = json_int(root, "iq_sideband", a->iq_sideband) ? 1 : 0;
        a->iq_offset_hz = sd_clampf((float)json_double(root, "iq_offset_hz", a->iq_offset_hz), -4000.0f, 4000.0f);
        int changed_dev = (a->backend != old_backend || a->iq_enabled != old_iq);
        LeaveCriticalSection(&a->lock);
        audio_processing_changed();
        if (changed_dev) audio_request_reconfigure();
        app_log_add(g_app.mode, LOG_INFO, "Audio processing settings updated", 0, 0, 0, "");
        return 0;
    }
    if (strcmp(action, "audio_calibrate") == 0) {
        const char *mode = json_string(root, "mode", "");
        AudioState *a = &g_app.audio;
        if (strcmp(mode, "set_input_gain") == 0) {
            EnterCriticalSection(&a->lock);
            float cur = a->rx_db;
            if (cur < -100.0f) cur = -100.0f;
            float target = (float)json_double(root, "target_db", -18.0);
            if (target < -40.0f) target = -40.0f;
            if (target > -3.0f) target = -3.0f;
            float g = sd_clampf(a->in_gain_db + (target - cur), -24.0f, 36.0f);
            a->in_gain_db = g;
            LeaveCriticalSection(&a->lock);
            audio_processing_changed();
            char msg[160];
            snprintf(msg, sizeof(msg), "Input gain calibrated to %.1f dB (RX was %.1f dBFS, target %.1f dBFS)", g, cur, target);
            app_log_add(g_app.mode, LOG_INFO, msg, 0, 0, 0, "");
            cJSON_AddNumberToObject(resp, "gain_db", g);
            cJSON_AddStringToObject(resp, "info", msg);
            return 0;
        }
        if (strcmp(mode, "play_tone") == 0) {
            if (check_tx_allowed(resp) != 0) return -1;
            FloatBuf b;
            fbuf_init(&b);
            int n = SR * 2;
            fbuf_reserve(&b, n);
            double phase = 0.0;
            float amp = powf(10.0f, -18.0f / 20.0f);
            for (int i = 0; i < n; i++) {
                fbuf_push(&b, amp * (float)sin(phase));
                phase += 6.283185307179586 * 1000.0 / (double)SR;
            }
            app_tx_enqueue(b.data, b.len);
            fbuf_free(&b);
            app_log_add(g_app.mode, LOG_TX, "Calibration tone: 1 kHz, -18 dBFS, 2 s", 0, 0, 1000.0f, "CAL");
            return 0;
        }
        if (strcmp(mode, "reset") == 0) {
            EnterCriticalSection(&a->lock);
            a->in_gain_db = 0.0f;
            a->out_gain_db = 0.0f;
            a->smeter_offset_db = 0.0f;
            LeaveCriticalSection(&a->lock);
            audio_processing_changed();
            app_log_add(g_app.mode, LOG_INFO, "Audio calibration reset", 0, 0, 0, "");
            return 0;
        }
        cmd_error(resp, "unknown calibration mode");
        return -1;
    }
    if (strcmp(action, "spectrum_config") == 0) {
        int fft = json_int(root, "fft_size", g_app.spec_fft_size);
        int avg = json_int(root, "avg", g_app.spec_avg);
        float span = (float)json_double(root, "span_hz", g_app.spec_span_hz);
        app_spectrum_configure(fft, avg, span);
        return 0;
    }
    if (strcmp(action, "rec_start") == 0) {
        audio_rec_start();
        app_set_status("RX recording started");
        app_log_add(g_app.mode, LOG_INFO, "RX recorder started", 0, 0, 0, "");
        return 0;
    }
    if (strcmp(action, "rec_stop") == 0) {
        audio_rec_stop();
        char msg[128];
        snprintf(msg, sizeof(msg), "RX recording stopped (%.1f s)", audio_rec_seconds());
        app_set_status("%s", msg);
        app_log_add(g_app.mode, LOG_INFO, msg, 0, 0, 0, "");
        return 0;
    }
    if (strcmp(action, "rec_clear") == 0) {
        audio_rec_clear();
        app_set_status("RX recording cleared");
        return 0;
    }
    if (strcmp(action, "rec_capture_rolling") == 0) {
        audio_rec_capture_rolling();
        char msg[128];
        snprintf(msg, sizeof(msg), "Captured last %.1f s of RX audio", audio_rec_seconds());
        app_set_status("%s", msg);
        app_log_add(g_app.mode, LOG_INFO, msg, 0, 0, 0, "");
        return 0;
    }
    if (strcmp(action, "rec_decode") == 0) {
        FloatBuf rec;
        fbuf_init(&rec);
        if (audio_rec_copy(&rec) != 0 || rec.len <= 0) {
            fbuf_free(&rec);
            cmd_error(resp, "No RX recording available");
            return -1;
        }
        int count = 0;
        char info[256] = "";
        int rc = decode_audio_buffer(g_app.mode, rec.data, rec.len, "", &count, info, sizeof(info));
        fbuf_free(&rec);
        if (rc != 0) {
            cmd_error(resp, info[0] ? info : "Recording decode failed");
            return -1;
        }
        app_log_add(g_app.mode, LOG_INFO, info, 0, 0, 0, "REC");
        cJSON_AddNumberToObject(resp, "count", count);
        cJSON_AddStringToObject(resp, "info", info);
        return 0;
    }
    if (strcmp(action, "set_station") == 0) {
        const char *call = json_string(root, "callsign", g_app.callsign);
        const char *grid = json_string(root, "grid", g_app.grid);
        double dial = json_double(root, "dial", g_app.dial_mhz);
        snprintf(g_app.callsign, sizeof(g_app.callsign), "%.12s", call);
        snprintf(g_app.grid, sizeof(g_app.grid), "%.6s", grid);
        if (dial > 0.1 && dial < 10000.0) g_app.dial_mhz = dial;
        for (char *p = g_app.callsign; *p; p++) *p = (char)toupper((unsigned char)*p);
        for (char *p = g_app.grid; *p; p++) *p = (char)toupper((unsigned char)*p);
        rig_sync_frequency(g_app.dial_mhz);
        rig_sync_mode(g_app.mode);
        char msg[128];
        snprintf(msg, sizeof(msg), "Station: %s  %s  %.4f MHz", g_app.callsign, g_app.grid, g_app.dial_mhz);
        app_log_add(g_app.mode, LOG_INFO, msg, 0, 0, 0, "");
        return 0;
    }
    if (strcmp(action, "set_sstv_mode") == 0) {
        const char *mode = json_string(root, "mode", "martin_m1");
        int w, h; float dur;
        sstv_mode_dims(mode, &w, &h, &dur);
        snprintf(g_app.sstv_mode, sizeof(g_app.sstv_mode), "%.20s", mode);
        char msg[128];
        snprintf(msg, sizeof(msg), "SSTV mode set: %s (%dx%d, %.1f s)", mode, w, h, dur);
        app_log_add(MODE_SSTV, LOG_INFO, msg, 0, 0, 0, "");
        return 0;
    }
    if (strcmp(action, "ftx_tx") == 0) {
        if (g_app.mode != MODE_FT8 && g_app.mode != MODE_FT4) { cmd_error(resp, "select FT8 or FT4 first"); return -1; }
        if (app_tx_queued() > 0) { cmd_error(resp, "transmitter busy"); return -1; }
        if (check_tx_allowed(resp) != 0) return -1;
        bool is_ft4 = (g_app.mode == MODE_FT4);
        const char *msg = json_string(root, "message", "");
        float freq = (float)json_double(root, "freq", 1000.0);
        FloatBuf b;
        fbuf_init(&b);
        int rc = ftx_prepare_tx(msg, freq, is_ft4, &b);
        if (rc != 0) {
            fbuf_free(&b);
            app_log_add(g_app.mode, LOG_ERROR, "FT8/FT4 message could not be encoded (check callsign/grid/message)", 0, 0, 0, "");
            cmd_error(resp, "invalid message for FT8/FT4");
            return -1;
        }
        double period = is_ft4 ? 7.5 : 15.0;
        double now = sd_utc_now();
        double into = sd_wrap_utc(now, period);
        double delay = into < 0.8 ? 0.15 : (period - into + 0.15);
        if (delay < 0.15) delay = 0.15;
        if (queue_with_delay(&b, delay) != 0) {
            fbuf_free(&b);
            cmd_error(resp, "TX buffer full");
            return -1;
        }
        fbuf_free(&b);
        app_log_add(g_app.mode, LOG_TX, msg, 0, 0, freq, is_ft4 ? "FT4" : "FT8");
        qso_note_manual_tx(msg, freq);
        cJSON_AddNumberToObject(resp, "delay_s", delay);
        return 0;
    }
    if (strcmp(action, "ftx_abort") == 0) {
        qso_stop();
        app_tx_clear();
        app_log_add(g_app.mode, LOG_INFO, "Transmission aborted", 0, 0, 0, "");
        return 0;
    }
    if (strcmp(action, "ftx_config") == 0) {
        int iterations = 25, candidates = 140, min_score = 10;
        ftx_get_config(&iterations, &candidates, &min_score);
        iterations = json_int(root, "iterations", iterations);
        candidates = json_int(root, "candidates", candidates);
        min_score = json_int(root, "min_score", min_score);
        ftx_set_config(iterations, candidates, min_score);
        ftx_get_config(&iterations, &candidates, &min_score);
        cJSON_AddNumberToObject(resp, "iterations", iterations);
        cJSON_AddNumberToObject(resp, "candidates", candidates);
        cJSON_AddNumberToObject(resp, "min_score", min_score);
        return 0;
    }
    if (strcmp(action, "ftx_redecode") == 0) {
        int iterations = 25, candidates = 140, min_score = 10;
        ftx_get_config(&iterations, &candidates, &min_score);
        if (cJSON_HasObjectItem(root, "iterations")) iterations = json_int(root, "iterations", iterations);
        if (cJSON_HasObjectItem(root, "candidates")) candidates = json_int(root, "candidates", candidates);
        if (cJSON_HasObjectItem(root, "min_score")) min_score = json_int(root, "min_score", min_score);
        ftx_set_config(iterations, candidates, min_score);
        ftx_get_config(&iterations, &candidates, &min_score);
        int count = 0;
        if (ftx_redecode_last(&count) != 0) {
            cmd_error(resp, "No previous slot audio available");
            return -1;
        }
        char info[200];
        snprintf(info, sizeof(info), "Re-decoded last slot: %d decode%s (iterations %d, candidates %d, min score %d)",
                 count, count == 1 ? "" : "s", iterations, candidates, min_score);
        app_log_add(g_app.mode, LOG_INFO, info, 0, 0, 0, "FTX");
        cJSON_AddNumberToObject(resp, "count", count);
        cJSON_AddStringToObject(resp, "info", info);
        cJSON_AddNumberToObject(resp, "iterations", iterations);
        cJSON_AddNumberToObject(resp, "candidates", candidates);
        cJSON_AddNumberToObject(resp, "min_score", min_score);
        return 0;
    }
    if (strcmp(action, "ftx_validate") == 0) {
        MsgValidation v;
        qso_validate_message(json_string(root, "message", ""), &v);
        cJSON_AddItemToObject(resp, "validation", qso_build_validation_json(&v));
        return 0;
    }
    if (strcmp(action, "qso_config") == 0) {
        int auto_en = 0, review = 1, retry = 4, stop73 = 1, report = -10;
        char contest[16] = "none", exchange[40] = "";
        qso_get_config(&auto_en, &review, &retry, &stop73, contest, sizeof(contest), exchange, sizeof(exchange), &report);
        auto_en = json_bool(root, "auto", auto_en);
        review = json_bool(root, "review", review);
        retry = json_int(root, "retry_limit", retry);
        stop73 = json_bool(root, "stop_on_73", stop73);
        const char *contest_s = json_string(root, "contest", contest);
        const char *exchange_s = json_string(root, "exchange", exchange);
        snprintf(contest, sizeof(contest), "%.15s", contest_s);
        snprintf(exchange, sizeof(exchange), "%.39s", exchange_s);
        report = json_int(root, "report", report);
        qso_set_config(auto_en, review, retry, stop73, contest, exchange, report);
        cJSON_AddBoolToObject(resp, "auto", auto_en);
        cJSON_AddBoolToObject(resp, "review", review);
        cJSON_AddNumberToObject(resp, "retry_limit", retry);
        cJSON_AddBoolToObject(resp, "stop_on_73", stop73);
        cJSON_AddStringToObject(resp, "contest", contest);
        cJSON_AddStringToObject(resp, "exchange", exchange);
        cJSON_AddNumberToObject(resp, "report", report);
        server_broadcast_status();
        return 0;
    }
    if (strcmp(action, "qso_call_cq") == 0) {
        float freq = (float)json_double(root, "freq", 1000.0);
        char err[160] = "";
        if (qso_start_cq(freq, err, sizeof(err)) != 0) {
            cmd_error(resp, err[0] ? err : "Could not start CQ");
            return -1;
        }
        return 0;
    }
    if (strcmp(action, "qso_answer_cq") == 0) {
        const char *msg = json_string(root, "message", "");
        const char *call = json_string(root, "call", "");
        const char *grid = json_string(root, "grid", "");
        float freq = (float)json_double(root, "freq", 1000.0);
        char err[160] = "";
        if (qso_answer_cq(msg, call, grid, freq, err, sizeof(err)) != 0) {
            cmd_error(resp, err[0] ? err : "Could not answer CQ");
            return -1;
        }
        return 0;
    }
    if (strcmp(action, "qso_approve") == 0) {
        char err[160] = "";
        if (qso_approve(err, sizeof(err)) != 0) {
            cmd_error(resp, err[0] ? err : "Could not approve message");
            return -1;
        }
        return 0;
    }
    if (strcmp(action, "qso_stop") == 0) {
        qso_stop();
        return 0;
    }
    if (strcmp(action, "lookup_call") == 0) {
        CallLookup lk;
        qso_lookup_call(json_string(root, "message", ""), json_string(root, "call", ""),
                        json_string(root, "grid", ""), &lk);
        cJSON_AddItemToObject(resp, "lookup", qso_build_lookup_json(&lk));
        return 0;
    }
    if (strcmp(action, "adif_export") == 0) {
        int count = qso_adif_export();
        if (count < 0) {
            cmd_error(resp, "Could not write ADIF file");
            return -1;
        }
        cJSON_AddNumberToObject(resp, "count", count);
        cJSON_AddStringToObject(resp, "path", qso_adif_path());
        return 0;
    }
    if (strcmp(action, "wspr_tx") == 0) {
        if (g_app.mode != MODE_WSPR) { cmd_error(resp, "select WSPR first"); return -1; }
        if (app_tx_queued() > 0) { cmd_error(resp, "transmitter busy"); return -1; }
        if (check_tx_allowed(resp) != 0) return -1;
        const char *call = json_string(root, "callsign", g_app.callsign);
        const char *grid = json_string(root, "grid", g_app.grid);
        int dbm = json_int(root, "dbm", 30);
        FloatBuf b;
        fbuf_init(&b);
        if (wspr_prepare_tx(call, grid, dbm, &b) != 0) {
            fbuf_free(&b);
            cmd_error(resp, "invalid WSPR callsign/grid");
            return -1;
        }
        double now = sd_utc_now();
        double delay = 120.0 - sd_wrap_utc(now, 120.0);
        if (delay < 1.0) delay += 120.0;
        if (queue_with_delay(&b, delay) != 0) {
            fbuf_free(&b);
            cmd_error(resp, "TX buffer full");
            return -1;
        }
        fbuf_free(&b);
        char msg[128];
        snprintf(msg, sizeof(msg), "%s %s %d dBm (WSPR)", call, grid, dbm);
        app_log_add(MODE_WSPR, LOG_TX, msg, 0, 0, 0, "WSPR");
        cJSON_AddNumberToObject(resp, "delay_s", delay);
        return 0;
    }
    if (strcmp(action, "wspr_abort") == 0) {
        app_tx_clear();
        app_log_add(MODE_WSPR, LOG_INFO, "Transmission aborted", 0, 0, 0, "");
        return 0;
    }
    if (strcmp(action, "rtty_tx") == 0) {
        if (check_tx_allowed(resp) != 0) return -1;
        const char *text = json_string(root, "text", "");
        float baud = (float)json_double(root, "baud", 45.45);
        float shift = (float)json_double(root, "shift", 170.0);
        float mark = (float)json_double(root, "mark", 2125.0);
        bool rev = json_bool(root, "reverse", 0);
        rtty_configure(baud, shift, mark, rev);
        FloatBuf b;
        fbuf_init(&b);
        if (rtty_prepare_tx(text, baud, shift, mark, rev, &b) != 0) {
            fbuf_free(&b); cmd_error(resp, "RTTY encode failed"); return -1;
        }
        app_tx_enqueue(b.data, b.len);
        fbuf_free(&b);
        app_log_add(MODE_RTTY, LOG_TX, text, 0, 0, 0, "RTTY");
        return 0;
    }
    if (strcmp(action, "cw_tx") == 0) {
        if (check_tx_allowed(resp) != 0) return -1;
        const char *text = json_string(root, "text", "");
        float wpm = (float)json_double(root, "wpm", 25.0);
        float tone = (float)json_double(root, "tone", 700.0);
        cw_configure(wpm, tone);
        FloatBuf b;
        fbuf_init(&b);
        if (cw_prepare_tx(text, wpm, tone, &b) != 0) {
            fbuf_free(&b); cmd_error(resp, "CW encode failed"); return -1;
        }
        app_tx_enqueue(b.data, b.len);
        fbuf_free(&b);
        app_log_add(MODE_CW, LOG_TX, text, 0, 0, 0, "CW");
        return 0;
    }
    if (strcmp(action, "psk31_tx") == 0) {
        if (check_tx_allowed(resp) != 0) return -1;
        const char *text = json_string(root, "text", "");
        float tone = (float)json_double(root, "tone", 1000.0);
        psk31_configure(tone);
        FloatBuf b;
        fbuf_init(&b);
        if (psk31_prepare_tx(text, tone, &b) != 0) {
            fbuf_free(&b); cmd_error(resp, "PSK31 encode failed"); return -1;
        }
        app_tx_enqueue(b.data, b.len);
        fbuf_free(&b);
        app_log_add(MODE_PSK31, LOG_TX, text, 0, 0, 0, "PSK31");
        return 0;
    }
    if (strcmp(action, "ax25_tx") == 0) {
        if (check_tx_allowed(resp) != 0) return -1;
        const char *src = json_string(root, "src", g_app.callsign);
        int src_ssid = json_int(root, "src_ssid", 0);
        const char *dst = json_string(root, "dst", "APRS");
        int dst_ssid = json_int(root, "dst_ssid", 0);
        const char *digis = json_string(root, "digis", "");
        const char *info = json_string(root, "info", "");
        FloatBuf b;
        fbuf_init(&b);
        if (ax25_prepare_tx(src, src_ssid, dst, dst_ssid, digis, info, &b) != 0) {
            fbuf_free(&b); cmd_error(resp, "AX.25 frame invalid"); return -1;
        }
        app_tx_enqueue(b.data, b.len);
        fbuf_free(&b);
        char summary[640];
        if (digis && digis[0]) {
            if (src_ssid) snprintf(summary, sizeof(summary), "%s-%d>%s-%d,%s:%s", src, src_ssid, dst, dst_ssid, digis, info);
            else snprintf(summary, sizeof(summary), "%s>%s-%d,%s:%s", src, dst, dst_ssid, digis, info);
        } else {
            if (src_ssid) snprintf(summary, sizeof(summary), "%s-%d>%s-%d:%s", src, src_ssid, dst, dst_ssid, info);
            else snprintf(summary, sizeof(summary), "%s>%s-%d:%s", src, dst, dst_ssid, info);
        }
        app_log_add(MODE_AX25, LOG_TX, summary, 0, 0, 0, "AX25");
        return 0;
    }
    if (strcmp(action, "sstv_test_tx") == 0) {
        if (check_tx_allowed(resp) != 0) return -1;
        const char *mode = json_string(root, "mode", g_app.sstv_mode);
        int w, h; float dur;
        sstv_mode_dims(mode, &w, &h, &dur);
        uint8_t *rgb = (uint8_t *)malloc((size_t)w * h * 3);
        if (!rgb) { cmd_error(resp, "out of memory"); return -1; }
        sstv_make_test_pattern(rgb, w, h);
        FloatBuf b;
        fbuf_init(&b);
        int rc = sstv_prepare_tx(mode, rgb, w, h, &b);
        free(rgb);
        if (rc != 0) { fbuf_free(&b); cmd_error(resp, "SSTV encode failed"); return -1; }
        app_tx_enqueue(b.data, b.len);
        fbuf_free(&b);
        char msg[128];
        snprintf(msg, sizeof(msg), "Transmitting %s test pattern (%.1f s)", mode, dur);
        app_log_add(MODE_SSTV, LOG_TX, msg, 0, 0, 0, mode);
        return 0;
    }
    if (strcmp(action, "freedv_mode") == 0) {
        const char *mode = json_string(root, "mode", "1600");
        int id = freedv_mode_from_string(mode);
        g_app.freedv_mode_id = id;
        freedv_reset(id);
        char msg[128];
        snprintf(msg, sizeof(msg), "Digital voice mode: %s", freedv_mode_name(id));
        app_log_add(MODE_FREEDV, LOG_INFO, msg, 0, 0, 0, freedv_mode_name(id));
        return 0;
    }
    if (strcmp(action, "freedv_test_tx") == 0) {
        if (check_tx_allowed(resp) != 0) return -1;
        int id = g_app.freedv_mode_id;
        if (freedv_queue_test_tx(id) != 0) { cmd_error(resp, "could not load or encode test speech"); return -1; }
        return 0;
    }
    if (strcmp(action, "freedv_ptt") == 0) {
        int on = json_bool(root, "on", 0);
        int id = json_int(root, "mode", g_app.freedv_mode_id);
        if (on && check_tx_allowed(resp) != 0) return -1;
        freedv_ptt_set(on != 0, id);
        return 0;
    }
    if (strcmp(action, "freedv_abort") == 0) {
        freedv_ptt_set(false, g_app.freedv_mode_id);
        app_tx_clear();
        return 0;
    }
    if (strcmp(action, "clear_log") == 0) {
        app_clear_log(mode_from_string(json_string(root, "mode", mode_id(g_app.mode))));
        return 0;
    }
    if (strcmp(action, "set_noise") == 0) {
        audio_loopback_set_noise((float)json_double(root, "value", 0.0));
        return 0;
    }
    if (strcmp(action, "rig_configure") == 0) {
        RigSnapshot rs;
        rig_get_snapshot(&rs);
        const char *host = json_string(root, "host", rs.host);
        int port = json_int(root, "port", rs.port);
        int enabled = json_bool(root, "enabled", rs.enabled);
        int split = json_bool(root, "split", rs.split);
        double off = json_double(root, "split_offset_khz", rs.split_offset_khz);
        const char *pm = json_string(root, "ptt_mode", rs.ptt_mode);
        const char *pp = json_string(root, "ptt_port", rs.ptt_port);
        int inv = json_bool(root, "ptt_invert", rs.ptt_invert);
        int tail = json_int(root, "ptt_tail_ms", rs.ptt_tail_ms);
        rig_configure(host, port, enabled, split, off, pm, pp, inv, tail);
        char msg[256];
        snprintf(msg, sizeof(msg), "Rig control %s: %s:%d, PTT %s%s", enabled ? "enabled" : "disabled", host, port, pm, split ? ", split on" : "");
        app_log_add(g_app.mode, LOG_INFO, msg, 0, 0, 0, "");
        return 0;
    }
    if (strcmp(action, "rig_test") == 0) {
        RigSnapshot rs;
        rig_get_snapshot(&rs);
        const char *host = json_string(root, "host", rs.host);
        int port = json_int(root, "port", rs.port);
        char info[200];
        if (rig_test_connection(host, port, info, sizeof(info)) != 0) {
            cmd_error(resp, info[0] ? info : "rigctld connection failed");
            return -1;
        }
        cJSON_AddStringToObject(resp, "info", info);
        return 0;
    }
    if (strcmp(action, "set_tx_armed") == 0) {
        int armed = json_bool(root, "armed", 0);
        app_set_tx_armed(armed);
        app_log_add(g_app.mode, LOG_INFO, armed ? "TX armed" : "TX disarmed - transmission stopped", 0, 0, 0, "");
        app_set_status(armed ? "TX armed" : "TX disarmed");
        return 0;
    }
    if (strcmp(action, "set_tx_safety") == 0) {
        int require_arm = json_bool(root, "require_arm", g_app.tx_require_arm);
        int watchdog = json_int(root, "watchdog_s", g_app.tx_watchdog_s);
        app_set_tx_safety(require_arm, watchdog);
        char msg[128];
        snprintf(msg, sizeof(msg), "TX safety: arming %s, watchdog %d s", require_arm ? "required" : "optional", g_app.tx_watchdog_s);
        app_log_add(g_app.mode, LOG_INFO, msg, 0, 0, 0, "");
        return 0;
    }
    if (strcmp(action, "vox_test_tone") == 0) {
        if (check_tx_allowed(resp) != 0) return -1;
        FloatBuf b;
        fbuf_init(&b);
        double phase = 0.0;
        int total = 3 * SR;
        int pos = 0, on = 1;
        while (pos < total) {
            int ns = (int)((on ? 0.35 : 0.15) * SR);
            if (pos + ns > total) ns = total - pos;
            if (fbuf_reserve(&b, b.len + ns) != 0) break;
            int ramp = SR / 100;
            if (ramp > ns / 2) ramp = ns / 2;
            for (int i = 0; i < ns; i++) {
                float v = 0.0f;
                if (on) {
                    float env = 1.0f;
                    if (i < ramp) env = (float)i / (float)ramp;
                    else if (i >= ns - ramp) env = (float)(ns - 1 - i) / (float)ramp;
                    v = 0.55f * env * (float)sin(phase);
                }
                b.data[b.len++] = v;
                phase += 2.0 * M_PI * 1000.0 / (double)SR;
                if (phase > 2.0 * M_PI) phase -= 2.0 * M_PI;
            }
            pos += ns;
            on = !on;
        }
        app_tx_enqueue(b.data, b.len);
        fbuf_free(&b);
        app_log_add(g_app.mode, LOG_TX, "VOX setup test tone (3 s pulsed 1 kHz)", 0, 0, 0, "VOX");
        return 0;
    }
    cmd_error(resp, "unknown action");
    return -1;
}

static cJSON *build_log_json(ModeId m) {
    cJSON *arr = cJSON_CreateArray();
    if (m < 0 || m >= MODE_COUNT) return arr;
    ModeLog *l = &g_app.logs[m];
    EnterCriticalSection(&l->lock);
    int start = (l->head - l->count + LOG_CAP) % LOG_CAP;
    for (int i = 0; i < l->count; i++) {
        LogEntry *e = &l->entries[(start + i) % LOG_CAP];
        cJSON *en = cJSON_CreateObject();
        cJSON_AddNumberToObject(en, "id", e->id);
        cJSON_AddStringToObject(en, "time", e->time);
        cJSON_AddNumberToObject(en, "kind", e->kind);
        cJSON_AddNumberToObject(en, "snr", e->snr);
        cJSON_AddNumberToObject(en, "dt", e->dt);
        cJSON_AddNumberToObject(en, "df", e->df);
        cJSON_AddStringToObject(en, "extra", e->extra);
        cJSON_AddStringToObject(en, "text", e->text);
        cJSON_AddItemToArray(arr, en);
    }
    LeaveCriticalSection(&l->lock);
    return arr;
}

static cJSON *build_state_json(void) {
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "version", SD_VERSION);
    cJSON_AddStringToObject(root, "mode", mode_id(g_app.mode));
    cJSON_AddStringToObject(root, "mode_label", mode_label(g_app.mode));
    cJSON_AddStringToObject(root, "callsign", g_app.callsign);
    cJSON_AddStringToObject(root, "grid", g_app.grid);
    cJSON_AddNumberToObject(root, "dial", g_app.dial_mhz);
    cJSON *audio = cJSON_CreateObject();
    AudioState *a = &g_app.audio;
    EnterCriticalSection(&a->lock);
    cJSON_AddNumberToObject(audio, "in_dev", a->in_dev);
    cJSON_AddNumberToObject(audio, "out_dev", a->out_dev);
    cJSON_AddNumberToObject(audio, "in_count", a->in_count);
    cJSON_AddNumberToObject(audio, "out_count", a->out_count);
    cJSON_AddNumberToObject(audio, "loop_noise", a->loop_noise);
    cJSON_AddBoolToObject(audio, "hw_in", a->hw_in_open);
    cJSON_AddBoolToObject(audio, "hw_out", a->hw_out_open);
    cJSON_AddNumberToObject(audio, "backend", a->backend);
    cJSON_AddStringToObject(audio, "backend_name", a->backend_name);
    cJSON_AddNumberToObject(audio, "dev_version", a->dev_version);
    cJSON_AddNumberToObject(audio, "in_gain_db", a->in_gain_db);
    cJSON_AddNumberToObject(audio, "out_gain_db", a->out_gain_db);
    cJSON_AddBoolToObject(audio, "agc_enabled", a->agc_enabled);
    cJSON_AddNumberToObject(audio, "agc_target_db", a->agc_target_db);
    cJSON_AddNumberToObject(audio, "agc_max_gain_db", a->agc_max_gain_db);
    cJSON_AddBoolToObject(audio, "limiter_enabled", a->limiter_enabled);
    cJSON_AddNumberToObject(audio, "limiter_ceiling_db", a->limiter_ceiling_db);
    cJSON_AddBoolToObject(audio, "bp_enabled", a->bp_enabled);
    cJSON_AddNumberToObject(audio, "bp_low_hz", a->bp_low_hz);
    cJSON_AddNumberToObject(audio, "bp_high_hz", a->bp_high_hz);
    cJSON_AddBoolToObject(audio, "notch_enabled", a->notch_enabled);
    cJSON_AddNumberToObject(audio, "notch_freq_hz", a->notch_freq_hz);
    cJSON_AddNumberToObject(audio, "notch_q", a->notch_q);
    cJSON_AddBoolToObject(audio, "nr_enabled", a->nr_enabled);
    cJSON_AddNumberToObject(audio, "nr_strength", a->nr_strength);
    cJSON_AddNumberToObject(audio, "smeter_offset_db", a->smeter_offset_db);
    cJSON_AddBoolToObject(audio, "dual_enabled", a->dual_enabled);
    cJSON_AddNumberToObject(audio, "slice_b_offset_hz", a->slice_b_offset_hz);
    cJSON_AddNumberToObject(audio, "slice_b_width_hz", a->slice_b_width_hz);
    cJSON_AddNumberToObject(audio, "slice_b_monitor_gain", a->slice_b_monitor_gain);
    cJSON_AddBoolToObject(audio, "iq_enabled", a->iq_enabled);
    cJSON_AddNumberToObject(audio, "iq_sideband", a->iq_sideband);
    cJSON_AddNumberToObject(audio, "iq_offset_hz", a->iq_offset_hz);
    cJSON_AddNumberToObject(audio, "rx_db", a->rx_db);
    cJSON_AddNumberToObject(audio, "rx_peak_db", a->rx_peak_db);
    cJSON_AddNumberToObject(audio, "tx_db", a->tx_db);
    cJSON_AddNumberToObject(audio, "tx_peak_db", a->tx_peak_db);
    cJSON_AddNumberToObject(audio, "out_db", a->out_db);
    cJSON_AddNumberToObject(audio, "out_peak_db", a->out_peak_db);
    cJSON_AddNumberToObject(audio, "rx_dbm", a->rx_db - 55.0f + a->smeter_offset_db);
    cJSON_AddNumberToObject(audio, "slice_a_db", a->slice_a_db);
    cJSON_AddNumberToObject(audio, "slice_b_db", a->slice_b_db);
    cJSON_AddBoolToObject(audio, "rec_active", audio_rec_active());
    cJSON_AddNumberToObject(audio, "rec_seconds", audio_rec_seconds());
    cJSON_AddBoolToObject(audio, "rec_has_data", audio_rec_has_data());
    cJSON *in_names = cJSON_CreateArray();
    for (int i = 0; i < a->in_count; i++) cJSON_AddItemToArray(in_names, cJSON_CreateString(a->in_names[i]));
    cJSON *out_names = cJSON_CreateArray();
    for (int i = 0; i < a->out_count; i++) cJSON_AddItemToArray(out_names, cJSON_CreateString(a->out_names[i]));
    LeaveCriticalSection(&a->lock);
    cJSON_AddItemToObject(audio, "in_names", in_names);
    cJSON_AddItemToObject(audio, "out_names", out_names);
    cJSON_AddItemToObject(root, "audio", audio);
    cJSON *spec = cJSON_CreateObject();
    EnterCriticalSection(&g_app.spectrum_lock);
    cJSON_AddNumberToObject(spec, "fft_size", g_app.spec_fft_size);
    cJSON_AddNumberToObject(spec, "avg", g_app.spec_avg);
    cJSON_AddNumberToObject(spec, "span_hz", g_app.spec_span_hz);
    LeaveCriticalSection(&g_app.spectrum_lock);
    cJSON_AddItemToObject(root, "spectrum", spec);
    cJSON *sstv = cJSON_CreateObject();
    EnterCriticalSection(&g_app.sstv_lock);
    cJSON_AddStringToObject(sstv, "mode", g_app.sstv_mode);
    cJSON_AddNumberToObject(sstv, "version", g_app.sstv_version);
    cJSON_AddNumberToObject(sstv, "width", g_app.sstv_w);
    cJSON_AddNumberToObject(sstv, "height", g_app.sstv_h);
    cJSON_AddNumberToObject(sstv, "progress", g_app.sstv_progress);
    LeaveCriticalSection(&g_app.sstv_lock);
    cJSON_AddItemToObject(root, "sstv", sstv);
    cJSON *fdv = cJSON_CreateObject();
    cJSON_AddNumberToObject(fdv, "mode_id", g_app.freedv_mode_id);
    cJSON_AddStringToObject(fdv, "mode_name", freedv_mode_name(g_app.freedv_mode_id));
    cJSON_AddNumberToObject(fdv, "sync", g_app.freedv_sync);
    cJSON_AddNumberToObject(fdv, "snr", g_app.freedv_snr);
    cJSON_AddItemToObject(root, "freedv", fdv);
    cJSON *kiss = cJSON_CreateObject();
    cJSON_AddNumberToObject(kiss, "port", kiss_port());
    cJSON_AddNumberToObject(kiss, "clients", g_app.kiss_clients);
    cJSON_AddNumberToObject(kiss, "rx", g_app.kiss_rx_frames);
    cJSON_AddNumberToObject(kiss, "tx", g_app.kiss_tx_frames);
    cJSON_AddItemToObject(root, "kiss", kiss);
    RigSnapshot rs;
    rig_get_snapshot(&rs);
    cJSON *rig = cJSON_CreateObject();
    cJSON_AddBoolToObject(rig, "enabled", rs.enabled);
    cJSON_AddBoolToObject(rig, "connected", rs.connected);
    cJSON_AddStringToObject(rig, "host", rs.host);
    cJSON_AddNumberToObject(rig, "port", rs.port);
    cJSON_AddBoolToObject(rig, "split", rs.split);
    cJSON_AddNumberToObject(rig, "split_offset_khz", rs.split_offset_khz);
    cJSON_AddStringToObject(rig, "ptt_mode", rs.ptt_mode);
    cJSON_AddStringToObject(rig, "ptt_port", rs.ptt_port);
    cJSON_AddBoolToObject(rig, "ptt_invert", rs.ptt_invert);
    cJSON_AddNumberToObject(rig, "ptt_tail_ms", rs.ptt_tail_ms);
    cJSON_AddNumberToObject(rig, "freq_hz", rs.freq_hz);
    cJSON_AddNumberToObject(rig, "tx_freq_hz", rs.tx_freq_hz);
    cJSON_AddStringToObject(rig, "mode", rs.mode);
    cJSON_AddBoolToObject(rig, "ptt", rs.ptt);
    cJSON_AddNumberToObject(rig, "power", rs.power);
    cJSON_AddNumberToObject(rig, "swr", rs.swr);
    cJSON_AddNumberToObject(rig, "alc", rs.alc);
    cJSON_AddBoolToObject(rig, "has_power", rs.has_power);
    cJSON_AddBoolToObject(rig, "has_swr", rs.has_swr);
    cJSON_AddBoolToObject(rig, "has_alc", rs.has_alc);
    cJSON_AddBoolToObject(rig, "hw_ready", rs.hw_ready);
    cJSON_AddStringToObject(rig, "rig_name", rs.rig_name);
    cJSON_AddStringToObject(rig, "error", rs.error);
    cJSON_AddItemToObject(root, "rig", rig);
    add_ftx_json(root);
    cJSON_AddItemToObject(root, "qso", qso_build_json());
    cJSON *safety = cJSON_CreateObject();
    cJSON_AddBoolToObject(safety, "armed", g_app.tx_armed);
    cJSON_AddBoolToObject(safety, "require_arm", g_app.tx_require_arm);
    cJSON_AddNumberToObject(safety, "watchdog_s", g_app.tx_watchdog_s);
    cJSON_AddBoolToObject(safety, "tripped", g_app.tx_tripped);
    cJSON_AddItemToObject(root, "safety", safety);
    cJSON_AddStringToObject(root, "status", g_app.status_msg);
    return root;
}

static int handle_sstv_tx_upload(SOCKET s, const char *query, const uint8_t *body, int body_len) {
    char mode[32], qw[16], qh[16];
    query_get(query, "mode", mode, sizeof(mode));
    query_get(query, "w", qw, sizeof(qw));
    query_get(query, "h", qh, sizeof(qh));
    if (!mode[0]) snprintf(mode, sizeof(mode), "%s", g_app.sstv_mode);
    int mw, mh; float dur;
    sstv_mode_dims(mode, &mw, &mh, &dur);
    int w = atoi(qw), h = atoi(qh);
    if (w <= 0 || h <= 0) { w = mw; h = mh; }
    if (body_len != w * h * 3) {
        if (body_len == mw * mh * 3) { w = mw; h = mh; }
        else {
            cJSON *r = cJSON_CreateObject();
            cJSON_AddBoolToObject(r, "ok", 0);
            cJSON_AddStringToObject(r, "error", "RGB byte count does not match width*height*3");
            send_json(s, r); cJSON_Delete(r); return -1;
        }
    }
    char txerr[160];
    if (app_tx_allowed(txerr, sizeof(txerr)) != 0) {
        cJSON *r = cJSON_CreateObject();
        cJSON_AddBoolToObject(r, "ok", 0);
        cJSON_AddStringToObject(r, "error", txerr);
        send_json(s, r); cJSON_Delete(r); return -1;
    }
    FloatBuf b;
    fbuf_init(&b);
    if (sstv_prepare_tx(mode, body, w, h, &b) != 0) {
        fbuf_free(&b);
        cJSON *r = cJSON_CreateObject();
        cJSON_AddBoolToObject(r, "ok", 0);
        cJSON_AddStringToObject(r, "error", "SSTV encode failed");
        send_json(s, r); cJSON_Delete(r); return -1;
    }
    app_tx_enqueue(b.data, b.len);
    fbuf_free(&b);
    char msg[128];
    snprintf(msg, sizeof(msg), "Transmitting %s image (%.1f s)", mode, dur);
    app_log_add(MODE_SSTV, LOG_TX, msg, 0, 0, 0, mode);
    cJSON *r = cJSON_CreateObject();
    cJSON_AddBoolToObject(r, "ok", 1);
    cJSON_AddNumberToObject(r, "duration_s", dur);
    send_json(s, r); cJSON_Delete(r);
    return 0;
}

static int decode_audio_buffer(ModeId mode, const float *data, int len, const char *query, int *count_out, char *info, int info_sz) {
    if (count_out) *count_out = 0;
    if (info && info_sz > 0) info[0] = '\0';
    int count = 0;
    if (mode == MODE_FT8 || mode == MODE_FT4) {
        count = ftx_decode_offline(data, len, mode == MODE_FT4, 1);
        if (info) snprintf(info, info_sz, "Decoded WAV: %d %s message(s)", count, mode == MODE_FT4 ? "FT4" : "FT8");
    } else if (mode == MODE_WSPR) {
        count = wspr_decode_offline(data, len, 1);
        if (info) snprintf(info, info_sz, "Decoded WAV: %d WSPR spot(s)", count);
    } else if (mode == MODE_SSTV) {
        count = sstv_decode_offline(data, len, 1) == 0 ? 1 : 0;
        if (info) snprintf(info, info_sz, "Decoded SSTV WAV: %s", count ? "image received" : "no image");
    } else if (mode == MODE_RTTY) {
        char baud_s[16] = "", shift_s[16] = "", mark_s[16] = "", rev_s[16] = "";
        if (query) {
            query_get(query, "baud", baud_s, sizeof(baud_s));
            query_get(query, "shift", shift_s, sizeof(shift_s));
            query_get(query, "mark", mark_s, sizeof(mark_s));
            query_get(query, "reverse", rev_s, sizeof(rev_s));
        }
        rtty_configure(baud_s[0] ? (float)atof(baud_s) : 45.45f, shift_s[0] ? (float)atof(shift_s) : 170.0f,
                       mark_s[0] ? (float)atof(mark_s) : 2125.0f, atoi(rev_s) != 0);
        rtty_reset();
        rtty_feed(data, len);
        float zeros[SR / 2]; memset(zeros, 0, sizeof(zeros));
        rtty_feed(zeros, SR / 2);
        count = 1;
        if (info) snprintf(info, info_sz, "Decoded RTTY WAV");
    } else if (mode == MODE_CW) {
        char wpm_s[16] = "", tone_s[16] = "";
        if (query) {
            query_get(query, "wpm", wpm_s, sizeof(wpm_s));
            query_get(query, "tone", tone_s, sizeof(tone_s));
        }
        cw_configure(wpm_s[0] ? (float)atof(wpm_s) : 25.0f, tone_s[0] ? (float)atof(tone_s) : 700.0f);
        cw_reset();
        cw_feed(data, len);
        float *zeros = (float *)calloc((size_t)(SR * 3 / 2), sizeof(float));
        if (zeros) { cw_feed(zeros, SR * 3 / 2); free(zeros); }
        count = 1;
        if (info) snprintf(info, info_sz, "Decoded CW WAV");
    } else if (mode == MODE_PSK31) {
        char tone_s[16] = "";
        if (query) query_get(query, "tone", tone_s, sizeof(tone_s));
        psk31_configure(tone_s[0] ? (float)atof(tone_s) : 1000.0f);
        psk31_reset();
        psk31_feed(data, len);
        float *zeros = (float *)calloc((size_t)SR, sizeof(float));
        if (zeros) { psk31_feed(zeros, SR); free(zeros); }
        count = 1;
        if (info) snprintf(info, info_sz, "Decoded PSK31 WAV");
    } else if (mode == MODE_AX25) {
        ax25_reset();
        ax25_feed(data, len);
        count = 1;
        if (info) snprintf(info, info_sz, "Decoded AX.25 WAV");
    } else {
        if (info) snprintf(info, info_sz, "WAV decode is not available for this mode");
        return -1;
    }
    if (count_out) *count_out = count;
    return 0;
}

static int handle_wav_upload(SOCKET s, const char *query, const uint8_t *body, int body_len) {
    WavData w;
    if (wav_load_mem(body, body_len, &w) != 0) {
        cJSON *r = cJSON_CreateObject();
        cJSON_AddBoolToObject(r, "ok", 0);
        cJSON_AddStringToObject(r, "error", "Could not parse WAV file");
        send_json(s, r); cJSON_Delete(r); return -1;
    }
    FloatBuf x;
    fbuf_init(&x);
    if (w.sample_rate == 16000) fbuf_append(&x, w.samples, w.n_samples);
    else resample_linear(w.samples, w.n_samples, w.sample_rate, 16000, &x);
    wav_free(&w);
    char mode_s[32];
    query_get(query, "mode", mode_s, sizeof(mode_s));
    ModeId mode = mode_s[0] ? mode_from_string(mode_s) : g_app.mode;
    int count = 0;
    char info[256] = "";
    int rc = decode_audio_buffer(mode, x.data, x.len, query, &count, info, sizeof(info));
    fbuf_free(&x);
    if (rc != 0) {
        cJSON *r = cJSON_CreateObject();
        cJSON_AddBoolToObject(r, "ok", 0);
        cJSON_AddStringToObject(r, "error", info[0] ? info : "WAV decode failed");
        send_json(s, r); cJSON_Delete(r); return -1;
    }
    app_log_add(mode, LOG_INFO, info, 0, 0, 0, "WAV");
    cJSON *r = cJSON_CreateObject();
    cJSON_AddBoolToObject(r, "ok", 1);
    cJSON_AddNumberToObject(r, "count", count);
    cJSON_AddStringToObject(r, "info", info);
    send_json(s, r); cJSON_Delete(r);
    return 0;
}

static int handle_rec_decode(SOCKET s, const char *query) {
    FloatBuf rec;
    fbuf_init(&rec);
    if (audio_rec_copy(&rec) != 0 || rec.len <= 0) {
        fbuf_free(&rec);
        cJSON *r = cJSON_CreateObject();
        cJSON_AddBoolToObject(r, "ok", 0);
        cJSON_AddStringToObject(r, "error", "No RX recording available");
        send_json(s, r); cJSON_Delete(r); return -1;
    }
    char mode_s[32];
    query_get(query, "mode", mode_s, sizeof(mode_s));
    ModeId mode = mode_s[0] ? mode_from_string(mode_s) : g_app.mode;
    int count = 0;
    char info[256] = "";
    int rc = decode_audio_buffer(mode, rec.data, rec.len, query, &count, info, sizeof(info));
    fbuf_free(&rec);
    if (rc != 0) {
        cJSON *r = cJSON_CreateObject();
        cJSON_AddBoolToObject(r, "ok", 0);
        cJSON_AddStringToObject(r, "error", info[0] ? info : "Recording decode failed");
        send_json(s, r); cJSON_Delete(r); return -1;
    }
    app_log_add(mode, LOG_INFO, info, 0, 0, 0, "REC");
    cJSON *r = cJSON_CreateObject();
    cJSON_AddBoolToObject(r, "ok", 1);
    cJSON_AddNumberToObject(r, "count", count);
    cJSON_AddStringToObject(r, "info", info);
    send_json(s, r); cJSON_Delete(r);
    return 0;
}

typedef struct {
    ModeId mode;
} SelftestJob;

static DWORD WINAPI selftest_thread_proc(LPVOID arg) {
    ModeId m = (ModeId)(intptr_t)arg;
    char msg[128];
    snprintf(msg, sizeof(msg), "Running %s loopback self-test...", mode_label(m));
    app_log_add(m, LOG_INFO, msg, 0, 0, 0, "");
    switch (m) {
        case MODE_FT8: ftx_selftest(false); break;
        case MODE_FT4: ftx_selftest(true); break;
        case MODE_WSPR: wspr_selftest(); break;
        case MODE_RTTY: rtty_selftest(); break;
        case MODE_CW: cw_selftest(); break;
        case MODE_PSK31: psk31_selftest(); break;
        case MODE_SSTV: sstv_selftest(g_app.sstv_mode); break;
        case MODE_AX25: ax25_selftest(); break;
        case MODE_FREEDV: freedv_selftest(g_app.freedv_mode_id); break;
        default: break;
    }
    return 0;
}

static void handle_http(SOCKET s, int *closed) {
    *closed = 0;
    char *req = (char *)calloc(1, 32768);
    if (!req) return;
    int req_len = 0;
    int header_end = -1;
    while (req_len < 32767) {
        int n = recv(s, req + req_len, 32767 - req_len, 0);
        if (n <= 0) break;
        req_len += n;
        req[req_len] = '\0';
        char *p = strstr(req, "\r\n\r\n");
        if (p) { header_end = (int)(p - req) + 4; break; }
    }
    if (header_end < 0) { free(req); return; }
    char method[16] = {0}, target[1024] = {0};
    sscanf(req, "%15s %1023s", method, target);
    char *path = target;
    char *query = strchr(target, '?');
    if (query) { *query = '\0'; query++; }
    int content_length = 0;
    char *hdr = req;
    char *hdr_end = req + header_end;
    while (hdr < hdr_end) {
        char *line = hdr;
        char *eol = strstr(line, "\r\n");
        if (!eol || eol > hdr_end || eol == line) break;
        if (_strnicmp(line, "Content-Length:", 15) == 0) content_length = atoi(line + 15);
        hdr = eol + 2;
    }
    int max_body = 2 * 1024 * 1024;
    if (strcmp(path, "/api/wav") == 0) max_body = 16 * 1024 * 1024;
    if (strcmp(path, "/api/sstv/tx") == 0) max_body = 2 * 1024 * 1024;
    if (content_length < 0 || content_length > max_body) {
        send_response(s, 413, "Payload Too Large", "application/json", "{\"ok\":false,\"error\":\"payload too large\"}", 41, NULL);
        free(req); return;
    }
    uint8_t *body = NULL;
    if (content_length > 0) {
        body = (uint8_t *)malloc((size_t)content_length + 1);
        if (!body) { free(req); return; }
        int have = req_len - header_end;
        if (have > content_length) have = content_length;
        memcpy(body, req + header_end, (size_t)have);
        while (have < content_length) {
            int n = recv(s, (char *)body + have, content_length - have, 0);
            if (n <= 0) break;
            have += n;
        }
        body[have] = 0;
        if (have < content_length) content_length = have;
    }
    free(req);

    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/events") == 0) {
        const char *hdr_sse =
            "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nCache-Control: no-cache\r\n"
            "Connection: keep-alive\r\nAccess-Control-Allow-Origin: *\r\n\r\n";
        send_all(s, hdr_sse, (int)strlen(hdr_sse));
        DWORD timeout = 200;
        setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&timeout, sizeof(timeout));
        int idx = -1;
        EnterCriticalSection(&g_sse_lock);
        for (int i = 0; i < SSE_MAX; i++) {
            if (!g_sse_alive[i]) {
                g_sse[i] = s;
                g_sse_alive[i] = 1;
                g_sse_count++;
                idx = i;
                break;
            }
        }
        LeaveCriticalSection(&g_sse_lock);
        if (idx < 0) {
            const char *err = "data: {\"type\":\"error\",\"error\":\"too many clients\"}\n\n";
            send_all(s, err, (int)strlen(err));
            closesocket(s);
            *closed = 1;
            free(body);
            return;
        }
        const char *hello = "data: {\"type\":\"hello\",\"version\":\"" SD_VERSION "\"}\n\n";
        send_all(s, hello, (int)strlen(hello));
        while (g_running && g_sse_alive[idx]) {
            if (WaitForSingleObject(g_stop_evt, 500) != WAIT_TIMEOUT) break;
        }
        EnterCriticalSection(&g_sse_lock);
        if (g_sse_alive[idx]) sse_remove_locked(idx);
        LeaveCriticalSection(&g_sse_lock);
        *closed = 1;
        free(body);
        return;
    }

    if (strcmp(method, "GET") == 0) {
        if (strcmp(path, "/") == 0 || strcmp(path, "/index.html") == 0) {
            send_response(s, 200, "OK", "text/html; charset=utf-8", asset_index_html, (int)asset_index_html_len, NULL);
        } else if (strcmp(path, "/style.css") == 0) {
            send_response(s, 200, "OK", "text/css; charset=utf-8", asset_style_css, (int)asset_style_css_len, NULL);
        } else if (strcmp(path, "/app.js") == 0) {
            send_response(s, 200, "OK", "application/javascript; charset=utf-8", asset_app_js, (int)asset_app_js_len, NULL);
        } else if (strcmp(path, "/favicon.ico") == 0) {
            send_response(s, 204, "No Content", "image/x-icon", NULL, 0, NULL);
        } else if (strcmp(path, "/api/state") == 0) {
            cJSON *st = build_state_json();
            send_json(s, st);
            cJSON_Delete(st);
        } else if (strcmp(path, "/api/qso") == 0) {
            cJSON *q = qso_build_json();
            send_json(s, q);
            cJSON_Delete(q);
        } else if (strcmp(path, "/api/band") == 0) {
            cJSON *b = qso_build_band_json();
            send_json(s, b);
            cJSON_Delete(b);
        } else if (strcmp(path, "/api/adif") == 0) {
            char *adif = NULL; int alen = 0;
            if (qso_adif_read(&adif, &alen) == 0 && adif) {
                send_response(s, 200, "OK", "text/plain; charset=utf-8", adif, alen,
                              "Content-Disposition: attachment; filename=\"signaldeck_qso.adi\"\r\n");
                free(adif);
            } else {
                send_response(s, 500, "Internal Server Error", "application/json", "{\"ok\":false,\"error\":\"adif unavailable\"}", 39, NULL);
            }
        } else if (strcmp(path, "/api/log") == 0) {
            char mode_s[32];
            query_get(query, "mode", mode_s, sizeof(mode_s));
            ModeId m = mode_s[0] ? mode_from_string(mode_s) : g_app.mode;
            cJSON *arr = build_log_json(m);
            send_json(s, arr);
            cJSON_Delete(arr);
        } else if (strcmp(path, "/api/sstv/image") == 0) {
            EnterCriticalSection(&g_app.sstv_lock);
            int w = g_app.sstv_w, h = g_app.sstv_h, ver = g_app.sstv_version;
            uint8_t *copy = NULL;
            if (g_app.sstv_img && w > 0 && h > 0) {
                size_t sz = (size_t)w * h * 3;
                copy = (uint8_t *)malloc(sz);
                if (copy) memcpy(copy, g_app.sstv_img, sz);
            }
            LeaveCriticalSection(&g_app.sstv_lock);
            if (!copy) {
                send_response(s, 404, "Not Found", "application/json", "{\"ok\":false,\"error\":\"no image\"}", 30, NULL);
            } else {
                char extra[256];
                snprintf(extra, sizeof(extra), "X-Width: %d\r\nX-Height: %d\r\nX-Version: %d\r\nX-Mode: %s\r\nAccess-Control-Allow-Origin: *\r\n",
                         w, h, ver, g_app.sstv_mode);
                send_response(s, 200, "OK", "application/octet-stream", copy, w * h * 3, extra);
                free(copy);
            }
        } else if (strcmp(path, "/api/rec.wav") == 0) {
            uint8_t *wav = NULL; int len = 0;
            if (audio_rec_get_wav(&wav, &len) == 0 && wav) {
                send_response(s, 200, "OK", "audio/wav", wav, len,
                              "Content-Disposition: attachment; filename=\"signaldeck_rx_recording.wav\"\r\n");
                free(wav);
            } else {
                send_response(s, 404, "Not Found", "application/json", "{\"ok\":false,\"error\":\"no recording\"}", 33, NULL);
            }
        } else if (strcmp(path, "/api/rx_wav") == 0) {
            uint8_t *wav = NULL; int len = 0;
            if (freedv_get_last_rx_wav(&wav, &len) == 0 && wav) {
                send_response(s, 200, "OK", "audio/wav", wav, len,
                              "Content-Disposition: attachment; filename=\"signaldeck_rx.wav\"\r\n");
                free(wav);
            } else {
                send_response(s, 404, "Not Found", "application/json", "{\"ok\":false,\"error\":\"no decoded audio\"}", 37, NULL);
            }
        } else {
            send_response(s, 404, "Not Found", "text/plain", "Not found", 9, NULL);
        }
        free(body);
        return;
    }

    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/command") == 0) {
        cJSON *root = cJSON_ParseWithLength((const char *)body, content_length);
        if (!root) {
            send_response(s, 400, "Bad Request", "application/json", "{\"ok\":false,\"error\":\"invalid JSON\"}", 35, NULL);
            free(body); return;
        }
        cJSON *resp = cJSON_CreateObject();
        cJSON_AddBoolToObject(resp, "ok", 1);
        handle_command(root, resp);
        send_json(s, resp);
        cJSON_Delete(resp);
        cJSON_Delete(root);
        free(body);
        return;
    }
    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/sstv/tx") == 0) {
        handle_sstv_tx_upload(s, query, body, content_length);
        free(body);
        return;
    }
    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/wav") == 0) {
        handle_wav_upload(s, query, body, content_length);
        free(body);
        return;
    }
    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/rec/decode") == 0) {
        handle_rec_decode(s, query);
        free(body);
        return;
    }
    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/quit") == 0) {
        g_app.quit_requested = 1;
        send_response(s, 200, "OK", "application/json", "{\"ok\":true}", 11, NULL);
        free(body);
        return;
    }
    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/selftest") == 0) {
        cJSON *root = cJSON_ParseWithLength((const char *)body, content_length);
        ModeId m = g_app.mode;
        if (root) {
            m = mode_from_string(json_string(root, "mode", mode_id(g_app.mode)));
            cJSON_Delete(root);
        }
        HANDLE th = CreateThread(NULL, 0, selftest_thread_proc, (LPVOID)(intptr_t)m, 0, NULL);
        if (th) CloseHandle(th);
        cJSON *resp = cJSON_CreateObject();
        cJSON_AddBoolToObject(resp, "ok", 1);
        send_json(s, resp);
        cJSON_Delete(resp);
        free(body);
        return;
    }
    send_response(s, 404, "Not Found", "application/json", "{\"ok\":false,\"error\":\"not found\"}", 32, NULL);
    free(body);
}

static DWORD WINAPI client_thread_proc(LPVOID arg) {
    SOCKET s = (SOCKET)(intptr_t)arg;
    int closed = 0;
    handle_http(s, &closed);
    if (!closed) closesocket(s);
    return 0;
}

static DWORD WINAPI accept_thread_proc(LPVOID arg) {
    (void)arg;
    while (g_running) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(g_listen, &rfds);
        struct timeval tv = {0, 200000};
        int rc = select((int)(g_listen + 1), &rfds, NULL, NULL, &tv);
        if (rc <= 0) continue;
        SOCKET c = accept(g_listen, NULL, NULL);
        if (c == INVALID_SOCKET) continue;
        DWORD timeout = 150;
        setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, (const char *)&timeout, sizeof(timeout));
        setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, (const char *)&timeout, sizeof(timeout));
        HANDLE th = CreateThread(NULL, 0, client_thread_proc, (LPVOID)(intptr_t)c, 0, NULL);
        if (th) CloseHandle(th);
        else closesocket(c);
    }
    return 0;
}

int server_start(int port) {
    if (!g_wsa) {
        WSADATA wsa;
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return -1;
        g_wsa = true;
    }
    InitializeCriticalSection(&g_sse_lock);
    for (int i = 0; i < SSE_MAX; i++) { g_sse[i] = INVALID_SOCKET; g_sse_alive[i] = 0; }
    g_stop_evt = CreateEventA(NULL, TRUE, FALSE, NULL);
    g_running = 1;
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
        if (bind(s, (struct sockaddr *)&addr, sizeof(addr)) == 0 && listen(s, 16) == 0) {
            g_listen = s;
            g_port = tryp;
            bound = tryp;
            break;
        }
        closesocket(s);
    }
    if (bound < 0) { g_running = 0; return -1; }
    g_server_thread = CreateThread(NULL, 0, accept_thread_proc, NULL, 0, NULL);
    g_bcast_thread = CreateThread(NULL, 0, broadcast_thread_proc, NULL, 0, NULL);
    return 0;
}

void server_stop(void) {
    if (!g_running) return;
    g_running = 0;
    if (g_stop_evt) SetEvent(g_stop_evt);
    if (g_listen != INVALID_SOCKET) { closesocket(g_listen); g_listen = INVALID_SOCKET; }
    if (g_server_thread) { WaitForSingleObject(g_server_thread, 2000); CloseHandle(g_server_thread); g_server_thread = NULL; }
    if (g_bcast_thread) { WaitForSingleObject(g_bcast_thread, 2000); CloseHandle(g_bcast_thread); g_bcast_thread = NULL; }
    EnterCriticalSection(&g_sse_lock);
    for (int i = 0; i < SSE_MAX; i++) {
        if (g_sse_alive[i]) sse_remove_locked(i);
    }
    LeaveCriticalSection(&g_sse_lock);
    if (g_stop_evt) { CloseHandle(g_stop_evt); g_stop_evt = NULL; }
    if (g_wsa) { WSACleanup(); g_wsa = false; }
}

int server_port(void) { return g_port; }
