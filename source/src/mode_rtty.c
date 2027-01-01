#include "app.h"
#include <ctype.h>

static const char kLtrs[32] = {
    0, 'E', 0, 'A', ' ', 'S', 'I', 'U', '\n', 'D', 'R', 'J', 'N', 'F', 'C', 'K',
    'T', 'Z', 'L', 'W', 'H', 'Y', 'P', 'Q', 'O', 'B', 'G', 0, 'M', 'X', 'V', 0
};
static const char kFigs[32] = {
    0, '3', 0, '-', ' ', '\'', '8', '7', '\n', '$', '4', '\'', ',', '!', ':', '(',
    '5', '"', ')', '2', '#', '6', '0', '1', '9', '?', '&', 0, '.', '/', ';', 0
};

typedef struct {
    float baud, shift, mark;
    bool reverse;
    double phase_m, phase_s;
    float lpm_i, lpm_q, lps_i, lps_q;
    float alpha;
    int state;
    float phase;
    float next_thresh;
    int bit_idx;
    int data_bits;
    int shift_state;
    int last_bit;
    char line[1024];
    int line_len;
    int samples_since_char;
    int capture;
    char cap[4096];
    int cap_len;
} RttyDemod;

static RttyDemod g_rtty;
static float g_rtty_baud = 45.45f, g_rtty_shift = 170.0f, g_rtty_mark = 2125.0f;
static bool g_rtty_reverse = false;

static void rtty_flush_line(RttyDemod *d) {
    if (d->line_len > 0) {
        d->line[d->line_len] = '\0';
        if (!d->capture) app_log_add(MODE_RTTY, LOG_RX, d->line, 0, 0, 0, "");
        d->line_len = 0;
    }
}

static void rtty_demod_init(RttyDemod *d) {
    memset(d, 0, sizeof(*d));
    d->baud = g_rtty_baud;
    d->shift = g_rtty_shift;
    d->mark = g_rtty_mark;
    d->reverse = g_rtty_reverse;
    float cutoff = d->baud * 1.6f;
    if (cutoff < 25.0f) cutoff = 25.0f;
    if (cutoff > 200.0f) cutoff = 200.0f;
    d->alpha = 1.0f - expf(-2.0f * (float)M_PI * cutoff / (float)SR);
    d->last_bit = 1;
}

static void rtty_process_code(RttyDemod *d, int code) {
    if (code == 0x1F) { d->shift_state = 0; return; }
    if (code == 0x1B) { d->shift_state = 1; return; }
    if (code == 0x00) return;
    char c = d->shift_state ? kFigs[code] : kLtrs[code];
    if (!c) return;
    if (c == '\n') {
        if (d->line_len < (int)sizeof(d->line) - 1) d->line[d->line_len++] = '\n';
        if (d->cap_len < (int)sizeof(d->cap) - 1) d->cap[d->cap_len++] = '\n';
        if (!d->capture) rtty_flush_line(d);
        d->samples_since_char = 0;
        return;
    }
    if (d->line_len < (int)sizeof(d->line) - 1) d->line[d->line_len++] = c;
    if (d->cap_len < (int)sizeof(d->cap) - 1) d->cap[d->cap_len++] = c;
    d->samples_since_char = 0;
    if (d->line_len >= 900) rtty_flush_line(d);
}

static void rtty_process_sample(RttyDemod *d, float x) {
    float fm = d->mark;
    float fs = d->mark + d->shift;
    if (d->reverse) { float t = fm; fm = fs; fs = t; }
    float cm = cosf((float)d->phase_m), sm = sinf((float)d->phase_m);
    float cs = cosf((float)d->phase_s), ss = sinf((float)d->phase_s);
    d->phase_m += 2.0 * M_PI * fm / SR;
    if (d->phase_m > 2.0 * M_PI) d->phase_m -= 2.0 * M_PI;
    d->phase_s += 2.0 * M_PI * fs / SR;
    if (d->phase_s > 2.0 * M_PI) d->phase_s -= 2.0 * M_PI;
    float mi = x * cm, mq = -x * sm;
    float si = x * cs, sq = -x * ss;
    d->lpm_i += d->alpha * (mi - d->lpm_i);
    d->lpm_q += d->alpha * (mq - d->lpm_q);
    d->lps_i += d->alpha * (si - d->lps_i);
    d->lps_q += d->alpha * (sq - d->lps_q);
    float em = d->lpm_i * d->lpm_i + d->lpm_q * d->lpm_q;
    float es = d->lps_i * d->lps_i + d->lps_q * d->lps_q;
    int bit = (em > es) ? 1 : 0;
    float bit_samples = (float)SR / d->baud;
    if (d->state == 0) {
        if (bit == 0 && d->last_bit == 1) {
            d->state = 1;
            d->phase = 0.0f;
            d->next_thresh = 0.5f * bit_samples;
            d->bit_idx = 0;
            d->data_bits = 0;
        }
    } else {
        d->phase += 1.0f;
        if (d->phase >= d->next_thresh) {
            if (d->state == 1) {
                if (bit != 0) {
                    d->state = 0;
                } else {
                    d->state = 2;
                    d->bit_idx = 0;
                    d->next_thresh += bit_samples;
                }
            } else if (d->state == 2) {
                if (bit) d->data_bits |= (1 << d->bit_idx);
                d->bit_idx++;
                if (d->bit_idx >= 5) {
                    d->state = 3;
                    d->next_thresh += bit_samples;
                } else {
                    d->next_thresh += bit_samples;
                }
            } else if (d->state == 3) {
                if (bit == 1) rtty_process_code(d, d->data_bits);
                d->state = 0;
            }
        }
    }
    d->last_bit = bit;
}

static void rtty_feed_demod(RttyDemod *d, const float *samples, int n) {
    for (int i = 0; i < n; i++) {
        rtty_process_sample(d, samples[i]);
        if (d->samples_since_char < 100000000) d->samples_since_char++;
        if (!d->capture && d->line_len > 0 && d->samples_since_char > (int)(0.45 * SR)) {
            rtty_flush_line(d);
        }
    }
}

void rtty_configure(float baud, float shift, float mark, bool reverse) {
    if (baud < 10.0f) baud = 45.45f;
    if (baud > 300.0f) baud = 300.0f;
    if (shift < 50.0f) shift = 170.0f;
    if (shift > 1000.0f) shift = 1000.0f;
    if (mark < 500.0f) mark = 2125.0f;
    if (mark > 3000.0f) mark = 3000.0f;
    g_rtty_baud = baud;
    g_rtty_shift = shift;
    g_rtty_mark = mark;
    g_rtty_reverse = reverse;
    rtty_demod_init(&g_rtty);
}

void rtty_reset(void) {
    rtty_demod_init(&g_rtty);
}

void rtty_feed(const float *samples, int n) {
    rtty_feed_demod(&g_rtty, samples, n);
}

static int rtty_find_code(char c, const char *table) {
    for (int i = 0; i < 32; i++) {
        if (table[i] == c && i != 0x1B && i != 0x1F && i != 0x02) return i;
    }
    return -1;
}

static int rtty_append_bit(FloatBuf *out, int bit, double *phase, double bit_samples,
                           float mark_hz, float space_hz, double *time_acc) {
    double dur = bit ? 1.0 : 1.0;
    *time_acc += dur * bit_samples;
    int ns = (int)(*time_acc + 0.5);
    *time_acc -= ns;
    if (ns < 0) ns = 0;
    float f = bit ? mark_hz : space_hz;
    if (fbuf_reserve(out, out->len + ns) != 0) return -1;
    for (int i = 0; i < ns; i++) {
        out->data[out->len++] = (float)(0.78 * sin(*phase));
        *phase += 2.0 * M_PI * f / (double)SR;
        if (*phase > 2.0 * M_PI) *phase -= 2.0 * M_PI;
    }
    return 0;
}

static int rtty_append_bits(FloatBuf *out, const uint8_t *bits, int nbits, double *phase,
                            double bit_samples, float mark_hz, float space_hz, double *time_acc) {
    for (int i = 0; i < nbits; i++) {
        if (rtty_append_bit(out, bits[i], phase, bit_samples, mark_hz, space_hz, time_acc) != 0) return -1;
    }
    return 0;
}

int rtty_prepare_tx(const char *text, float baud, float shift, float mark, bool reverse, FloatBuf *out) {
    if (!text || !out) return -1;
    if (baud < 10.0f) baud = 45.45f;
    float fm = mark, fs = mark + shift;
    if (reverse) { float t = fm; fm = fs; fs = t; }
    double bit_samples = (double)SR / (double)baud;
    double phase = 0.0, time_acc = 0.0;
    uint8_t bits[512];
    int nb = 0;
    for (int i = 0; i < 20 && nb < 512; i++) bits[nb++] = 1;
    int shift_state = 0;
    char last = 0;
    for (const char *p = text; *p; p++) {
        char c = (char)toupper((unsigned char)*p);
        if (c == '\r') continue;
        if (c == '\n') {
            int codes[2] = {0x08, 0x02};
            for (int k = 0; k < 2; k++) {
                if (nb + 9 > 512) break;
                bits[nb++] = 0;
                for (int b = 0; b < 5; b++) bits[nb++] = (uint8_t)((codes[k] >> b) & 1);
                bits[nb++] = 1; bits[nb++] = 1;
            }
            last = c;
            continue;
        }
        int code = -1, need_shift = shift_state;
        if (c == ' ') {
            code = 0x04;
        } else {
            int fc = rtty_find_code(c, kFigs);
            int lc = rtty_find_code(c, kLtrs);
            if (fc >= 0 && !(c >= 'A' && c <= 'Z') && c != ' ' && c != '\n') {
                code = fc;
                need_shift = 1;
            } else if (lc >= 0) {
                code = lc;
                need_shift = 0;
            } else if (fc >= 0) {
                code = fc;
                need_shift = 1;
            } else {
                code = rtty_find_code('?', kFigs);
                need_shift = 1;
            }
        }
        if (code < 0) continue;
        if (need_shift != shift_state) {
            int sc = need_shift ? 0x1B : 0x1F;
            if (nb + 8 <= 512) {
                bits[nb++] = 0;
                for (int b = 0; b < 5; b++) bits[nb++] = (uint8_t)((sc >> b) & 1);
                bits[nb++] = 1; bits[nb++] = 1;
            }
            shift_state = need_shift;
        }
        if (nb + 8 <= 512) {
            bits[nb++] = 0;
            for (int b = 0; b < 5; b++) bits[nb++] = (uint8_t)((code >> b) & 1);
            bits[nb++] = 1; bits[nb++] = 1;
        }
        last = c;
    }
    for (int i = 0; i < 20 && nb < 512; i++) bits[nb++] = 1;
    int rc = 0;
    for (int i = 0; i < nb && rc == 0; i++) {
        time_acc += bit_samples;
        int ns = (int)(time_acc + 0.5);
        time_acc -= ns;
        if (ns < 0) ns = 0;
        float f = bits[i] ? fm : fs;
        if (fbuf_reserve(out, out->len + ns) != 0) { rc = -1; break; }
        for (int k = 0; k < ns; k++) {
            out->data[out->len++] = (float)(0.78 * sin(phase));
            phase += 2.0 * M_PI * f / (double)SR;
            if (phase > 2.0 * M_PI) phase -= 2.0 * M_PI;
        }
    }
    (void)last;
    return rc;
}

int rtty_selftest(void) {
    const char *msg = "CQ DE MM3NR TEST 599";
    FloatBuf b;
    fbuf_init(&b);
    if (rtty_prepare_tx(msg, 45.45f, 170.0f, 2125.0f, false, &b) != 0) {
        app_log_add(MODE_RTTY, LOG_ERROR, "RTTY self-test could not generate signal", 0, 0, 0, "");
        fbuf_free(&b);
        return -1;
    }
    for (int i = 0; i < b.len; i++) b.data[i] += 0.01f * sd_gauss();
    RttyDemod d;
    rtty_demod_init(&d);
    d.capture = 1;
    rtty_feed_demod(&d, b.data, b.len);
    d.cap[d.cap_len] = '\0';
    fbuf_free(&b);
    if (d.cap_len > 0) app_log_add(MODE_RTTY, LOG_RX, d.cap, 0, 0, 0, "");
    if (strstr(d.cap, "CQ DE MM3NR TEST 599")) {
        app_log_add(MODE_RTTY, LOG_INFO, "RTTY loopback self-test passed (45.45 baud, 170 Hz shift)", 0, 0, 0, "");
        return 0;
    }
    char info[256];
    snprintf(info, sizeof(info), "RTTY loopback self-test failed: decoded \"%s\"", d.cap);
    app_log_add(MODE_RTTY, LOG_ERROR, info, 0, 0, 0, "");
    return -1;
}
