#include "app.h"
#include <stdarg.h>

App g_app;

static const char *kModeId[MODE_COUNT] = {
    "ft8", "ft4", "wspr", "rtty", "cw", "psk31", "sstv", "ax25", "freedv"
};
static const char *kModeLabel[MODE_COUNT] = {
    "FT8", "FT4", "WSPR", "RTTY", "CW / CE", "PSK31", "SSTV", "AX.25 / APRS", "FreeDV"
};

const char *mode_id(ModeId m) {
    if (m < 0 || m >= MODE_COUNT) return "ft8";
    return kModeId[m];
}

const char *mode_label(ModeId m) {
    if (m < 0 || m >= MODE_COUNT) return "FT8";
    return kModeLabel[m];
}

ModeId mode_from_string(const char *s) {
    if (!s) return MODE_FT8;
    for (int i = 0; i < MODE_COUNT; i++) {
        if (_stricmp(s, kModeId[i]) == 0) return (ModeId)i;
    }
    if (_stricmp(s, "ce") == 0 || _stricmp(s, "morse") == 0) return MODE_CW;
    if (_stricmp(s, "aprs") == 0) return MODE_AX25;
    if (_stricmp(s, "voice") == 0 || _stricmp(s, "codec2") == 0) return MODE_FREEDV;
    return MODE_FT8;
}

static void log_init(ModeLog *l) {
    InitializeCriticalSection(&l->lock);
    l->head = 0;
    l->count = 0;
    l->next_id = 1;
}

void app_init_state(void) {
    memset(&g_app, 0, sizeof(g_app));
    InitializeCriticalSection(&g_app.lock);
    InitializeCriticalSection(&g_app.audio.lock);
    InitializeCriticalSection(&g_app.spectrum_lock);
    InitializeCriticalSection(&g_app.sstv_lock);
    for (int i = 0; i < MODE_COUNT; i++) log_init(&g_app.logs[i]);
    g_app.mode = MODE_FT8;
    g_app.port = 8787;
    strcpy(g_app.callsign, "MM3NR");
    strcpy(g_app.grid, "IO86");
    g_app.dial_mhz = 14.074;
    g_app.freedv_mode_id = 0;
    g_app.audio.in_dev = -2;
    g_app.audio.out_dev = -1;
    g_app.audio.loop_noise = 0.0f;
    strcpy(g_app.sstv_mode, "martin_m1");
    strcpy(g_app.status_msg, "Ready");
    g_app.tx_armed = 0;
    g_app.tx_require_arm = 1;
    g_app.tx_watchdog_s = 180;
    g_app.tx_tripped = 0;
    g_app.spec_fft_size = SPECTRUM_FFT;
    g_app.spec_avg = 1;
    g_app.spec_span_hz = 3000.0f;
    qso_init();
    app_reset_mode(g_app.mode);
}

int app_tx_allowed(char *err, int err_sz) {
    if (err && err_sz > 0) err[0] = '\0';
    if (g_app.tx_tripped) {
        if (err) snprintf(err, err_sz, "TX watchdog tripped - re-arm TX to continue");
        return -1;
    }
    if (g_app.tx_require_arm && !g_app.tx_armed) {
        if (err) snprintf(err, err_sz, "TX is not armed - click ARM TX first");
        return -1;
    }
    return rig_tx_ready(err, err_sz);
}

void app_set_tx_armed(int armed) {
    g_app.tx_armed = armed ? 1 : 0;
    if (armed) {
        g_app.tx_tripped = 0;
    } else {
        app_tx_clear();
        if (g_app.freedv_ptt) freedv_ptt_set(false, g_app.freedv_mode_id);
    }
}

void app_set_tx_safety(int require_arm, int watchdog_s) {
    g_app.tx_require_arm = require_arm ? 1 : 0;
    if (watchdog_s < 10) watchdog_s = 10;
    if (watchdog_s > 600) watchdog_s = 600;
    g_app.tx_watchdog_s = watchdog_s;
}

void app_log_add(ModeId mode, LogKind kind, const char *text, float snr, float dt, float df, const char *extra) {
    if (mode < 0 || mode >= MODE_COUNT) return;
    ModeLog *l = &g_app.logs[mode];
    LogEntry e;
    memset(&e, 0, sizeof(e));
    sd_utc_hms(sd_utc_now(), e.time, sizeof(e.time));
    e.kind = (int)kind;
    e.snr = snr;
    e.dt = dt;
    e.df = df;
    if (extra) snprintf(e.extra, sizeof(e.extra), "%s", extra);
    snprintf(e.text, sizeof(e.text), "%s", text ? text : "");
    EnterCriticalSection(&l->lock);
    e.id = l->next_id++;
    l->entries[l->head] = e;
    l->head = (l->head + 1) % LOG_CAP;
    if (l->count < LOG_CAP) l->count++;
    LeaveCriticalSection(&l->lock);
    app_broadcast_log(mode, &e);
}

void app_clear_log(ModeId m) {
    if (m < 0 || m >= MODE_COUNT) return;
    ModeLog *l = &g_app.logs[m];
    EnterCriticalSection(&l->lock);
    l->head = 0;
    l->count = 0;
    LeaveCriticalSection(&l->lock);
    char json[128];
    snprintf(json, sizeof(json), "{\"type\":\"clear_log\",\"mode\":\"%s\"}", mode_id(m));
    server_broadcast_event(json);
}

void app_set_status(const char *fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    snprintf(g_app.status_msg, sizeof(g_app.status_msg), "%s", buf);
}

static Spectrum g_spec;
static bool g_spec_init = false;
static int g_spec_n = SPECTRUM_FFT;
static float g_spec_hist[SPECTRUM_MAX_FFT];
static int g_spec_hist_len = 0;
static float g_spec_avg_buf[SPECTRUM_BINS];
static int g_spec_avg_have = 0;
static int g_spec_avg_c = 1;
static float g_spec_span_c = 3000.0f;

void app_spectrum_configure(int fft_size, int avg, float span_hz) {
    if (fft_size != 512 && fft_size != 1024 && fft_size != 2048 && fft_size != 4096) fft_size = SPECTRUM_FFT;
    if (avg < 1) avg = 1;
    if (avg > 16) avg = 16;
    if (span_hz < 1000.0f) span_hz = 1000.0f;
    if (span_hz > (float)(SR / 2)) span_hz = (float)(SR / 2);
    EnterCriticalSection(&g_app.spectrum_lock);
    g_app.spec_fft_size = fft_size;
    g_app.spec_avg = avg;
    g_app.spec_span_hz = span_hz;
    LeaveCriticalSection(&g_app.spectrum_lock);
}

void app_spectrum_update(const float *samples, int n) {
    int fft_size, avg;
    float span_hz;
    EnterCriticalSection(&g_app.spectrum_lock);
    fft_size = g_app.spec_fft_size;
    avg = g_app.spec_avg;
    span_hz = g_app.spec_span_hz;
    LeaveCriticalSection(&g_app.spectrum_lock);
    if (fft_size != 512 && fft_size != 1024 && fft_size != 2048 && fft_size != 4096) fft_size = SPECTRUM_FFT;
    if (avg != g_spec_avg_c || span_hz != g_spec_span_c) {
        g_spec_avg_c = avg;
        g_spec_span_c = span_hz;
        g_spec_avg_have = 0;
    }
    if (!g_spec_init || g_spec_n != fft_size) {
        if (g_spec_init) spectrum_free(&g_spec);
        spectrum_init(&g_spec, fft_size, SPECTRUM_BINS);
        g_spec_init = true;
        g_spec_n = fft_size;
        g_spec_hist_len = 0;
        g_spec_avg_have = 0;
    }
    if (n > g_spec_n) {
        samples += n - g_spec_n;
        n = g_spec_n;
    }
    if (n > 0) {
        if (g_spec_hist_len + n > g_spec_n) {
            int drop = g_spec_hist_len + n - g_spec_n;
            memmove(g_spec_hist, g_spec_hist + drop, (size_t)(g_spec_hist_len - drop) * sizeof(float));
            g_spec_hist_len -= drop;
        }
        memcpy(g_spec_hist + g_spec_hist_len, samples, (size_t)n * sizeof(float));
        g_spec_hist_len += n;
    }
    if (g_spec_hist_len < g_spec_n) return;
    float db[SPECTRUM_BINS];
    spectrum_compute_span(&g_spec, g_spec_hist, g_spec_hist_len, db, span_hz);
    if (avg > 1) {
        float alpha = 1.0f / (float)avg;
        if (!g_spec_avg_have) {
            for (int i = 0; i < SPECTRUM_BINS; i++) g_spec_avg_buf[i] = db[i];
            g_spec_avg_have = 1;
        } else {
            for (int i = 0; i < SPECTRUM_BINS; i++) g_spec_avg_buf[i] += (db[i] - g_spec_avg_buf[i]) * alpha;
        }
        memcpy(db, g_spec_avg_buf, sizeof(db));
    }
    EnterCriticalSection(&g_app.spectrum_lock);
    for (int i = 0; i < SPECTRUM_BINS; i++) {
        float v = (db[i] + 100.0f) * 2.55f;
        g_app.spectrum[i] = sd_clampf(v, 0.0f, 255.0f);
    }
    LeaveCriticalSection(&g_app.spectrum_lock);
}

void app_tx_enqueue(const float *samples, int n) {
    if (n <= 0) return;
    AudioState *a = &g_app.audio;
    EnterCriticalSection(&a->lock);
    if (a->tx_cap <= 0) {
        LeaveCriticalSection(&a->lock);
        return;
    }
    int space = a->tx_cap - a->tx_len;
    if (n > space) {
        LeaveCriticalSection(&a->lock);
        app_log_add(g_app.mode, LOG_ERROR, "TX buffer full - transmission not queued", 0, 0, 0, "");
        return;
    }
    int tail = (a->tx_head + a->tx_len) % a->tx_cap;
    int first = a->tx_cap - tail;
    if (first > n) first = n;
    memcpy(a->tx + tail, samples, (size_t)first * sizeof(float));
    if (n > first) memcpy(a->tx, samples + first, (size_t)(n - first) * sizeof(float));
    a->tx_len += n;
    LeaveCriticalSection(&a->lock);
}

void app_tx_clear(void) {
    AudioState *a = &g_app.audio;
    EnterCriticalSection(&a->lock);
    a->tx_head = a->tx_len = 0;
    LeaveCriticalSection(&a->lock);
}

int app_tx_queued(void) {
    AudioState *a = &g_app.audio;
    EnterCriticalSection(&a->lock);
    int n = a->tx_len;
    LeaveCriticalSection(&a->lock);
    return n;
}

void app_play_enqueue(const float *samples, int n) {
    if (n <= 0) return;
    AudioState *a = &g_app.audio;
    EnterCriticalSection(&a->lock);
    if (a->play_cap <= 0) {
        LeaveCriticalSection(&a->lock);
        return;
    }
    int space = a->play_cap - a->play_len;
    if (n > space) n = space;
    int tail = (a->play_head + a->play_len) % a->play_cap;
    int first = a->play_cap - tail;
    if (first > n) first = n;
    memcpy(a->play + tail, samples, (size_t)first * sizeof(float));
    if (n > first) memcpy(a->play, samples + first, (size_t)(n - first) * sizeof(float));
    a->play_len += n;
    LeaveCriticalSection(&a->lock);
}

void app_set_sstv_image(const uint8_t *rgb, int w, int h, const char *mode_name, float progress) {
    size_t sz = (size_t)w * (size_t)h * 3;
    uint8_t *copy = (uint8_t *)malloc(sz);
    if (!copy) return;
    memcpy(copy, rgb, sz);
    EnterCriticalSection(&g_app.sstv_lock);
    free(g_app.sstv_img);
    g_app.sstv_img = copy;
    g_app.sstv_w = w;
    g_app.sstv_h = h;
    g_app.sstv_progress = progress;
    g_app.sstv_version++;
    if (mode_name) snprintf(g_app.sstv_mode, sizeof(g_app.sstv_mode), "%s", mode_name);
    int ver = g_app.sstv_version;
    LeaveCriticalSection(&g_app.sstv_lock);
    char json[256];
    snprintf(json, sizeof(json), "{\"type\":\"sstv_image\",\"version\":%d,\"width\":%d,\"height\":%d,\"mode\":\"%s\"}",
             ver, w, h, mode_name ? mode_name : "");
    server_broadcast_event(json);
}

void app_reset_mode(ModeId m) {
    switch (m) {
        case MODE_FT8: ftx_reset(false); break;
        case MODE_FT4: ftx_reset(true); break;
        case MODE_WSPR: wspr_reset(); break;
        case MODE_RTTY: rtty_reset(); break;
        case MODE_CW: cw_reset(); break;
        case MODE_PSK31: psk31_reset(); break;
        case MODE_SSTV: sstv_reset(); break;
        case MODE_AX25: ax25_reset(); break;
        case MODE_FREEDV: freedv_reset(g_app.freedv_mode_id); break;
        default: break;
    }
}

void app_enter_mode(ModeId m) {
    app_reset_mode(m);
    app_set_status("%s ready", mode_label(m));
}

void app_set_mode(ModeId m) {
    if (m < 0 || m >= MODE_COUNT) return;
    EnterCriticalSection(&g_app.lock);
    ModeId old = g_app.mode;
    g_app.mode = m;
    if (old != m) app_reset_mode(old);
    app_reset_mode(m);
    LeaveCriticalSection(&g_app.lock);
    qso_on_mode_change(m);
    rig_sync_mode(m);
    rig_sync_frequency(g_app.dial_mhz);
    app_set_status("%s ready", mode_label(m));
    char json[128];
    snprintf(json, sizeof(json), "{\"type\":\"mode\",\"mode\":\"%s\",\"label\":\"%s\"}", mode_id(m), mode_label(m));
    server_broadcast_event(json);
}
