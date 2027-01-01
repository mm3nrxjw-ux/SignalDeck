#include "app.h"
#include <ctype.h>
#include "fano.h"

extern int mettab[2][256];
void unpack50(signed char *dat, int32_t *n1, int32_t *n2);
void unpackcall(int32_t ncall, char *call);
void unpackgrid(int32_t ngrid, char *grid);
void unpackpfx(int32_t nprefix, char *call);
void deinterleave(unsigned char *sym);

#define WSPR_SYMBOLS 162
#define WSPR_NSYM 162
#define WSPR_SLOT_S 120.0
#define WSPR_TX_START_S 2.0
#define WSPR_COMP_SR 375
#define WSPR_BIN_HZ (375.0f / 256.0f)
#define WSPR_TONE_HZ (12000.0f / 8192.0f)
#define WSPR_TX_SAMPLES 1769472

static const uint8_t kSync[WSPR_SYMBOLS] = {
    1,1,0,0,0,0,0,0,1,0,0,0,1,1,1,0,0,0,1,0,0,1,0,1,1,1,
    1,0,0,0,0,0,0,0,1,0,0,1,0,1,0,0,
    0,0,0,0,1,0,1,1,0,0,1,1,0,1,0,0,0,1,1,0,1,0,0,0,0,1,
    1,0,1,0,1,0,1,0,1,0,0,1,0,0,1,0,
    1,1,0,0,0,1,1,0,1,0,1,0,0,0,1,0,0,0,0,0,1,0,0,1,0,0,
    1,1,1,0,1,1,0,0,1,1,0,1,0,0,0,1,
    1,1,0,0,0,0,0,1,0,1,0,0,1,1,0,0,0,0,0,0,0,1,1,0,1,0,
    1,1,0,0,0,1,1,0,0,0
};

typedef struct {
    float *re;
    float *im;
    int n;
} CplxBuf;

static CplxBuf g_iq;

static int bitrev8(int x) {
    int r = 0;
    for (int i = 0; i < 8; i++) { r = (r << 1) | (x & 1); x >>= 1; }
    return r;
}

static void design_lowpass(float *h, int n, float fc, float fs) {
    int M = (n - 1) / 2;
    float sum = 0.0f;
    float wc = 2.0f * (float)M_PI * fc / fs;
    for (int i = 0; i < n; i++) {
        int x = i - M;
        float s = (x == 0) ? 1.0f : sinf(wc * x) / (wc * x);
        float w = 0.54f - 0.46f * cosf(2.0f * (float)M_PI * i / (n - 1));
        h[i] = s * w;
        sum += h[i];
    }
    for (int i = 0; i < n; i++) h[i] /= sum;
}

static int wspr_downconvert(const float *samples, int n, CplxBuf *out) {
    memset(out, 0, sizeof(*out));
    if (n < 16000) return -1;
    float *ci = (float *)malloc((size_t)n * sizeof(float));
    float *cq = (float *)malloc((size_t)n * sizeof(float));
    if (!ci || !cq) { free(ci); free(cq); return -1; }
    double w = 2.0 * M_PI * 1500.0 / SR;
    for (int i = 0; i < n; i++) {
        double ph = w * i;
        float c = (float)cos(ph), s = (float)sin(ph);
        ci[i] = samples[i] * c;
        cq[i] = -samples[i] * s;
    }
    const int N1 = 129;
    float h1[N1];
    design_lowpass(h1, N1, 200.0f, (float)SR);
    int n1 = n / 8;
    float *bi = (float *)calloc((size_t)n1, sizeof(float));
    float *bq = (float *)calloc((size_t)n1, sizeof(float));
    if (!bi || !bq) { free(ci); free(cq); free(bi); free(bq); return -1; }
    int half1 = N1 / 2;
    for (int k = 0; k < n1; k++) {
        int idx = k * 8;
        float si = 0.0f, sq = 0.0f;
        for (int j = 0; j < N1; j++) {
            int p = idx + j - half1;
            if (p >= 0 && p < n) {
                si += h1[j] * ci[p];
                sq += h1[j] * cq[p];
            }
        }
        bi[k] = si;
        bq[k] = sq;
    }
    free(ci); free(cq);
    const int N2 = 65;
    float h2[N2];
    design_lowpass(h2, N2, 145.0f, 2000.0f);
    float *fi = (float *)calloc((size_t)n1, sizeof(float));
    float *fq = (float *)calloc((size_t)n1, sizeof(float));
    if (!fi || !fq) { free(bi); free(bq); free(fi); free(fq); return -1; }
    int half2 = N2 / 2;
    for (int k = 0; k < n1; k++) {
        float si = 0.0f, sq = 0.0f;
        for (int j = 0; j < N2; j++) {
            int p = k + j - half2;
            if (p >= 0 && p < n1) {
                si += h2[j] * bi[p];
                sq += h2[j] * bq[p];
            }
        }
        fi[k] = si;
        fq[k] = sq;
    }
    free(bi); free(bq);
    double ratio = 2000.0 / (double)WSPR_COMP_SR;
    int no = (int)((n1 - 1) / ratio);
    if (no < 1) { free(fi); free(fq); return -1; }
    out->re = (float *)malloc((size_t)no * sizeof(float));
    out->im = (float *)malloc((size_t)no * sizeof(float));
    if (!out->re || !out->im) { free(fi); free(fq); free(out->re); free(out->im); memset(out, 0, sizeof(*out)); return -1; }
    for (int k = 0; k < no; k++) {
        double pos = k * ratio;
        int i0 = (int)pos;
        float frac = (float)(pos - i0);
        if (i0 >= n1 - 1) {
            out->re[k] = fi[n1 - 1];
            out->im[k] = fq[n1 - 1];
        } else {
            out->re[k] = fi[i0] + (fi[i0 + 1] - fi[i0]) * frac;
            out->im[k] = fq[i0] + (fq[i0 + 1] - fq[i0]) * frac;
        }
    }
    out->n = no;
    free(fi); free(fq);
    return 0;
}

static void cplx_free(CplxBuf *b) {
    free(b->re); free(b->im);
    memset(b, 0, sizeof(*b));
}

static void fft256_mag(const float *re_in, const float *im_in, float *mag) {
    float re[256], im[256];
    memcpy(re, re_in, 256 * sizeof(float));
    memcpy(im, im_in, 256 * sizeof(float));
    fft_radix2(re, im, 256);
    for (int i = 0; i < 256; i++) mag[i] = sqrtf(re[i] * re[i] + im[i] * im[i]);
}

static float wspr_sync_at(const CplxBuf *iq, int lag, int k) {
    if (k < 0 || k > 252) return -1.0f;
    float acc = 0.0f, tot = 0.0f;
    float mag[256];
    for (int i = 0; i < WSPR_SYMBOLS; i++) {
        int pos = lag + i * 256;
        if (pos < 0 || pos + 256 > iq->n) break;
        fft256_mag(iq->re + pos, iq->im + pos, mag);
        float cmet = (mag[k + 1] + mag[k + 3]) - (mag[k] + mag[k + 2]);
        acc += (kSync[i] ? 1.0f : -1.0f) * cmet;
        tot += mag[k] + mag[k + 1] + mag[k + 2] + mag[k + 3];
    }
    return tot > 1e-12f ? acc / tot : -1.0f;
}

static int wspr_try_decode(const CplxBuf *iq, int lag, int k, float score, char *text, int text_sz, float *out_dt, float *out_df, float *out_snr) {
    float mag[256];
    float fsymb[WSPR_SYMBOLS];
    float sum = 0.0f, sum2 = 0.0f;
    for (int i = 0; i < WSPR_SYMBOLS; i++) {
        int pos = lag + i * 256;
        if (pos < 0 || pos + 256 > iq->n) return -1;
        fft256_mag(iq->re + pos, iq->im + pos, mag);
        float p0 = mag[k], p1 = mag[k + 1], p2 = mag[k + 2], p3 = mag[k + 3];
        float v = kSync[i] ? (p3 - p1) : (p2 - p0);
        fsymb[i] = v;
        sum += v;
        sum2 += v * v;
    }
    float mean = sum / WSPR_SYMBOLS;
    float var = sum2 / WSPR_SYMBOLS - mean * mean;
    if (var < 1e-12f) return -1;
    float std = sqrtf(var);
    unsigned char symbols[WSPR_SYMBOLS];
    for (int i = 0; i < WSPR_SYMBOLS; i++) {
        float v = 45.0f * (fsymb[i] - mean) / std;
        if (v > 127.0f) v = 127.0f;
        if (v < -128.0f) v = -128.0f;
        symbols[i] = (unsigned char)(v + 128.0f);
    }
    deinterleave(symbols);
    unsigned char decdata[16];
    memset(decdata, 0, sizeof(decdata));
    unsigned int metric = 0, cycles = 0, maxnp = 0;
    int rc = fano(&metric, &cycles, &maxnp, decdata, symbols, 81, mettab, 60, 10000);
    if (rc != 0) return -1;
    signed char message[11];
    for (int i = 0; i < 11; i++) message[i] = (decdata[i] > 127) ? (signed char)(decdata[i] - 256) : (signed char)decdata[i];
    int32_t n1 = 0, n2 = 0;
    unpack50(message, &n1, &n2);
    char call[16], grid[8], grid6[8], cdbm[8], out[64];
    memset(call, 0, sizeof(call)); memset(grid, 0, sizeof(grid));
    unpackcall(n1, call);
    unpackgrid(n2, grid);
    int ntype = (n2 & 127) - 64;
    int ndbm = 0;
    if (ntype >= 0 && ntype <= 62) {
        int nu = ntype % 10;
        if (nu == 0 || nu == 3 || nu == 7) {
            ndbm = ntype;
            snprintf(out, sizeof(out), "%s %s %d", call, grid, ndbm);
        } else {
            int nadd = nu;
            if (nu > 3) nadd = nu - 3;
            if (nu > 7) nadd = nu - 7;
            int32_t n3 = n2 / 128 + 32768 * (nadd - 1);
            unpackpfx(n3, call);
            ndbm = ntype - nadd;
            snprintf(out, sizeof(out), "%s %d", call, ndbm);
        }
    } else if (ntype < 0) {
        ndbm = -(ntype + 1);
        int h = (n2 - ntype - 64) / 128;
        snprintf(grid6, sizeof(grid6), "%.5s", call + 5);
        snprintf(out, sizeof(out), "hash:%d %s %d", h, grid6, ndbm);
    } else {
        return -1;
    }
    snprintf(text, text_sz, "%s", out);
    if (out_dt) *out_dt = (float)lag / (float)WSPR_COMP_SR - (float)WSPR_TX_START_S;
    if (out_df) *out_df = 1500.0f + (float)k * WSPR_BIN_HZ;
    if (out_snr) *out_snr = sd_clampf(-26.0f + 30.0f * score, -30.0f, 10.0f);
    return 0;
}

typedef struct {
    int lag;
    int k;
    float score;
} WsprCand;

static void insert_cand(WsprCand *list, int *count, int max, int lag, int k, float score) {
    if (score < 0.07f) return;
    for (int i = 0; i < *count; i++) {
        if (abs(list[i].k - k) <= 1 && abs(list[i].lag - lag) <= 24) return;
    }
    if (*count < max) {
        list[*count].lag = lag;
        list[*count].k = k;
        list[*count].score = score;
        (*count)++;
    } else {
        int worst = 0;
        for (int i = 1; i < max; i++) if (list[i].score < list[worst].score) worst = i;
        if (score > list[worst].score) {
            list[worst].lag = lag;
            list[worst].k = k;
            list[worst].score = score;
        }
    }
}

static int wspr_decode_iq(CplxBuf *iq, int emit, int is_selftest, char *first, int first_sz) {
    WsprCand cands[24];
    int nc = 0;
    float mag[256];
    int lag_min = (int)(0.4 * WSPR_COMP_SR);
    int lag_max = (int)(3.8 * WSPR_COMP_SR);
    if (lag_max + WSPR_SYMBOLS * 256 > iq->n) lag_max = iq->n - WSPR_SYMBOLS * 256;
    if (lag_max < lag_min) return 0;
    for (int lag = lag_min; lag <= lag_max; lag += 16) {
        float acc[253], tot[253];
        memset(acc, 0, sizeof(acc));
        memset(tot, 0, sizeof(tot));
        int blocks = 0;
        for (int i = 0; i < WSPR_SYMBOLS; i++) {
            int pos = lag + i * 256;
            if (pos < 0 || pos + 256 > iq->n) break;
            fft256_mag(iq->re + pos, iq->im + pos, mag);
            float sgn = kSync[i] ? 1.0f : -1.0f;
            for (int k = 0; k <= 252; k++) {
                float p0 = mag[k], p1 = mag[k + 1], p2 = mag[k + 2], p3 = mag[k + 3];
                acc[k] += sgn * ((p1 + p3) - (p0 + p2));
                tot[k] += p0 + p1 + p2 + p3;
            }
            blocks++;
        }
        if (blocks < WSPR_SYMBOLS) continue;
        int best_k = 0;
        float best_s = -1.0f;
        for (int k = 0; k <= 252; k++) {
            if (tot[k] < 1e-9f) continue;
            float s = acc[k] / tot[k];
            if (s > best_s) { best_s = s; best_k = k; }
        }
        insert_cand(cands, &nc, 24, lag, best_k, best_s);
        if (best_k > 4) {
            float s2 = (tot[best_k - 4] > 1e-9f) ? acc[best_k - 4] / tot[best_k - 4] : -1.0f;
            insert_cand(cands, &nc, 24, lag, best_k - 4, s2);
        }
        if (best_k < 248) {
            float s2 = (tot[best_k + 4] > 1e-9f) ? acc[best_k + 4] / tot[best_k + 4] : -1.0f;
            insert_cand(cands, &nc, 24, lag, best_k + 4, s2);
        }
    }
    for (int i = 0; i < nc; i++) {
        for (int j = i + 1; j < nc; j++) {
            if (cands[j].score > cands[i].score) {
                WsprCand t = cands[i]; cands[i] = cands[j]; cands[j] = t;
            }
        }
    }
    char decoded[8][64];
    int ndec = 0;
    int count = 0;
    if (first && first_sz > 0) first[0] = '\0';
    for (int ci = 0; ci < nc && ci < 12; ci++) {
        int base_lag = cands[ci].lag;
        int k = cands[ci].k;
        float best_score = cands[ci].score;
        int best_lag = base_lag;
        for (int dl = -16; dl <= 16; dl += 2) {
            int lag = base_lag + dl;
            if (lag < 0 || lag + WSPR_SYMBOLS * 256 > iq->n) continue;
            float s = wspr_sync_at(iq, lag, k);
            if (s > best_score) { best_score = s; best_lag = lag; }
        }
        char text[64];
        float dt = 0, df = 0, snr = 0;
        if (wspr_try_decode(iq, best_lag, k, best_score, text, sizeof(text), &dt, &df, &snr) != 0) continue;
        bool dup = false;
        for (int d = 0; d < ndec; d++) if (strcmp(decoded[d], text) == 0) dup = true;
        if (dup) continue;
        if (ndec < 8) snprintf(decoded[ndec++], sizeof(decoded[0]), "%s", text);
        count++;
        if (first && first_sz > 0 && first[0] == '\0') snprintf(first, first_sz, "%s", text);
        if (emit) {
            app_log_add(MODE_WSPR, LOG_DECODE, text, snr, dt, df, "WSPR");
        }
    }
    (void)is_selftest;
    return count;
}

static int wspr_decode_buffer(const float *samples, int n, int emit, char *first, int first_sz) {
    CplxBuf iq;
    if (wspr_downconvert(samples, n, &iq) != 0) return 0;
    int count = wspr_decode_iq(&iq, emit, 0, first, first_sz);
    cplx_free(&iq);
    return count;
}

int wspr_decode_offline(const float *samples, int n, int emit) {
    int slot = (int)(WSPR_SLOT_S * SR);
    int total = 0;
    int pos = 0;
    while (pos < n) {
        int chunk = n - pos;
        if (chunk > slot) chunk = slot;
        total += wspr_decode_buffer(samples + pos, chunk, emit, NULL, 0);
        pos += chunk;
    }
    return total;
}

/* ---------------- WSPR transmitter ---------------- */

static int wspr_alpha(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'Z') return 10 + (c - 'A');
    if (c == ' ') return 36;
    return -1;
}

static int wspr_encode_word(const char *call_in, const char *grid_in, int dbm, uint64_t *out_n) {
    char call[8];
    memset(call, 0, sizeof(call));
    char raw[16];
    snprintf(raw, sizeof(raw), "%s", call_in ? call_in : "");
    for (char *p = raw; *p; p++) *p = (char)toupper((unsigned char)*p);
    int len = (int)strlen(raw);
    if (len > 6) return -1;
    if (len >= 3 && !(raw[2] >= '0' && raw[2] <= '9') && len >= 2 && raw[1] >= '0' && raw[1] <= '9') {
        call[0] = ' ';
        memcpy(call + 1, raw, (size_t)len);
    } else {
        memcpy(call, raw, (size_t)len);
    }
    for (int i = (int)strlen(call); i < 6; i++) call[i] = ' ';
    call[6] = '\0';
    int c[6];
    for (int i = 0; i < 6; i++) {
        c[i] = wspr_alpha(call[i]);
        if (c[i] < 0) return -1;
    }
    if (!(c[2] < 10 && c[3] >= 10 && c[4] >= 10 && c[5] >= 10)) return -1;
    uint64_t ncall = (uint64_t)c[0];
    ncall = 36 * ncall + (uint64_t)c[1];
    ncall = 10 * ncall + (uint64_t)c[2];
    ncall = 27 * ncall + (uint64_t)(c[3] - 10);
    ncall = 27 * ncall + (uint64_t)(c[4] - 10);
    ncall = 27 * ncall + (uint64_t)(c[5] - 10);

    char g[8];
    memset(g, 0, sizeof(g));
    snprintf(g, sizeof(g), "%s", grid_in ? grid_in : "");
    for (char *p = g; *p; p++) *p = (char)toupper((unsigned char)*p);
    if (strlen(g) != 4) return -1;
    if (g[0] < 'A' || g[0] > 'R' || g[1] < 'A' || g[1] > 'R' || g[2] < '0' || g[2] > '9' || g[3] < '0' || g[3] > '9') return -1;
    int gl0 = g[0] - 'A', gl1 = g[1] - 'A', gl2 = g[2] - '0', gl3 = g[3] - '0';
    uint64_t nloc = (uint64_t)((179 - 10 * gl0 - gl2) * 180 + 10 * gl1 + gl3);
    if (dbm < 0) dbm = 0;
    if (dbm > 60) dbm = 60;
    static const int corr[10] = {0, -1, 1, 0, -1, 2, 1, 0, -1, 1};
    int ndbm = dbm + corr[dbm % 10] + 64;
    *out_n = (ncall << 22) | (nloc << 7) | (uint64_t)ndbm;
    return 0;
}

static uint32_t parity32(uint32_t x) {
    x ^= x >> 16; x ^= x >> 8; x ^= x >> 4; x ^= x >> 2; x ^= x >> 1;
    return x & 1;
}

static void wspr_make_symbols(const char *call, const char *grid, int dbm, uint8_t *symbols) {
    uint64_t n = 0;
    if (wspr_encode_word(call, grid, dbm, &n) != 0) {
        wspr_encode_word("N0CALL", "FN31", 30, &n);
    }
    uint8_t conv[162];
    uint32_t r0 = 0, r1 = 0;
    int idx = 0;
    for (int i = 0; i < 81; i++) {
        uint32_t bit;
        if (i < 50) bit = (uint32_t)((n >> (49 - i)) & 1);
        else bit = 0;
        r0 = (r0 << 1) | bit;
        r1 = (r1 << 1) | bit;
        conv[idx++] = (uint8_t)parity32(r0 & 0xF2D05351u);
        conv[idx++] = (uint8_t)parity32(r1 & 0xE4613C47u);
    }
    uint8_t inter[162];
    int si = 0;
    for (int i = 0; i < 256; i++) {
        int di = bitrev8(i);
        if (di < 162) inter[di] = conv[si++];
    }
    for (int i = 0; i < 162; i++) {
        symbols[i] = (uint8_t)(kSync[i] + 2 * inter[i]);
    }
}

static int wspr_synth_slot(const char *call, const char *grid, int dbm, FloatBuf *out) {
    uint8_t symbols[162];
    wspr_make_symbols(call, grid, dbm, symbols);
    int slot_samples = (int)(WSPR_SLOT_S * SR);
    int start = (int)(WSPR_TX_START_S * SR);
    float *slot = (float *)calloc((size_t)slot_samples, sizeof(float));
    if (!slot) return -1;
    double phase = 0.0;
    double sps = 8192.0 * (double)SR / 12000.0;
    int total = (int)llround(162.0 * sps);
    if (start + total > slot_samples) total = slot_samples - start;
    for (int i = 0; i < total; i++) {
        int sym = (int)(i / sps);
        if (sym > 161) sym = 161;
        double f = 1500.0 + symbols[sym] * WSPR_TONE_HZ;
        slot[start + i] = (float)(0.82 * sin(phase));
        phase += 2.0 * M_PI * f / (double)SR;
    }
    int ramp = (int)(0.005 * SR);
    for (int i = 0; i < ramp; i++) {
        float env = (float)i / (float)ramp;
        slot[start + i] *= env;
        slot[start + total - 1 - i] *= env;
    }
    int rc = fbuf_append(out, slot, slot_samples);
    free(slot);
    return rc;
}

int wspr_prepare_tx(const char *call, const char *grid, int dbm, FloatBuf *out) {
    return wspr_synth_slot(call, grid, dbm, out);
}

/* ---------------- Real-time WSPR slot receiver ---------------- */

static struct {
    bool collecting;
    double current_slot;
    float *buf;
    int len;
    int cap;
} g_wspr_rx;

void wspr_reset(void) {
    free(g_wspr_rx.buf);
    memset(&g_wspr_rx, 0, sizeof(g_wspr_rx));
    g_wspr_rx.cap = (int)(118.0 * SR);
    g_wspr_rx.buf = (float *)calloc((size_t)g_wspr_rx.cap, sizeof(float));
}

void wspr_feed(const float *samples, int n, double utc) {
    if (!g_wspr_rx.buf || n <= 0) return;
    double period = WSPR_SLOT_S;
    double slot_start = floor(utc / period) * period;
    double into = utc - slot_start;
    if (!g_wspr_rx.collecting) {
        if (into > 1.6 && into < period - 0.2) return;
        g_wspr_rx.collecting = true;
        g_wspr_rx.current_slot = slot_start;
        int off = (int)(into * SR);
        if (off > g_wspr_rx.cap) off = g_wspr_rx.cap;
        if (off < 0) off = 0;
        memset(g_wspr_rx.buf, 0, (size_t)off * sizeof(float));
        g_wspr_rx.len = off;
    } else if (slot_start != g_wspr_rx.current_slot) {
        if (g_wspr_rx.len > 110 * SR) {
            wspr_decode_buffer(g_wspr_rx.buf, g_wspr_rx.len, 1, NULL, 0);
        }
        g_wspr_rx.collecting = false;
        g_wspr_rx.len = 0;
        if (into < 1.6) {
            g_wspr_rx.collecting = true;
            g_wspr_rx.current_slot = slot_start;
            int off = (int)(into * SR);
            if (off > g_wspr_rx.cap) off = g_wspr_rx.cap;
            memset(g_wspr_rx.buf, 0, (size_t)off * sizeof(float));
            g_wspr_rx.len = off;
        }
        if (!g_wspr_rx.collecting) return;
    }
    int space = g_wspr_rx.cap - g_wspr_rx.len;
    int take = n < space ? n : space;
    if (take > 0) {
        memcpy(g_wspr_rx.buf + g_wspr_rx.len, samples, (size_t)take * sizeof(float));
        g_wspr_rx.len += take;
    }
    if (g_wspr_rx.len >= (int)(114.5 * SR)) {
        wspr_decode_buffer(g_wspr_rx.buf, g_wspr_rx.len, 1, NULL, 0);
        g_wspr_rx.collecting = false;
        g_wspr_rx.len = 0;
    }
}

int wspr_selftest(void) {
    FloatBuf b;
    fbuf_init(&b);
    char msg[64];
    snprintf(msg, sizeof(msg), "%s %s 30", g_app.callsign, g_app.grid);
    if (wspr_prepare_tx(g_app.callsign, g_app.grid, 30, &b) != 0) {
        app_log_add(MODE_WSPR, LOG_ERROR, "WSPR self-test could not generate signal", 0, 0, 0, "");
        fbuf_free(&b);
        return -1;
    }
    for (int i = 0; i < b.len; i++) b.data[i] += 0.008f * sd_gauss();
    char first[64];
    int count = wspr_decode_buffer(b.data, b.len, 1, first, sizeof(first));
    fbuf_free(&b);
    if (count > 0) {
        char info[256];
        snprintf(info, sizeof(info), "WSPR loopback self-test passed: decoded \"%s\"", first);
        app_log_add(MODE_WSPR, LOG_INFO, info, 0, 0, 0, "");
        return 0;
    }
    app_log_add(MODE_WSPR, LOG_ERROR, "WSPR loopback self-test failed: no decode", 0, 0, 0, "");
    return -1;
}
