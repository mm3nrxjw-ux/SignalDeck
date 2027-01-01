#include "app.h"
#include <ft8/constants.h>
#include <ft8/encode.h>
#include <ft8/decode.h>
#include <ft8/message.h>
#include <common/monitor.h>

#define FTX_HASH_SIZE 256
#define FTX_MAX_CANDIDATES 300
#define FTX_MAX_DECODED 80
#define FTX_LDPC_ITERS 25

static volatile int g_ftx_iterations = FTX_LDPC_ITERS;
static volatile int g_ftx_max_candidates = 140;
static volatile int g_ftx_min_score = 10;
static CRITICAL_SECTION g_ftx_lock;
static int g_ftx_lock_ready = 0;
static float *g_last_buf = NULL;
static int g_last_len = 0;
static double g_last_utc = 0.0;
static bool g_last_valid = false;
static volatile double g_last_finalized_utc = -1.0;

static struct {
    char call[12];
    uint32_t hash;
} g_ftx_hash[FTX_HASH_SIZE];
static int g_ftx_hash_count = 0;

static void ftx_hash_init(void) {
    memset(g_ftx_hash, 0, sizeof(g_ftx_hash));
    g_ftx_hash_count = 0;
}

static void ftx_hash_add(const char *callsign, uint32_t hash) {
    if (!callsign || !callsign[0]) return;
    if (g_ftx_hash_count >= FTX_HASH_SIZE - 2) {
        ftx_hash_init();
    }
    uint16_t hash10 = (hash >> 12) & 0x3FFu;
    int idx = (hash10 * 23) % FTX_HASH_SIZE;
    int tries = 0;
    while (g_ftx_hash[idx].call[0] != '\0' && tries++ < FTX_HASH_SIZE) {
        if (((g_ftx_hash[idx].hash & 0x3FFFFFu) == hash) && strcmp(g_ftx_hash[idx].call, callsign) == 0) {
            return;
        }
        idx = (idx + 1) % FTX_HASH_SIZE;
    }
    snprintf(g_ftx_hash[idx].call, sizeof(g_ftx_hash[idx].call), "%.11s", callsign);
    g_ftx_hash[idx].hash = hash;
    g_ftx_hash_count++;
}

static bool ftx_hash_lookup(ftx_callsign_hash_type_t hash_type, uint32_t hash, char *callsign) {
    uint8_t shift = (hash_type == FTX_CALLSIGN_HASH_10_BITS) ? 12 : (hash_type == FTX_CALLSIGN_HASH_12_BITS ? 10 : 0);
    uint16_t hash10 = (hash >> (12 - shift)) & 0x3FFu;
    int idx = (hash10 * 23) % FTX_HASH_SIZE;
    int tries = 0;
    while (g_ftx_hash[idx].call[0] != '\0' && tries++ < FTX_HASH_SIZE) {
        if (((g_ftx_hash[idx].hash & 0x3FFFFFu) >> shift) == hash) {
            strcpy(callsign, g_ftx_hash[idx].call);
            return true;
        }
        idx = (idx + 1) % FTX_HASH_SIZE;
    }
    callsign[0] = '\0';
    return false;
}

static ftx_callsign_hash_interface_t g_hash_if = {
    .lookup_hash = ftx_hash_lookup,
    .save_hash = ftx_hash_add
};

static struct {
    bool is_ft4;
    bool initialized;
    monitor_t mon;
    bool mon_ready;
    int slot_samples;
    float *slot_buf;
    int slot_len;
    double current_slot;
    bool collecting;
} g_ftx;

static float g_pulse[3 * 4096];

static void gfsk_pulse(int n_spsym, float symbol_bt, float *pulse) {
    const float GFSK_CONST_K = 5.336446f;
    for (int i = 0; i < 3 * n_spsym; ++i) {
        float t = i / (float)n_spsym - 1.5f;
        float arg1 = GFSK_CONST_K * symbol_bt * (t + 0.5f);
        float arg2 = GFSK_CONST_K * symbol_bt * (t - 0.5f);
        pulse[i] = (erff(arg1) - erff(arg2)) / 2.0f;
    }
}

static void synth_gfsk(const uint8_t *symbols, int n_sym, float f0, float symbol_bt, float symbol_period, int signal_rate, float *signal) {
    int n_spsym = (int)(0.5f + signal_rate * symbol_period);
    int n_wave = n_sym * n_spsym;
    float dphi_peak = 2.0f * (float)M_PI / n_spsym;
    float *dphi = (float *)malloc((size_t)(n_wave + 2 * n_spsym) * sizeof(float));
    float *pulse = g_pulse;
    gfsk_pulse(n_spsym, symbol_bt, pulse);
    for (int i = 0; i < n_wave + 2 * n_spsym; ++i) {
        dphi[i] = 2.0f * (float)M_PI * f0 / signal_rate;
    }
    for (int i = 0; i < n_sym; ++i) {
        int ib = i * n_spsym;
        for (int j = 0; j < 3 * n_spsym; ++j) {
            dphi[j + ib] += dphi_peak * symbols[i] * pulse[j];
        }
    }
    for (int j = 0; j < 2 * n_spsym; ++j) {
        dphi[j] += dphi_peak * pulse[j + n_spsym] * symbols[0];
        dphi[j + n_sym * n_spsym] += dphi_peak * pulse[j] * symbols[n_sym - 1];
    }
    float phi = 0.0f;
    for (int k = 0; k < n_wave; ++k) {
        signal[k] = sinf(phi);
        phi = fmodf(phi + dphi[k + n_spsym], 2.0f * (float)M_PI);
    }
    int n_ramp = n_spsym / 8;
    for (int i = 0; i < n_ramp; ++i) {
        float env = (1.0f - cosf(2.0f * (float)M_PI * i / (2.0f * n_ramp))) / 2.0f;
        signal[i] *= env;
        signal[n_wave - 1 - i] *= env;
    }
    free(dphi);
}

static int decode_monitor(monitor_t *mon, bool is_ft4, int emit, int live, int iterations,
                          int max_candidates, int min_score, char *first_text, int first_sz) {
    const ftx_waterfall_t *wf = &mon->wf;
    ftx_candidate_t cands[FTX_MAX_CANDIDATES];
    if (max_candidates < 1) max_candidates = 1;
    if (max_candidates > FTX_MAX_CANDIDATES) max_candidates = FTX_MAX_CANDIDATES;
    if (iterations < 1) iterations = 1;
    if (iterations > 100) iterations = 100;
    if (min_score < 0) min_score = 0;
    int nc = ftx_find_candidates(wf, max_candidates, cands, min_score);
    ftx_message_t decoded[FTX_MAX_DECODED];
    ftx_message_t *table[FTX_MAX_DECODED];
    memset(table, 0, sizeof(table));
    int count = 0;
    if (first_text && first_sz > 0) first_text[0] = '\0';
    for (int idx = 0; idx < nc; idx++) {
        const ftx_candidate_t *cand = &cands[idx];
        ftx_message_t message;
        ftx_decode_status_t status;
        if (!ftx_decode_candidate(wf, cand, iterations, &message, &status)) continue;
        int slot = message.hash % FTX_MAX_DECODED;
        bool empty = false, dup = false;
        int tries = 0;
        while (tries++ < FTX_MAX_DECODED) {
            if (!table[slot]) { empty = true; break; }
            if (table[slot]->hash == message.hash && memcmp(table[slot]->payload, message.payload, sizeof(message.payload)) == 0) {
                dup = true;
                break;
            }
            slot = (slot + 1) % FTX_MAX_DECODED;
        }
        if (dup || !empty) continue;
        memcpy(&decoded[slot], &message, sizeof(message));
        table[slot] = &decoded[slot];
        char text[FTX_MAX_MESSAGE_LENGTH];
        ftx_message_offsets_t offsets;
        if (ftx_message_decode(&message, &g_hash_if, text, &offsets) != FTX_MESSAGE_RC_OK) continue;
        float freq = (mon->min_bin + cand->freq_offset + (float)cand->freq_sub / (float)wf->freq_osr) / mon->symbol_period;
        float time_sec = (cand->time_offset + (float)cand->time_sub / (float)wf->time_osr) * mon->symbol_period;
        float snr = cand->score * 0.5f;
        int conf = 100 - status.ldpc_errors * 8;
        if (conf < 5) conf = 5;
        if (conf > 100) conf = 100;
        char extra[LOG_EXTRA_MAX];
        snprintf(extra, sizeof(extra), "conf %d%%", conf);
        count++;
        if (first_text && first_sz > 0 && first_text[0] == '\0') snprintf(first_text, first_sz, "%s", text);
        if (emit) {
            ModeId m = is_ft4 ? MODE_FT4 : MODE_FT8;
            app_log_add(m, LOG_DECODE, text, snr, time_sec, freq, extra);
            if (live) qso_on_decode(m, text, snr, time_sec, freq, sd_utc_now());
        }
    }
    return count;
}

void ftx_reset(bool is_ft4) {
    if (!g_ftx_lock_ready) {
        InitializeCriticalSection(&g_ftx_lock);
        g_ftx_lock_ready = 1;
    }
    if (g_ftx.mon_ready) {
        monitor_free(&g_ftx.mon);
        g_ftx.mon_ready = false;
    }
    free(g_ftx.slot_buf);
    EnterCriticalSection(&g_ftx_lock);
    free(g_last_buf);
    g_last_buf = NULL;
    g_last_len = 0;
    g_last_utc = 0.0;
    g_last_valid = false;
    g_last_finalized_utc = -1.0;
    LeaveCriticalSection(&g_ftx_lock);
    memset(&g_ftx, 0, sizeof(g_ftx));
    g_ftx.is_ft4 = is_ft4;
    g_ftx.slot_samples = (int)((is_ft4 ? FT4_SLOT_TIME : FT8_SLOT_TIME) * SR);
    g_ftx.slot_buf = (float *)calloc((size_t)g_ftx.slot_samples, sizeof(float));
    g_last_buf = (float *)calloc((size_t)g_ftx.slot_samples, sizeof(float));
    monitor_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.f_min = 200.0f;
    cfg.f_max = 3000.0f;
    cfg.sample_rate = SR;
    cfg.time_osr = 2;
    cfg.freq_osr = 2;
    cfg.protocol = is_ft4 ? FTX_PROTOCOL_FT4 : FTX_PROTOCOL_FT8;
    monitor_init(&g_ftx.mon, &cfg);
    monitor_reset(&g_ftx.mon);
    g_ftx.mon_ready = true;
    g_ftx.initialized = true;
    ftx_hash_init();
}

static void ftx_finalize(void) {
    if (!g_ftx.mon_ready) return;
    if (g_ftx_lock_ready && g_last_buf) {
        EnterCriticalSection(&g_ftx_lock);
        int copy = g_ftx.slot_len;
        if (copy > g_ftx.slot_samples) copy = g_ftx.slot_samples;
        memcpy(g_last_buf, g_ftx.slot_buf, (size_t)copy * sizeof(float));
        g_last_len = copy;
        g_last_utc = g_ftx.current_slot;
        g_last_valid = copy > g_ftx.slot_samples / 2;
        LeaveCriticalSection(&g_ftx_lock);
    }
    monitor_reset(&g_ftx.mon);
    int pos = 0;
    while (pos + g_ftx.mon.block_size <= g_ftx.slot_len) {
        monitor_process(&g_ftx.mon, g_ftx.slot_buf + pos);
        pos += g_ftx.mon.block_size;
    }
    decode_monitor(&g_ftx.mon, g_ftx.is_ft4, 1, 1, g_ftx_iterations, g_ftx_max_candidates,
                   g_ftx_min_score, NULL, 0);
    EnterCriticalSection(&g_ftx_lock);
    g_last_finalized_utc = g_ftx.current_slot;
    LeaveCriticalSection(&g_ftx_lock);
}

void ftx_feed(const float *samples, int n, double utc) {
    if (!g_ftx.initialized || !g_ftx.mon_ready || n <= 0) return;
    double period = g_ftx.is_ft4 ? (double)FT4_SLOT_TIME : (double)FT8_SLOT_TIME;
    double slot_start = floor(utc / period) * period;
    double into = utc - slot_start;
    if (!g_ftx.collecting) {
        if (into > 1.0 && into < period - 0.2) return;
        g_ftx.collecting = true;
        g_ftx.current_slot = slot_start;
        int offset = (int)(into * SR);
        if (offset > g_ftx.slot_samples) offset = g_ftx.slot_samples;
        if (offset < 0) offset = 0;
        memset(g_ftx.slot_buf, 0, (size_t)offset * sizeof(float));
        g_ftx.slot_len = offset;
        monitor_reset(&g_ftx.mon);
    } else if (slot_start != g_ftx.current_slot) {
        if (g_ftx.slot_len > g_ftx.slot_samples / 2) ftx_finalize();
        g_ftx.collecting = false;
        g_ftx.slot_len = 0;
        if (into < 1.0) {
            g_ftx.collecting = true;
            g_ftx.current_slot = slot_start;
            int offset = (int)(into * SR);
            if (offset > g_ftx.slot_samples) offset = g_ftx.slot_samples;
            memset(g_ftx.slot_buf, 0, (size_t)offset * sizeof(float));
            g_ftx.slot_len = offset;
            monitor_reset(&g_ftx.mon);
        }
        if (!g_ftx.collecting) return;
    }
    int space = g_ftx.slot_samples - g_ftx.slot_len;
    int take = n < space ? n : space;
    if (take > 0) {
        memcpy(g_ftx.slot_buf + g_ftx.slot_len, samples, (size_t)take * sizeof(float));
        g_ftx.slot_len += take;
    }
    if (g_ftx.slot_len >= g_ftx.slot_samples) {
        ftx_finalize();
        g_ftx.collecting = false;
        g_ftx.slot_len = 0;
    }
}

int ftx_decode_offline(const float *samples, int n, bool is_ft4, int emit) {
    int slot_samples = (int)((is_ft4 ? FT4_SLOT_TIME : FT8_SLOT_TIME) * SR);
    monitor_t mon;
    monitor_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.f_min = 200.0f;
    cfg.f_max = 3000.0f;
    cfg.sample_rate = SR;
    cfg.time_osr = 2;
    cfg.freq_osr = 2;
    cfg.protocol = is_ft4 ? FTX_PROTOCOL_FT4 : FTX_PROTOCOL_FT8;
    monitor_init(&mon, &cfg);
    int total = 0;
    int pos = 0;
    while (pos < n) {
        int chunk = n - pos;
        if (chunk > slot_samples) chunk = slot_samples;
        monitor_reset(&mon);
        int p = 0;
        while (p + mon.block_size <= chunk) {
            monitor_process(&mon, samples + pos + p);
            p += mon.block_size;
        }
        total += decode_monitor(&mon, is_ft4, emit, 0, g_ftx_iterations, g_ftx_max_candidates,
                                g_ftx_min_score, NULL, 0);
        pos += chunk;
    }
    monitor_free(&mon);
    return total;
}

int ftx_prepare_tx(const char *message, float freq, bool is_ft4, FloatBuf *out) {
    if (!message || !out) return -1;
    if (freq < 200.0f) freq = 200.0f;
    if (freq > 2800.0f) freq = 2800.0f;
    ftx_message_t msg;
    ftx_message_rc_t rc = ftx_message_encode(&msg, &g_hash_if, message);
    if (rc != FTX_MESSAGE_RC_OK) return -2;
    uint8_t tones[FT4_NN];
    int n_sym;
    float symbol_period, symbol_bt;
    if (is_ft4) {
        ft4_encode(msg.payload, tones);
        n_sym = FT4_NN;
        symbol_period = FT4_SYMBOL_PERIOD;
        symbol_bt = 1.0f;
    } else {
        ft8_encode(msg.payload, tones);
        n_sym = FT8_NN;
        symbol_period = FT8_SYMBOL_PERIOD;
        symbol_bt = 2.0f;
    }
    int n_spsym = (int)(0.5f + SR * symbol_period);
    int n_wave = n_sym * n_spsym;
    float *wave = (float *)malloc((size_t)n_wave * sizeof(float));
    if (!wave) return -1;
    synth_gfsk(tones, n_sym, freq, symbol_bt, symbol_period, SR, wave);
    int slot_samples = (int)((is_ft4 ? FT4_SLOT_TIME : FT8_SLOT_TIME) * SR);
    float *slot = (float *)calloc((size_t)slot_samples, sizeof(float));
    if (!slot) { free(wave); return -1; }
    int pad;
    if (is_ft4) {
        pad = (int)(0.5f * SR);
    } else {
        pad = (slot_samples - n_wave) / 2;
    }
    if (pad < 0) pad = 0;
    int copy = n_wave;
    if (pad + copy > slot_samples) copy = slot_samples - pad;
    memcpy(slot + pad, wave, (size_t)copy * sizeof(float));
    int rc2 = fbuf_append(out, slot, slot_samples);
    free(slot);
    free(wave);
    return rc2;
}

int ftx_selftest(bool is_ft4) {
    char msg[64];
    snprintf(msg, sizeof(msg), "CQ %s %s", g_app.callsign, g_app.grid);
    FloatBuf b;
    fbuf_init(&b);
    int rc = ftx_prepare_tx(msg, 1000.0f, is_ft4, &b);
    if (rc != 0) {
        snprintf(msg, sizeof(msg), "CQ N0CALL FN31");
        fbuf_clear(&b);
        rc = ftx_prepare_tx(msg, 1000.0f, is_ft4, &b);
    }
    if (rc != 0) {
        app_log_add(is_ft4 ? MODE_FT4 : MODE_FT8, LOG_ERROR, "Self-test could not encode test message", 0, 0, 0, "");
        fbuf_free(&b);
        return -1;
    }
    for (int i = 0; i < b.len; i++) {
        b.data[i] += 0.01f * sd_gauss();
    }
    char first[64];
    int count = 0;
    monitor_t mon;
    monitor_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.f_min = 200.0f; cfg.f_max = 3000.0f; cfg.sample_rate = SR;
    cfg.time_osr = 2; cfg.freq_osr = 2;
    cfg.protocol = is_ft4 ? FTX_PROTOCOL_FT4 : FTX_PROTOCOL_FT8;
    monitor_init(&mon, &cfg);
    int pos = 0;
    while (pos + mon.block_size <= b.len) {
        monitor_process(&mon, b.data + pos);
        pos += mon.block_size;
    }
    count = decode_monitor(&mon, is_ft4, 1, 0, g_ftx_iterations, g_ftx_max_candidates,
                           g_ftx_min_score, first, sizeof(first));
    monitor_free(&mon);
    fbuf_free(&b);
    char info[256];
    if (count > 0) {
        snprintf(info, sizeof(info), "%s loopback self-test passed: decoded \"%s\"", is_ft4 ? "FT4" : "FT8", first);
        app_log_add(is_ft4 ? MODE_FT4 : MODE_FT8, LOG_INFO, info, 0, 0, 0, "");
        return 0;
    }
    snprintf(info, sizeof(info), "%s loopback self-test failed: no decode", is_ft4 ? "FT4" : "FT8");
    app_log_add(is_ft4 ? MODE_FT4 : MODE_FT8, LOG_ERROR, info, 0, 0, 0, "");
    return -1;
}

void ftx_set_config(int iterations, int max_candidates, int min_score) {
    if (iterations < 5) iterations = 5;
    if (iterations > 60) iterations = 60;
    if (max_candidates < 20) max_candidates = 20;
    if (max_candidates > FTX_MAX_CANDIDATES) max_candidates = FTX_MAX_CANDIDATES;
    if (min_score < 0) min_score = 0;
    if (min_score > 50) min_score = 50;
    g_ftx_iterations = iterations;
    g_ftx_max_candidates = max_candidates;
    g_ftx_min_score = min_score;
}

void ftx_get_config(int *iterations, int *max_candidates, int *min_score) {
    if (iterations) *iterations = g_ftx_iterations;
    if (max_candidates) *max_candidates = g_ftx_max_candidates;
    if (min_score) *min_score = g_ftx_min_score;
}

int ftx_last_slot_valid(void) {
    if (!g_ftx_lock_ready) return 0;
    EnterCriticalSection(&g_ftx_lock);
    int valid = g_last_valid ? 1 : 0;
    LeaveCriticalSection(&g_ftx_lock);
    return valid;
}

double ftx_last_finalized_utc(void) {
    if (!g_ftx_lock_ready) return -1.0;
    EnterCriticalSection(&g_ftx_lock);
    double v = g_last_finalized_utc;
    LeaveCriticalSection(&g_ftx_lock);
    return v;
}

int ftx_check_message(const char *message) {
    if (!message || !message[0]) return -1;
    ftx_message_t msg;
    if (!g_ftx_lock_ready) {
        InitializeCriticalSection(&g_ftx_lock);
        g_ftx_lock_ready = 1;
    }
    EnterCriticalSection(&g_ftx_lock);
    ftx_message_rc_t rc = ftx_message_encode(&msg, &g_hash_if, message);
    LeaveCriticalSection(&g_ftx_lock);
    return (int)rc;
}

int ftx_redecode_last(int *count_out) {
    if (count_out) *count_out = 0;
    if (!g_ftx_lock_ready) return -1;
    float *buf = NULL;
    int len = 0;
    bool is_ft4 = false;
    int valid = 0;
    EnterCriticalSection(&g_ftx_lock);
    if (g_last_valid && g_last_buf && g_last_len > 0) {
        buf = (float *)malloc((size_t)g_last_len * sizeof(float));
        if (buf) {
            memcpy(buf, g_last_buf, (size_t)g_last_len * sizeof(float));
            len = g_last_len;
            is_ft4 = g_ftx.is_ft4;
            valid = 1;
        }
    }
    LeaveCriticalSection(&g_ftx_lock);
    if (!valid) return -1;
    monitor_t mon;
    monitor_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.f_min = 200.0f;
    cfg.f_max = 3000.0f;
    cfg.sample_rate = SR;
    cfg.time_osr = 2;
    cfg.freq_osr = 2;
    cfg.protocol = is_ft4 ? FTX_PROTOCOL_FT4 : FTX_PROTOCOL_FT8;
    monitor_init(&mon, &cfg);
    int pos = 0;
    while (pos + mon.block_size <= len) {
        monitor_process(&mon, buf + pos);
        pos += mon.block_size;
    }
    int count = decode_monitor(&mon, is_ft4, 1, 1, g_ftx_iterations, g_ftx_max_candidates,
                               g_ftx_min_score, NULL, 0);
    monitor_free(&mon);
    free(buf);
    if (count_out) *count_out = count;
    return 0;
}
