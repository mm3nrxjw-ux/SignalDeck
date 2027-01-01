#include "app.h"
#include <ctype.h>

static const uint16_t kVaricode[128] = {
    0x2AB,0x2DB,0x2ED,0x377,0x2EB,0x35F,0x2EF,0x2FD,0x2FF,0x0EF,0x01D,0x36F,0x2DD,0x01F,0x375,0x3AB,
    0x2F7,0x2F5,0x3AD,0x3AF,0x35B,0x36B,0x36D,0x357,0x37B,0x37D,0x3D7,0x355,0x35D,0x3BB,0x2FB,0x37F,
    0x001,0x1FF,0x15F,0x1F5,0x1DB,0x2D5,0x2BB,0x17F,0x0FB,0x0F7,0x16F,0x1DF,0x075,0x035,0x057,0x1AF,
    0x0B7,0x0BD,0x0ED,0x0FF,0x177,0x15B,0x16B,0x1AD,0x1AB,0x1B7,0x0F5,0x1BD,0x1ED,0x055,0x1D7,0x2AF,
    0x2BD,0x07D,0x0EB,0x0AD,0x0B5,0x077,0x0DB,0x0FD,0x155,0x07F,0x1FD,0x17D,0x0D7,0x0BB,0x0DD,0x0AB,
    0x0D5,0x1DD,0x0AF,0x06F,0x06D,0x157,0x1B5,0x15D,0x175,0x17B,0x2AD,0x1F7,0x1EF,0x1FB,0x2BF,0x16D,
    0x2DF,0x00B,0x05F,0x02F,0x02D,0x003,0x03D,0x05B,0x02B,0x00D,0x1EB,0x0BF,0x01B,0x03B,0x00F,0x007,
    0x03F,0x1BF,0x015,0x017,0x005,0x037,0x07B,0x06B,0x0DF,0x05D,0x1D5,0x2B7,0x1BB,0x2B5,0x2D7,0x3B5
};

static int bitlen16(uint16_t v) {
    int n = 0;
    while (v) { n++; v >>= 1; }
    return n;
}

static char varicode_decode(int code, int len) {
    if (len <= 0 || len > 10) return 0;
    for (int i = 0; i < 128; i++) {
        if (bitlen16(kVaricode[i]) == len && kVaricode[i] == code) {
            if (i == 13 || i == 10) return '\n';
            if (i == 9) return ' ';
            if (i >= 32 && i < 127) return (char)i;
            return 0;
        }
    }
    return 0;
}

static float g_psk_tone = 1000.0f;

static int psk_append_silence(FloatBuf *out, int ns) {
    if (ns <= 0) return 0;
    if (fbuf_reserve(out, out->len + ns) != 0) return -1;
    memset(out->data + out->len, 0, (size_t)ns * sizeof(float));
    out->len += ns;
    return 0;
}

static int psk_append_bit(FloatBuf *out, int bit, double *carrier_phase, double *phase_off, float tone, int sps) {
    if (fbuf_reserve(out, out->len + sps) != 0) return -1;
    double start_off = *phase_off;
    double target_off = start_off + (bit == 0 ? M_PI : 0.0);
    for (int j = 0; j < sps; j++) {
        double frac = (double)(j + 1) / (double)sps;
        double blend = 0.5 * (1.0 - cos(M_PI * frac));
        double cur_off = start_off + (target_off - start_off) * blend;
        out->data[out->len++] = (float)(0.78 * cos(*carrier_phase + cur_off));
        *carrier_phase += 2.0 * M_PI * tone / (double)SR;
        if (*carrier_phase > 2.0 * M_PI) *carrier_phase -= 2.0 * M_PI;
    }
    *phase_off = fmod(target_off, 2.0 * M_PI);
    return 0;
}

int psk31_prepare_tx(const char *text, float tone, FloatBuf *out) {
    if (!text || !out) return -1;
    if (tone < 300.0f) tone = 1000.0f;
    if (tone > 2500.0f) tone = 2500.0f;
    const int sps = SR * 100 / 3125; /* 512 samples/symbol at 16 kHz */
    double carrier_phase = 0.0, phase_off = 0.0;
    if (psk_append_silence(out, (int)(0.06 * SR)) != 0) return -1;
    for (int i = 0; i < 32; i++) {
        if (psk_append_bit(out, 0, &carrier_phase, &phase_off, tone, sps) != 0) return -1;
    }
    for (const char *p = text; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c == '\r') continue;
        if (c == '\n') c = '\n';
        else if (c == '\t') c = ' ';
        else if (c < 32 || c > 126) c = '?';
        uint16_t code = kVaricode[c];
        int len = bitlen16(code);
        for (int b = len - 1; b >= 0; b--) {
            if (psk_append_bit(out, (code >> b) & 1, &carrier_phase, &phase_off, tone, sps) != 0) return -1;
        }
        if (psk_append_bit(out, 0, &carrier_phase, &phase_off, tone, sps) != 0) return -1;
        if (psk_append_bit(out, 0, &carrier_phase, &phase_off, tone, sps) != 0) return -1;
    }
    for (int i = 0; i < 16; i++) {
        if (psk_append_bit(out, 1, &carrier_phase, &phase_off, tone, sps) != 0) return -1;
    }
    if (psk_append_silence(out, (int)(0.06 * SR)) != 0) return -1;
    return 0;
}

static int psk_decode_candidate(const float *zr, const float *zi, int n, int ph, char *out, int out_sz, int *valid_count) {
    const int sps = 512;
    int nbits = 0;
    int acc = 0;
    int nbits_acc = 0;
    int valid = 0, invalid = 0;
    int pos = ph;
    float prev_r = 0.0f, prev_i = 0.0f;
    int have_prev = 0;
    int synced = 0, zero_run = 0;
    char *dst = out;
    int remain = out_sz - 1;
    while (pos + sps < n) {
        float r = zr[pos], im = zi[pos];
        if (have_prev) {
            float re = r * prev_r + im * prev_i;
            float imv = im * prev_r - r * prev_i;
            float ang = atan2f(imv, re);
            int bit = (fabsf(ang) > 1.5707963f) ? 0 : 1;
            if (!synced) {
                if (bit == 0) {
                    zero_run++;
                } else {
                    if (zero_run >= 8) {
                        synced = 1;
                        acc = 1;
                        nbits_acc = 1;
                        nbits = 1;
                        zero_run = 0;
                        prev_r = r;
                        prev_i = im;
                        pos += sps;
                        continue;
                    }
                    zero_run = 0;
                }
                prev_r = r;
                prev_i = im;
                pos += sps;
                continue;
            }
            acc = (acc << 1) | bit;
            nbits_acc++;
            nbits++;
            if (nbits_acc >= 2 && (acc & 3) == 0) {
                int code = acc >> 2;
                int len = nbits_acc - 2;
                if (len > 0) {
                    char c = varicode_decode(code, len);
                    if (c) {
                        valid++;
                        if (remain > 0) { *dst++ = c; remain--; }
                    } else {
                        invalid++;
                    }
                }
                acc = 0;
                nbits_acc = 0;
            }
            if (nbits_acc > 14) { acc = 0; nbits_acc = 0; }
        }
        prev_r = r;
        prev_i = im;
        have_prev = 1;
        pos += sps;
    }
    *dst = '\0';
    *valid_count = valid;
    return valid * 4 - invalid * 2;
}

static int psk31_decode_buffer(const float *samples, int n, float tone, char *out, int out_sz) {
    if (out_sz > 0) out[0] = '\0';
    if (n < 2048) return 0;
    float *zr = (float *)malloc((size_t)n * sizeof(float));
    float *zi = (float *)malloc((size_t)n * sizeof(float));
    if (!zr || !zi) { free(zr); free(zi); return 0; }
    float alpha = 1.0f - expf(-2.0f * (float)M_PI * 45.0f / (float)SR);
    double phase = 0.0;
    float lpi = 0.0f, lpq = 0.0f;
    for (int i = 0; i < n; i++) {
        float c = (float)cos(phase), s = (float)sin(phase);
        phase += 2.0 * M_PI * tone / (double)SR;
        if (phase > 2.0 * M_PI) phase -= 2.0 * M_PI;
        float mi = samples[i] * c, mq = -samples[i] * s;
        lpi += alpha * (mi - lpi);
        lpq += alpha * (mq - lpq);
        zr[i] = lpi;
        zi[i] = lpq;
    }
    int best_score = -1000000;
    int best_valid = 0;
    char best[4096];
    best[0] = '\0';
    char cand[4096];
    for (int ph = 0; ph < 512; ph += 4) {
        int valid = 0;
        int score = psk_decode_candidate(zr, zi, n, ph, cand, sizeof(cand), &valid);
        if (valid > best_valid || (valid == best_valid && score > best_score)) {
            best_score = score;
            best_valid = valid;
            snprintf(best, sizeof(best), "%s", cand);
        }
    }
    free(zr); free(zi);
    if (best_valid > 0) snprintf(out, out_sz, "%s", best);
    return best_valid;
}

typedef struct {
    FloatBuf buf;
    int active;
    int silence;
    float tone;
} PskRx;

static PskRx g_psk_rx;

void psk31_configure(float tone) {
    if (tone < 300.0f) tone = 1000.0f;
    if (tone > 2500.0f) tone = 2500.0f;
    g_psk_tone = tone;
    g_psk_rx.tone = tone;
}

void psk31_reset(void) {
    fbuf_free(&g_psk_rx.buf);
    memset(&g_psk_rx, 0, sizeof(g_psk_rx));
    fbuf_init(&g_psk_rx.buf);
    g_psk_rx.tone = g_psk_tone;
}

static void psk_flush_rx(void) {
    if (g_psk_rx.buf.len > SR / 2) {
        char text[4096];
        int valid = psk31_decode_buffer(g_psk_rx.buf.data, g_psk_rx.buf.len, g_psk_rx.tone, text, sizeof(text));
        if (valid > 0 && text[0]) {
            app_log_add(MODE_PSK31, LOG_RX, text, 0, 0, 0, "");
        }
    }
    fbuf_clear(&g_psk_rx.buf);
    g_psk_rx.active = 0;
    g_psk_rx.silence = 0;
}

void psk31_feed(const float *samples, int n) {
    if (n <= 0) return;
    float sum = 0.0f;
    for (int i = 0; i < n; i++) sum += samples[i] * samples[i];
    float rms = sqrtf(sum / (float)n);
    if (rms > 0.012f) {
        if (!g_psk_rx.active) {
            fbuf_clear(&g_psk_rx.buf);
            g_psk_rx.active = 1;
            g_psk_rx.silence = 0;
        }
        g_psk_rx.silence = 0;
    }
    if (g_psk_rx.active) {
        fbuf_append(&g_psk_rx.buf, samples, n);
        if (rms <= 0.012f) g_psk_rx.silence += n;
        if (g_psk_rx.silence > (int)(0.8 * SR) || g_psk_rx.buf.len > 40 * SR) {
            psk_flush_rx();
        }
    }
}

int psk31_selftest(void) {
    const char *msg = "CQ DE MM3NR TEST";
    FloatBuf b;
    fbuf_init(&b);
    if (psk31_prepare_tx(msg, 1000.0f, &b) != 0) {
        app_log_add(MODE_PSK31, LOG_ERROR, "PSK31 self-test could not generate signal", 0, 0, 0, "");
        fbuf_free(&b);
        return -1;
    }
    for (int i = 0; i < b.len; i++) b.data[i] += 0.008f * sd_gauss();
    char text[4096];
    int valid = psk31_decode_buffer(b.data, b.len, 1000.0f, text, sizeof(text));
    fbuf_free(&b);
    if (valid > 0 && text[0]) app_log_add(MODE_PSK31, LOG_RX, text, 0, 0, 0, "");
    if (strstr(text, "CQ DE MM3NR TEST")) {
        app_log_add(MODE_PSK31, LOG_INFO, "PSK31 loopback self-test passed (31.25 baud DBPSK)", 0, 0, 0, "");
        return 0;
    }
    char info[512];
    snprintf(info, sizeof(info), "PSK31 loopback self-test failed: decoded \"%s\"", text);
    app_log_add(MODE_PSK31, LOG_ERROR, info, 0, 0, 0, "");
    return -1;
}
