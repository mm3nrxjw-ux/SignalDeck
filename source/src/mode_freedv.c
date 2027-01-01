#include "app.h"
#include <freedv_api.h>

#ifndef FREEDV_MODE_1600
#define FREEDV_MODE_1600 0
#endif
#ifndef FREEDV_MODE_800XA
#define FREEDV_MODE_800XA 5
#endif
#ifndef FREEDV_MODE_700C
#define FREEDV_MODE_700C 6
#endif
#ifndef FREEDV_MODE_700D
#define FREEDV_MODE_700D 7
#endif

static struct freedv *g_fdv = NULL;
static struct freedv *g_fdv_tx = NULL;
static int g_fdv_mode = 0;
static FloatBuf g_fdv_in8;
static FloatBuf g_fdv_mic;
static FloatBuf g_fdv_last_rx;
static int g_fdv_prev_sync = 0;
static bool g_fdv_bufs_init = false;

int freedv_mode_from_string(const char *s) {
    if (!s) return 0;
    if (strstr(s, "700D") || strstr(s, "700d")) return FREEDV_MODE_700D;
    if (strstr(s, "700C") || strstr(s, "700c")) return FREEDV_MODE_700C;
    if (strstr(s, "800XA") || strstr(s, "800xa")) return FREEDV_MODE_800XA;
    return FREEDV_MODE_1600;
}

const char *freedv_mode_name(int mode_id) {
    if (mode_id == FREEDV_MODE_700D) return "FreeDV 700D";
    if (mode_id == FREEDV_MODE_700C) return "FreeDV 700C";
    if (mode_id == FREEDV_MODE_800XA) return "FreeDV 800XA";
    return "FreeDV 1600";
}

static void fdv_bufs_init(void) {
    if (g_fdv_bufs_init) return;
    fbuf_init(&g_fdv_in8);
    fbuf_init(&g_fdv_mic);
    fbuf_init(&g_fdv_last_rx);
    g_fdv_bufs_init = true;
}

static void fdv_close_all(void) {
    if (g_fdv) { freedv_close(g_fdv); g_fdv = NULL; }
    if (g_fdv_tx) { freedv_close(g_fdv_tx); g_fdv_tx = NULL; }
}

void freedv_reset(int mode_id) {
    fdv_bufs_init();
    fdv_close_all();
    g_fdv_mode = mode_id;
    g_fdv = freedv_open(mode_id);
    if (g_fdv) freedv_set_verbose(g_fdv, 0);
    fbuf_clear(&g_fdv_in8);
    fbuf_clear(&g_fdv_mic);
    g_fdv_prev_sync = 0;
    g_app.freedv_sync = 0;
    g_app.freedv_snr = 0.0f;
    g_app.freedv_ptt = 0;
}

static void fdv_downsample_pairs(const float *in, int n, FloatBuf *out) {
    if (fbuf_reserve(out, out->len + n / 2 + 1) != 0) return;
    for (int i = 0; i + 1 < n; i += 2) out->data[out->len++] = 0.5f * (in[i] + in[i + 1]);
}

static int fdv_prepare_tx_internal(const float *speech_16k, int n, int mode_id, FloatBuf *out) {
    struct freedv *tx = freedv_open(mode_id);
    if (!tx) return -1;
    freedv_set_verbose(tx, 0);
    int n_speech = freedv_get_n_speech_samples(tx);
    int n_modem = freedv_get_n_nom_modem_samples(tx);
    if (n_speech <= 0 || n_modem <= 0) { freedv_close(tx); return -1; }
    FloatBuf s8;
    fbuf_init(&s8);
    if (n > 0) resample_linear(speech_16k, n, 16000, 8000, &s8);
    int frames = (s8.len + n_speech - 1) / n_speech;
    if (frames < 1) frames = 1;
    int silence_frames = 4;
    short *speech = (short *)calloc((size_t)n_speech, sizeof(short));
    short *mod = (short *)malloc((size_t)n_modem * sizeof(short));
    FloatBuf m8, m16;
    fbuf_init(&m8);
    fbuf_init(&m16);
    int rc = 0;
    for (int f = 0; f < frames + 2 * silence_frames && rc == 0; f++) {
        memset(speech, 0, (size_t)n_speech * sizeof(short));
        int fi = f - silence_frames;
        if (fi >= 0 && fi < frames) {
            int start = fi * n_speech;
            for (int i = 0; i < n_speech && start + i < s8.len; i++) {
                float v = sd_clampf(s8.data[start + i], -1.0f, 1.0f);
                speech[i] = (short)lrintf(v * 32767.0f);
            }
        }
        freedv_tx(tx, mod, speech);
        fbuf_clear(&m8);
        if (fbuf_reserve(&m8, n_modem) != 0) { rc = -1; break; }
        for (int i = 0; i < n_modem; i++) m8.data[m8.len++] = mod[i] / 32768.0f;
        fbuf_clear(&m16);
        if (resample_linear(m8.data, m8.len, 8000, 16000, &m16) != 0) { rc = -1; break; }
        if (fbuf_append(out, m16.data, m16.len) != 0) { rc = -1; break; }
    }
    free(speech); free(mod);
    fbuf_free(&s8); fbuf_free(&m8); fbuf_free(&m16);
    freedv_close(tx);
    return rc;
}

int freedv_prepare_tx(const float *speech_16k, int n, int mode_id, FloatBuf *out) {
    return fdv_prepare_tx_internal(speech_16k, n, mode_id, out);
}

static int fdv_decode_offline(const float *modem16, int n, int mode_id, FloatBuf *speech16_out, int *sync_calls, float *best_snr) {
    struct freedv *rx = freedv_open(mode_id);
    if (!rx) return -1;
    freedv_set_verbose(rx, 0);
    int max_speech = freedv_get_n_max_speech_samples(rx);
    int max_modem = freedv_get_n_max_modem_samples(rx);
    if (max_speech <= 0) max_speech = 8192;
    if (max_modem <= 0) max_modem = 8192;
    short *speech_out = (short *)malloc((size_t)max_speech * sizeof(short));
    short *demod_in = (short *)malloc((size_t)max_modem * sizeof(short));
    FloatBuf in8;
    fbuf_init(&in8);
    resample_linear(modem16, n, 16000, 8000, &in8);
    int pos = 0;
    int sync_count = 0;
    float snr_best = -99.0f;
    int iter = 0;
    while (pos < in8.len && iter++ < 10000) {
        int nin = freedv_nin(rx);
        if (nin <= 0) break;
        if (nin > max_modem) nin = max_modem;
        memset(demod_in, 0, (size_t)nin * sizeof(short));
        for (int i = 0; i < nin && pos + i < in8.len; i++) {
            float v = sd_clampf(in8.data[pos + i], -1.0f, 1.0f);
            demod_in[i] = (short)lrintf(v * 32767.0f);
        }
        int nout = freedv_rx(rx, speech_out, demod_in);
        int sync = 0; float snr = 0.0f;
        freedv_get_modem_stats(rx, &sync, &snr);
        if (sync) sync_count++;
        if (snr > snr_best) snr_best = snr;
        if (nout > 0 && nout <= max_speech) {
            FloatBuf s8, s16;
            fbuf_init(&s8); fbuf_init(&s16);
            fbuf_reserve(&s8, nout);
            for (int i = 0; i < nout; i++) s8.data[s8.len++] = speech_out[i] / 32768.0f;
            resample_linear(s8.data, s8.len, 8000, 16000, &s16);
            fbuf_append(speech16_out, s16.data, s16.len);
            fbuf_free(&s8); fbuf_free(&s16);
        }
        pos += nin;
    }
    free(speech_out); free(demod_in); fbuf_free(&in8);
    freedv_close(rx);
    if (sync_calls) *sync_calls = sync_count;
    if (best_snr) *best_snr = snr_best;
    return 0;
}

static int find_sample_path(char *out, int out_sz) {
    char exe[MAX_PATH];
    DWORD n = GetModuleFileNameA(NULL, exe, MAX_PATH);
    if (n > 0 && n < MAX_PATH) {
        char *slash = strrchr(exe, '\\');
        char *slash2 = strrchr(exe, '/');
        if (slash2 && (!slash || slash2 > slash)) slash = slash2;
        if (slash) *slash = '\0';
        snprintf(out, out_sz, "%s\\samples\\freedv_speech.wav", exe);
        if (GetFileAttributesA(out) != INVALID_FILE_ATTRIBUTES) return 0;
    }
    const char *cands[] = {
        "samples\\freedv_speech.wav",
        "samples/freedv_speech.wav",
        "freedv_speech.wav",
        "third_party\\codec2\\wav\\david4.wav",
        "third_party/codec2/wav/david4.wav"
    };
    for (int i = 0; i < 5; i++) {
        if (GetFileAttributesA(cands[i]) != INVALID_FILE_ATTRIBUTES) {
            snprintf(out, out_sz, "%s", cands[i]);
            return 0;
        }
    }
    return -1;
}

static int load_speech_16k(FloatBuf *out, int max_seconds) {
    char path[MAX_PATH + 64];
    if (find_sample_path(path, sizeof(path)) != 0) return -1;
    WavData w;
    if (wav_load_file(path, &w) != 0) return -1;
    int rc = 0;
    if (w.sample_rate == 16000) {
        rc = fbuf_append(out, w.samples, w.n_samples);
    } else {
        rc = resample_linear(w.samples, w.n_samples, w.sample_rate, 16000, out);
    }
    wav_free(&w);
    if (max_seconds > 0 && out->len > max_seconds * 16000) out->len = max_seconds * 16000;
    return rc;
}

int freedv_queue_test_tx(int mode_id) {
    fdv_bufs_init();
    FloatBuf speech;
    fbuf_init(&speech);
    if (load_speech_16k(&speech, 5) != 0 || speech.len < 8000) {
        app_log_add(MODE_FREEDV, LOG_ERROR, "FreeDV test speech not found (samples/freedv_speech.wav)", 0, 0, 0, "");
        fbuf_free(&speech);
        return -1;
    }
    FloatBuf modem;
    fbuf_init(&modem);
    if (fdv_prepare_tx_internal(speech.data, speech.len, mode_id, &modem) != 0) {
        app_log_add(MODE_FREEDV, LOG_ERROR, "FreeDV could not encode test speech", 0, 0, 0, "");
        fbuf_free(&speech); fbuf_free(&modem);
        return -1;
    }
    char text[128];
    snprintf(text, sizeof(text), "Transmitting 5 s FreeDV %s test speech", freedv_mode_name(mode_id) + 7);
    app_log_add(MODE_FREEDV, LOG_TX, text, 0, 0, 0, freedv_mode_name(mode_id));
    app_tx_enqueue(modem.data, modem.len);
    fbuf_free(&speech);
    fbuf_free(&modem);
    return 0;
}

static float best_correlation(const float *a, int na, const float *b, int nb) {
    int start = 8000; /* skip first 0.5 s of source */
    int win = 24000;  /* 1.5 s comparison window */
    if (na - start < win) { start = 0; win = na; }
    if (win < 4000 || nb < win) return 0.0f;
    double best = 0.0;
    int best_lag = 0;
    int maxlag = nb - win;
    if (maxlag > 48000) maxlag = 48000;
    for (int lag = 0; lag <= maxlag; lag += 16) {
        double dot = 0, ea = 0, eb = 0;
        for (int i = 0; i < win; i += 4) {
            double x = a[start + i], y = b[lag + i];
            dot += x * y; ea += x * x; eb += y * y;
        }
        if (ea > 1e-9 && eb > 1e-9) {
            double c = dot / sqrt(ea * eb);
            if (c > best) { best = c; best_lag = lag; }
        }
    }
    for (int lag = best_lag - 16; lag <= best_lag + 16; lag++) {
        if (lag < 0 || lag > maxlag) continue;
        double dot = 0, ea = 0, eb = 0;
        for (int i = 0; i < win; i += 2) {
            double x = a[start + i], y = b[lag + i];
            dot += x * y; ea += x * x; eb += y * y;
        }
        if (ea > 1e-9 && eb > 1e-9) {
            double c = dot / sqrt(ea * eb);
            if (c > best) best = c;
        }
    }
    return (float)best;
}

int freedv_selftest(int mode_id) {
    fdv_bufs_init();
    FloatBuf speech;
    fbuf_init(&speech);
    if (load_speech_16k(&speech, 5) != 0 || speech.len < 8000) {
        app_log_add(MODE_FREEDV, LOG_ERROR, "FreeDV self-test could not load samples/freedv_speech.wav", 0, 0, 0, "");
        fbuf_free(&speech);
        return -1;
    }
    FloatBuf modem;
    fbuf_init(&modem);
    if (fdv_prepare_tx_internal(speech.data, speech.len, mode_id, &modem) != 0) {
        app_log_add(MODE_FREEDV, LOG_ERROR, "FreeDV self-test could not encode speech", 0, 0, 0, "");
        fbuf_free(&speech); fbuf_free(&modem);
        return -1;
    }
    for (int i = 0; i < modem.len; i++) modem.data[i] += 0.002f * sd_gauss();
    FloatBuf dec;
    fbuf_init(&dec);
    int sync_calls = 0;
    float snr = 0.0f;
    int rc = fdv_decode_offline(modem.data, modem.len, mode_id, &dec, &sync_calls, &snr);
    fbuf_free(&modem);
    if (rc != 0 || dec.len < 8000) {
        app_log_add(MODE_FREEDV, LOG_ERROR, "FreeDV self-test failed: no decoded speech", 0, 0, 0, "");
        fbuf_free(&speech); fbuf_free(&dec);
        return -1;
    }
    double rms = 0.0;
    for (int i = 0; i < dec.len; i++) rms += (double)dec.data[i] * dec.data[i];
    rms = sqrt(rms / dec.len);
    EnterCriticalSection(&g_app.lock);
    fbuf_clear(&g_fdv_last_rx);
    fbuf_append(&g_fdv_last_rx, dec.data, dec.len);
    LeaveCriticalSection(&g_app.lock);
    char text[256];
    snprintf(text, sizeof(text), "FreeDV %s loopback: %.1f s decoded speech, %d sync frames, SNR %.1f dB",
             freedv_mode_name(mode_id) + 7, dec.len / 16000.0, sync_calls, snr);
    app_log_add(MODE_FREEDV, LOG_VOICE, text, snr, 0, 0, freedv_mode_name(mode_id));
    fbuf_free(&speech);
    fbuf_free(&dec);
    if (sync_calls > 0 && rms > 0.005) {
        app_log_add(MODE_FREEDV, LOG_INFO, "FreeDV digital voice loopback self-test passed", 0, 0, 0, "");
        return 0;
    }
    app_log_add(MODE_FREEDV, LOG_ERROR, "FreeDV loopback self-test failed: decoder did not sync", 0, 0, 0, "");
    return -1;
}

static void fdv_append_last_rx(const float *samples, int n) {
    EnterCriticalSection(&g_app.lock);
    fbuf_append(&g_fdv_last_rx, samples, n);
    int max = 30 * 16000;
    if (g_fdv_last_rx.len > max) {
        int drop = g_fdv_last_rx.len - max;
        memmove(g_fdv_last_rx.data, g_fdv_last_rx.data + drop, (size_t)(g_fdv_last_rx.len - drop) * sizeof(float));
        g_fdv_last_rx.len -= drop;
    }
    LeaveCriticalSection(&g_app.lock);
}

static void fdv_feed_mic(const float *samples, int n) {
    if (!g_fdv_tx) return;
    fbuf_append(&g_fdv_mic, samples, n);
    int n_speech = freedv_get_n_speech_samples(g_fdv_tx);
    int n_modem = freedv_get_n_nom_modem_samples(g_fdv_tx);
    if (n_speech <= 0 || n_modem <= 0) return;
    int need16 = n_speech * 2;
    short *speech = (short *)malloc((size_t)n_speech * sizeof(short));
    short *mod = (short *)malloc((size_t)n_modem * sizeof(short));
    FloatBuf m8, m16;
    fbuf_init(&m8); fbuf_init(&m16);
    while (g_fdv_mic.len >= need16) {
        for (int i = 0; i < n_speech; i++) {
            float v = 0.5f * (g_fdv_mic.data[i * 2] + g_fdv_mic.data[i * 2 + 1]);
            speech[i] = (short)lrintf(sd_clampf(v, -1.0f, 1.0f) * 32767.0f);
        }
        freedv_tx(g_fdv_tx, mod, speech);
        fbuf_clear(&m8); fbuf_clear(&m16);
        fbuf_reserve(&m8, n_modem);
        for (int i = 0; i < n_modem; i++) m8.data[m8.len++] = mod[i] / 32768.0f;
        resample_linear(m8.data, m8.len, 8000, 16000, &m16);
        app_tx_enqueue(m16.data, m16.len);
        int rem = g_fdv_mic.len - need16;
        memmove(g_fdv_mic.data, g_fdv_mic.data + need16, (size_t)rem * sizeof(float));
        g_fdv_mic.len = rem;
    }
    free(speech); free(mod);
    fbuf_free(&m8); fbuf_free(&m16);
}

void freedv_feed(const float *samples, int n) {
    fdv_bufs_init();
    if (g_app.freedv_ptt) {
        if (g_app.audio.in_dev != -2) fdv_feed_mic(samples, n);
        return;
    }
    if (!g_fdv) return;
    fdv_downsample_pairs(samples, n, &g_fdv_in8);
    int max_speech = freedv_get_n_max_speech_samples(g_fdv);
    int max_modem = freedv_get_n_max_modem_samples(g_fdv);
    if (max_speech <= 0) max_speech = 8192;
    if (max_modem <= 0) max_modem = 8192;
    short *speech_out = (short *)malloc((size_t)max_speech * sizeof(short));
    short *demod_in = (short *)malloc((size_t)max_modem * sizeof(short));
    int consumed = 0;
    int iter = 0;
    while (iter++ < 200) {
        int nin = freedv_nin(g_fdv);
        if (nin <= 0 || nin > max_modem) break;
        if (g_fdv_in8.len - consumed < nin) break;
        for (int i = 0; i < nin; i++) {
            float v = sd_clampf(g_fdv_in8.data[consumed + i], -1.0f, 1.0f);
            demod_in[i] = (short)lrintf(v * 32767.0f);
        }
        int nout = freedv_rx(g_fdv, speech_out, demod_in);
        consumed += nin;
        int sync = 0; float snr = 0.0f;
        freedv_get_modem_stats(g_fdv, &sync, &snr);
        g_app.freedv_sync = sync;
        g_app.freedv_snr = snr;
        if (sync && !g_fdv_prev_sync) {
            char msg[128];
            snprintf(msg, sizeof(msg), "FreeDV sync acquired (SNR %.1f dB)", snr);
            app_log_add(MODE_FREEDV, LOG_VOICE, msg, snr, 0, 0, freedv_mode_name(g_fdv_mode));
        } else if (!sync && g_fdv_prev_sync) {
            app_log_add(MODE_FREEDV, LOG_VOICE, "FreeDV sync lost", 0, 0, 0, freedv_mode_name(g_fdv_mode));
        }
        g_fdv_prev_sync = sync;
        if (nout > 0 && nout <= max_speech && sync) {
            FloatBuf s8, s16;
            fbuf_init(&s8); fbuf_init(&s16);
            fbuf_reserve(&s8, nout);
            for (int i = 0; i < nout; i++) s8.data[s8.len++] = speech_out[i] / 32768.0f;
            resample_linear(s8.data, s8.len, 8000, 16000, &s16);
            app_play_enqueue(s16.data, s16.len);
            fdv_append_last_rx(s16.data, s16.len);
            fbuf_free(&s8); fbuf_free(&s16);
        }
    }
    free(speech_out); free(demod_in);
    if (consumed > 0) {
        int rem = g_fdv_in8.len - consumed;
        memmove(g_fdv_in8.data, g_fdv_in8.data + consumed, (size_t)rem * sizeof(float));
        g_fdv_in8.len = rem;
    }
    if (g_fdv_in8.len > 8000 * 8) {
        int drop = g_fdv_in8.len - 8000 * 2;
        memmove(g_fdv_in8.data, g_fdv_in8.data + drop, (size_t)(g_fdv_in8.len - drop) * sizeof(float));
        g_fdv_in8.len -= drop;
    }
}

void freedv_ptt_set(bool on, int mode_id) {
    fdv_bufs_init();
    if (on) {
        if (g_app.audio.in_dev == -2) {
            app_log_add(MODE_FREEDV, LOG_ERROR, "PTT needs a microphone input device. Select one in Settings, or use \"Transmit test speech\" in loopback mode.", 0, 0, 0, "");
            return;
        }
        if (!g_fdv_tx) {
            g_fdv_tx = freedv_open(mode_id);
            if (g_fdv_tx) freedv_set_verbose(g_fdv_tx, 0);
        }
        fbuf_clear(&g_fdv_mic);
        g_app.freedv_ptt = 1;
        g_app.freedv_sync = 0;
        app_log_add(MODE_FREEDV, LOG_VOICE, "FreeDV PTT on (microphone -> transmitter)", 0, 0, 0, freedv_mode_name(mode_id));
    } else {
        g_app.freedv_ptt = 0;
        if (g_fdv_tx) { freedv_close(g_fdv_tx); g_fdv_tx = NULL; }
        fbuf_clear(&g_fdv_mic);
        fbuf_clear(&g_fdv_in8);
        g_fdv_prev_sync = 0;
        g_app.freedv_sync = 0;
        app_log_add(MODE_FREEDV, LOG_VOICE, "FreeDV PTT off", 0, 0, 0, freedv_mode_name(g_fdv_mode));
    }
}

int freedv_get_last_rx_wav(uint8_t **wav, int *len) {
    fdv_bufs_init();
    if (!wav || !len) return -1;
    EnterCriticalSection(&g_app.lock);
    int n = g_fdv_last_rx.len;
    float *copy = NULL;
    if (n > 0) {
        copy = (float *)malloc((size_t)n * sizeof(float));
        if (copy) memcpy(copy, g_fdv_last_rx.data, (size_t)n * sizeof(float));
    }
    LeaveCriticalSection(&g_app.lock);
    if (!copy || n <= 0) { free(copy); return -1; }
    int rc = wav_write_mem(copy, n, 16000, wav, len);
    free(copy);
    return rc;
}
