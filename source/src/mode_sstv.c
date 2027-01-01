#include "app.h"
#include <ctype.h>

typedef enum { SSTV_RGB = 0, SSTV_ROBOT36 = 1 } SstvKind;

typedef struct {
    const char *id;
    const char *label;
    int vis;
    int w, h;
    SstvKind kind;
    int color_seq[3]; /* 0=R, 1=G, 2=B */
    float sync_ms;
    float scan_ms;
    float gap_ms;
    float line_ms;
} SstvMode;

static const SstvMode kModes[] = {
    {"martin_m1", "Martin M1", 0x2C, 320, 256, SSTV_RGB, {1, 2, 0}, 4.862f, 146.432f, 0.572f, 446.446f},
    {"martin_m2", "Martin M2", 0x28, 160, 256, SSTV_RGB, {1, 2, 0}, 4.862f, 73.216f, 0.572f, 226.798f},
    {"scottie_s1", "Scottie S1", 0x3C, 320, 256, SSTV_RGB, {0, 1, 2}, 9.0f, 136.74f, 1.5f, 425.22f},
    {"scottie_s2", "Scottie S2", 0x38, 320, 256, SSTV_RGB, {0, 1, 2}, 9.0f, 86.564f, 1.5f, 274.692f},
    {"robot_36", "Robot 36", 0x08, 320, 240, SSTV_ROBOT36, {0, 1, 2}, 9.0f, 88.0f, 4.5f, 150.0f}
};
static const int kModeCount = (int)(sizeof(kModes) / sizeof(kModes[0]));

static const SstvMode *find_mode(const char *name) {
    if (!name) return &kModes[0];
    for (int i = 0; i < kModeCount; i++) {
        if (_stricmp(name, kModes[i].id) == 0) return &kModes[i];
        if (_stricmp(name, kModes[i].label) == 0) return &kModes[i];
    }
    if (_stricmp(name, "m1") == 0) return &kModes[0];
    if (_stricmp(name, "m2") == 0) return &kModes[1];
    if (_stricmp(name, "s1") == 0) return &kModes[2];
    if (_stricmp(name, "s2") == 0) return &kModes[3];
    if (_stricmp(name, "robot36") == 0) return &kModes[4];
    return &kModes[0];
}

static const SstvMode *find_mode_vis(int vis) {
    for (int i = 0; i < kModeCount; i++) if (kModes[i].vis == vis) return &kModes[i];
    return NULL;
}

int sstv_mode_dims(const char *mode_name, int *w, int *h, float *duration_s) {
    const SstvMode *m = find_mode(mode_name);
    if (w) *w = m->w;
    if (h) *h = m->h;
    if (duration_s) *duration_s = 0.9f + m->h * m->line_ms / 1000.0f;
    return 0;
}

void sstv_make_test_pattern(uint8_t *rgb, int w, int h) {
    static const uint8_t bars[8][3] = {
        {235,235,235}, {235,235,30}, {30,235,235}, {30,235,30},
        {235,30,235}, {235,30,30}, {30,30,235}, {20,20,20}
    };
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            int idx = (y * w + x) * 3;
            if (y < h / 2) {
                int b = x * 8 / w;
                if (b > 7) b = 7;
                rgb[idx] = bars[b][0]; rgb[idx + 1] = bars[b][1]; rgb[idx + 2] = bars[b][2];
            } else if (y < h * 3 / 4) {
                int v = x * 255 / (w - 1);
                int band = (y - h / 2) * 3 / (h / 4);
                if (band == 0) { rgb[idx] = v; rgb[idx + 1] = v; rgb[idx + 2] = v; }
                else if (band == 1) { rgb[idx] = v; rgb[idx + 1] = 0; rgb[idx + 2] = 255 - v; }
                else { rgb[idx] = 0; rgb[idx + 1] = v; rgb[idx + 2] = 255 - v; }
            } else {
                int cx = w / 2, cy = h - h / 8;
                int dx = x - cx, dy = y - cy;
                int on = (abs(dx) < 3 || abs(dy) < 3 || (dx * dx + dy * dy < (h / 12) * (h / 12) && dx * dx + dy * dy > (h / 12 - 4) * (h / 12 - 4)));
                if (on) { rgb[idx] = 245; rgb[idx + 1] = 245; rgb[idx + 2] = 245; }
                else { rgb[idx] = 18; rgb[idx + 1] = 24; rgb[idx + 2] = 34; }
            }
        }
    }
}

/* ---------------- TX ---------------- */

typedef struct {
    double phase;
    double carry;
} SstvGen;

static int sstv_append_tone(FloatBuf *out, SstvGen *g, float freq, double ms) {
    double total = g->carry + ms * (double)SR / 1000.0;
    int ns = (int)llround(total);
    g->carry = total - ns;
    if (ns <= 0) return 0;
    if (fbuf_reserve(out, out->len + ns) != 0) return -1;
    double inc = 2.0 * M_PI * (double)freq / (double)SR;
    for (int i = 0; i < ns; i++) {
        out->data[out->len++] = (float)(0.76 * sin(g->phase));
        g->phase += inc;
        if (g->phase > 2.0 * M_PI) g->phase -= 2.0 * M_PI;
    }
    return 0;
}

static int sstv_append_vis(FloatBuf *out, SstvGen *g, int vis) {
    if (sstv_append_tone(out, g, 1900.0f, 300.0) != 0) return -1;
    if (sstv_append_tone(out, g, 1200.0f, 10.0) != 0) return -1;
    if (sstv_append_tone(out, g, 1900.0f, 300.0) != 0) return -1;
    if (sstv_append_tone(out, g, 1200.0f, 30.0) != 0) return -1;
    int ones = 0;
    for (int b = 0; b < 7; b++) {
        int bit = (vis >> b) & 1;
        ones += bit;
        if (sstv_append_tone(out, g, bit ? 1100.0f : 1300.0f, 30.0) != 0) return -1;
    }
    int parity = ones & 1;
    if (sstv_append_tone(out, g, parity ? 1100.0f : 1300.0f, 30.0) != 0) return -1;
    if (sstv_append_tone(out, g, 1200.0f, 30.0) != 0) return -1;
    return 0;
}

static float rgb_to_freq(float v) {
    v = sd_clampf(v, 0.0f, 255.0f);
    return 1500.0f + 800.0f * v / 255.0f;
}

static int sstv_tx_scan(FloatBuf *out, SstvGen *g, const uint8_t *pixels, int count, double scan_ms) {
    double pixel_ms = scan_ms / (double)count;
    for (int i = 0; i < count; i++) {
        if (sstv_append_tone(out, g, rgb_to_freq((float)pixels[i]), pixel_ms) != 0) return -1;
    }
    return 0;
}

int sstv_prepare_tx(const char *mode_name, const uint8_t *rgb, int w, int h, FloatBuf *out) {
    if (!rgb || w <= 0 || h <= 0 || !out) return -1;
    const SstvMode *m = find_mode(mode_name);
    uint8_t *img = (uint8_t *)malloc((size_t)m->w * m->h * 3);
    if (!img) return -1;
    for (int y = 0; y < m->h; y++) {
        int sy = y * h / m->h;
        for (int x = 0; x < m->w; x++) {
            int sx = x * w / m->w;
            memcpy(img + (y * m->w + x) * 3, rgb + (sy * w + sx) * 3, 3);
        }
    }
    SstvGen g;
    memset(&g, 0, sizeof(g));
    int rc = sstv_append_tone(out, &g, 1900.0f, 50.0);
    if (rc == 0) rc = sstv_append_vis(out, &g, m->vis);
    if (m->kind == SSTV_RGB) {
        uint8_t *ch = (uint8_t *)malloc((size_t)m->w);
        if (!ch) { free(img); return -1; }
        for (int line = 0; line < m->h && rc == 0; line++) {
            rc = sstv_append_tone(out, &g, 1200.0f, m->sync_ms);
            if (rc != 0) break;
            rc = sstv_append_tone(out, &g, 1500.0f, m->gap_ms);
            for (int ci = 0; ci < 3 && rc == 0; ci++) {
                int color = m->color_seq[ci];
                for (int x = 0; x < m->w; x++) ch[x] = img[(line * m->w + x) * 3 + color];
                rc = sstv_tx_scan(out, &g, ch, m->w, m->scan_ms);
                if (rc == 0) rc = sstv_append_tone(out, &g, 1500.0f, m->gap_ms);
            }
        }
        free(ch);
    } else {
        float *Y = (float *)malloc((size_t)m->w * m->h * sizeof(float));
        float *Cb = (float *)malloc((size_t)m->w * m->h * sizeof(float));
        float *Cr = (float *)malloc((size_t)m->w * m->h * sizeof(float));
        uint8_t *ch = (uint8_t *)malloc((size_t)m->w);
        if (!Y || !Cb || !Cr || !ch) { free(Y); free(Cb); free(Cr); free(ch); free(img); return -1; }
        for (int i = 0; i < m->w * m->h; i++) {
            float r = img[i * 3], g = img[i * 3 + 1], b = img[i * 3 + 2];
            Y[i] = 0.299f * r + 0.587f * g + 0.114f * b;
            Cb[i] = 128.0f - 0.168736f * r - 0.331264f * g + 0.5f * b;
            Cr[i] = 128.0f + 0.5f * r - 0.418688f * g - 0.081312f * b;
        }
        for (int line = 0; line < m->h && rc == 0; line++) {
            rc = sstv_append_tone(out, &g, 1200.0f, 9.0);
            if (rc == 0) rc = sstv_append_tone(out, &g, 1500.0f, 3.0);
            for (int x = 0; x < m->w; x++) ch[x] = (uint8_t)sd_clampf(Y[line * m->w + x], 0.0f, 255.0f);
            if (rc == 0) rc = sstv_tx_scan(out, &g, ch, m->w, 88.0);
            if (rc == 0) rc = sstv_append_tone(out, &g, (line % 2 == 0) ? 1500.0f : 2300.0f, 4.5);
            if (rc == 0) rc = sstv_append_tone(out, &g, 1900.0f, 1.5);
            float *c = (line % 2 == 0) ? Cr : Cb;
            for (int x = 0; x < m->w; x++) ch[x] = (uint8_t)sd_clampf(c[line * m->w + x], 0.0f, 255.0f);
            if (rc == 0) rc = sstv_tx_scan(out, &g, ch, m->w, 44.0);
        }
        free(Y); free(Cb); free(Cr); free(ch);
    }
    if (rc == 0) rc = sstv_append_tone(out, &g, 1900.0f, 30.0);
    free(img);
    return rc;
}

/* ---------------- RX ---------------- */

static int hilbert_freq(const float *samples, int n, float **out_freq) {
    int N = 1;
    while (N < n) N <<= 1;
    float *re = (float *)calloc((size_t)N, sizeof(float));
    float *im = (float *)calloc((size_t)N, sizeof(float));
    float *freq = (float *)malloc((size_t)n * sizeof(float));
    if (!re || !im || !freq) { free(re); free(im); free(freq); return -1; }
    memcpy(re, samples, (size_t)n * sizeof(float));
    fft_radix2(re, im, N);
    for (int k = 1; k < N / 2; k++) { re[k] *= 2.0f; im[k] *= 2.0f; }
    for (int k = N / 2 + 1; k < N; k++) { re[k] = 0.0f; im[k] = 0.0f; }
    for (int k = 0; k < N; k++) im[k] = -im[k];
    fft_radix2(re, im, N);
    float inv = 1.0f / (float)N;
    for (int k = 0; k < N; k++) { re[k] *= inv; im[k] = -im[k] * inv; }
    float prev = atan2f(im[0], re[0]);
    freq[0] = 1700.0f;
    for (int i = 1; i < n; i++) {
        float ph = atan2f(im[i], re[i]);
        float d = ph - prev;
        if (d > (float)M_PI) d -= 2.0f * (float)M_PI;
        if (d < -(float)M_PI) d += 2.0f * (float)M_PI;
        freq[i] = d * (float)SR / (2.0f * (float)M_PI);
        prev = ph;
    }
    free(re); free(im);
    *out_freq = freq;
    return 0;
}

static double prefix_avg(const double *prefix, int n, double s, double e) {
    int si = (int)s, ei = (int)e;
    if (si < 0) si = 0;
    if (ei > n) ei = n;
    if (ei <= si) return 0.0;
    return (prefix[ei] - prefix[si]) / (double)(ei - si);
}

static int vis_check(const double *prefix, int n, int s, int *vis_out, double *err_out) {
    double ms = (double)SR / 1000.0;
    double S = (double)s;
    double l1 = prefix_avg(prefix, n, S - 610 * ms, S - 310 * ms);
    double br = prefix_avg(prefix, n, S - 310 * ms, S - 300 * ms);
    double l2 = prefix_avg(prefix, n, S - 300 * ms, S);
    double st = prefix_avg(prefix, n, S, S + 30 * ms);
    double sp = prefix_avg(prefix, n, S + 270 * ms, S + 300 * ms);
    if (fabs(l1 - 1900.0) > 140.0 || fabs(l2 - 1900.0) > 140.0) return 0;
    if (fabs(br - 1200.0) > 150.0 || fabs(st - 1200.0) > 160.0 || fabs(sp - 1200.0) > 160.0) return 0;
    int data = 0, ones = 0;
    double err = fabs(l1 - 1900.0) + fabs(l2 - 1900.0) + fabs(br - 1200.0) + fabs(st - 1200.0) + fabs(sp - 1200.0);
    for (int b = 0; b < 7; b++) {
        double v = prefix_avg(prefix, n, S + (30.0 + b * 30.0) * ms, S + (60.0 + b * 30.0) * ms);
        int bit = (v < 1200.0) ? 1 : 0;
        if (v > 1150.0 && v < 1250.0) return 0;
        data |= bit << b;
        ones += bit;
        err += fabs(v - (bit ? 1100.0 : 1300.0));
    }
    double pv = prefix_avg(prefix, n, S + 240.0 * ms, S + 270.0 * ms);
    int parity = (pv < 1200.0) ? 1 : 0;
    if ((ones & 1) != parity) return 0;
    err += fabs(pv - (parity ? 1100.0 : 1300.0));
    if (!find_mode_vis(data)) return 0;
    *vis_out = data;
    *err_out = err;
    return 1;
}

static int find_vis(const float *freq, int n, const SstvMode **mode_out, int *img_start) {
    double *prefix = (double *)malloc((size_t)(n + 1) * sizeof(double));
    if (!prefix) return -1;
    prefix[0] = 0.0;
    for (int i = 0; i < n; i++) prefix[i + 1] = prefix[i] + freq[i];
    double ms = (double)SR / 1000.0;
    int start = (int)(610.0 * ms);
    int end = n - (int)(310.0 * ms);
    int found_s = -1, found_vis = 0;
    double best_err = 1e30;
    for (int s = start; s <= end; s += 32) {
        int vis = 0; double err = 0;
        if (vis_check(prefix, n, s, &vis, &err)) {
            if (err < best_err) { best_err = err; found_s = s; found_vis = vis; }
        }
    }
    if (found_s >= 0) {
        int center = found_s;
        for (int s = center - 40; s <= center + 40; s += 4) {
            if (s < start || s > end) continue;
            int vis = 0; double err = 0;
            if (vis_check(prefix, n, s, &vis, &err) && err < best_err) {
                best_err = err; found_s = s; found_vis = vis;
            }
        }
    }
    free(prefix);
    if (found_s < 0) return -1;
    *mode_out = find_mode_vis(found_vis);
    *img_start = found_s + (int)(300.0 * ms);
    return 0;
}

static float sample_freq(const float *freq, int n, double pos) {
    int i = (int)llround(pos);
    if (i < 2) i = 2;
    if (i >= n - 2) i = n - 3;
    if (i < 0) return 1700.0f;
    float sum = freq[i - 2] + freq[i - 1] + freq[i] + freq[i + 1] + freq[i + 2];
    return sum / 5.0f;
}

static int find_line_sync(const float *freq, int n, double expected, double sync_ms, double search_ms) {
    double ms = (double)SR / 1000.0;
    int sync_n = (int)(sync_ms * ms);
    if (sync_n < 8) sync_n = 8;
    int search = (int)(search_ms * ms);
    int coarse_step = 8;
    double best = 1e30;
    int best_off = 0;
    for (int off = -search; off <= search; off += coarse_step) {
        int s = (int)expected + off;
        if (s < 0 || s + sync_n >= n) continue;
        double sum = 0.0;
        for (int i = 0; i < sync_n; i += 2) sum += fabs(freq[s + i] - 1200.0);
        sum /= (double)(sync_n / 2);
        if (sum < best) { best = sum; best_off = off; }
    }
    int center = best_off;
    for (int off = center - coarse_step; off <= center + coarse_step; off++) {
        int s = (int)expected + off;
        if (s < 0 || s + sync_n >= n) continue;
        double sum = 0.0;
        for (int i = 0; i < sync_n; i += 2) sum += fabs(freq[s + i] - 1200.0);
        sum /= (double)(sync_n / 2);
        if (sum < best) { best = sum; best_off = off; }
    }
    return (int)expected + best_off;
}

static void ycbcr_to_rgb(float y, float cb, float cr, uint8_t *rgb) {
    float r = y + 1.402f * (cr - 128.0f);
    float g = y - 0.344136f * (cb - 128.0f) - 0.714136f * (cr - 128.0f);
    float b = y + 1.772f * (cb - 128.0f);
    rgb[0] = (uint8_t)sd_clampf(r, 0.0f, 255.0f);
    rgb[1] = (uint8_t)sd_clampf(g, 0.0f, 255.0f);
    rgb[2] = (uint8_t)sd_clampf(b, 0.0f, 255.0f);
}

static int sstv_decode_freq(const float *freq, int n, const SstvMode *m, int img_start, uint8_t *rgb) {
    double ms = (double)SR / 1000.0;
    memset(rgb, 0, (size_t)m->w * m->h * 3);
    if (m->kind == SSTV_RGB) {
        double line_step = m->line_ms * ms;
        for (int line = 0; line < m->h; line++) {
            double expected = img_start + line * line_step;
            if (expected + 10 * ms >= n) break;
            int ls = find_line_sync(freq, n, expected, m->sync_ms, line == 0 ? 14.0 : 6.0);
            double t = ls + (m->sync_ms + m->gap_ms) * ms;
            for (int ci = 0; ci < 3; ci++) {
                int color = m->color_seq[ci];
                double pix = m->scan_ms * ms / (double)m->w;
                for (int x = 0; x < m->w; x++) {
                    float f = sample_freq(freq, n, t + (x + 0.5) * pix);
                    float v = sd_clampf((f - 1500.0f) * 255.0f / 800.0f, 0.0f, 255.0f);
                    rgb[(line * m->w + x) * 3 + color] = (uint8_t)v;
                }
                t += m->scan_ms * ms + m->gap_ms * ms;
            }
        }
    } else {
        float *Y = (float *)malloc((size_t)m->w * m->h * sizeof(float));
        float *chroma = (float *)malloc((size_t)m->w * m->h * sizeof(float));
        if (!Y || !chroma) { free(Y); free(chroma); return -1; }
        for (int i = 0; i < m->w * m->h; i++) { Y[i] = 128.0f; chroma[i] = 128.0f; }
        double line_step = 150.0 * ms;
        for (int line = 0; line < m->h; line++) {
            double expected = img_start + line * line_step;
            if (expected + 10 * ms >= n) break;
            int ls = find_line_sync(freq, n, expected, 9.0, line == 0 ? 14.0 : 6.0);
            double t = ls + 12.0 * ms;
            double ypix = 88.0 * ms / (double)m->w;
            for (int x = 0; x < m->w; x++) {
                float f = sample_freq(freq, n, t + (x + 0.5) * ypix);
                Y[line * m->w + x] = sd_clampf((f - 1500.0f) * 255.0f / 800.0f, 0.0f, 255.0f);
            }
            t = ls + (9.0 + 3.0 + 88.0 + 4.5 + 1.5) * ms;
            double cpix = 44.0 * ms / (double)m->w;
            for (int x = 0; x < m->w; x++) {
                float f = sample_freq(freq, n, t + (x + 0.5) * cpix);
                chroma[line * m->w + x] = sd_clampf((f - 1500.0f) * 255.0f / 800.0f, 0.0f, 255.0f);
            }
        }
        for (int line = 0; line < m->h; line++) {
            for (int x = 0; x < m->w; x++) {
                float y = Y[line * m->w + x];
                float cr, cb;
                if (line % 2 == 0) {
                    cr = chroma[line * m->w + x];
                    int ol = (line + 1 < m->h) ? line + 1 : (line > 0 ? line - 1 : line);
                    cb = chroma[ol * m->w + x];
                } else {
                    cb = chroma[line * m->w + x];
                    int el = (line > 0) ? line - 1 : (line + 1 < m->h ? line + 1 : line);
                    cr = chroma[el * m->w + x];
                }
                ycbcr_to_rgb(y, cb, cr, rgb + (line * m->w + x) * 3);
            }
        }
        free(Y); free(chroma);
    }
    return 0;
}

static int sstv_decode_buffer_internal(const float *samples, int n, uint8_t **rgb_out, int *w_out, int *h_out, const SstvMode **mode_out) {
    if (rgb_out) *rgb_out = NULL;
    if (n < SR * 5) return -1;
    float *freq = NULL;
    if (hilbert_freq(samples, n, &freq) != 0) return -1;
    const SstvMode *m = NULL;
    int img_start = 0;
    if (find_vis(freq, n, &m, &img_start) != 0 || !m) {
        free(freq);
        return -2;
    }
    uint8_t *rgb = (uint8_t *)calloc((size_t)m->w * m->h * 3, 1);
    if (!rgb) { free(freq); return -1; }
    sstv_decode_freq(freq, n, m, img_start, rgb);
    free(freq);
    if (rgb_out) *rgb_out = rgb; else free(rgb);
    if (w_out) *w_out = m->w;
    if (h_out) *h_out = m->h;
    if (mode_out) *mode_out = m;
    return 0;
}

int sstv_decode_offline(const float *samples, int n, int emit) {
    uint8_t *rgb = NULL;
    int w = 0, h = 0;
    const SstvMode *m = NULL;
    int rc = sstv_decode_buffer_internal(samples, n, &rgb, &w, &h, &m);
    if (rc != 0 || !rgb || !m) {
        free(rgb);
        if (emit) app_log_add(MODE_SSTV, LOG_ERROR, "SSTV WAV decode failed: no valid VIS/image found", 0, 0, 0, "");
        return -1;
    }
    if (emit) {
        char text[256];
        snprintf(text, sizeof(text), "Received %s image", m->label);
        app_log_add(MODE_SSTV, LOG_IMAGE, text, 0, 0, 0, m->id);
        app_set_sstv_image(rgb, w, h, m->id, 1.0f);
    }
    free(rgb);
    return 0;
}

static double image_psnr(const uint8_t *a, const uint8_t *b, int count) {
    double mse = 0.0;
    for (int i = 0; i < count; i++) {
        double d = (double)a[i] - (double)b[i];
        mse += d * d;
    }
    mse /= (double)count;
    if (mse < 1e-9) return 99.0;
    return 10.0 * log10(255.0 * 255.0 / mse);
}

int sstv_selftest(const char *mode_name) {
    const SstvMode *m = find_mode(mode_name);
    uint8_t *src = (uint8_t *)malloc((size_t)m->w * m->h * 3);
    if (!src) return -1;
    sstv_make_test_pattern(src, m->w, m->h);
    FloatBuf b;
    fbuf_init(&b);
    if (sstv_prepare_tx(m->id, src, m->w, m->h, &b) != 0) {
        app_log_add(MODE_SSTV, LOG_ERROR, "SSTV self-test could not generate audio", 0, 0, 0, "");
        fbuf_free(&b); free(src);
        return -1;
    }
    for (int i = 0; i < b.len; i++) b.data[i] += 0.006f * sd_gauss();
    uint8_t *dec = NULL;
    int w = 0, h = 0;
    const SstvMode *dm = NULL;
    int rc = sstv_decode_buffer_internal(b.data, b.len, &dec, &w, &h, &dm);
    fbuf_free(&b);
    if (rc != 0 || !dec || !dm) {
        char info[256];
        snprintf(info, sizeof(info), "SSTV loopback self-test failed (decode error %d)", rc);
        app_log_add(MODE_SSTV, LOG_ERROR, info, 0, 0, 0, "");
        free(src);
        return -1;
    }
    double psnr = image_psnr(src, dec, w * h * 3);
    char text[256];
    snprintf(text, sizeof(text), "Received %s image  (loopback PSNR %.1f dB)", dm->label, psnr);
    app_log_add(MODE_SSTV, LOG_IMAGE, text, 0, 0, 0, dm->id);
    app_set_sstv_image(dec, w, h, dm->id, 1.0f);
    free(dec); free(src);
    if (psnr > 14.0) {
        char info[256];
        snprintf(info, sizeof(info), "SSTV %s loopback self-test passed (%.1f dB)", dm->label, psnr);
        app_log_add(MODE_SSTV, LOG_INFO, info, 0, 0, 0, "");
        return 0;
    }
    app_log_add(MODE_SSTV, LOG_ERROR, "SSTV loopback self-test failed: image quality too low", 0, 0, 0, "");
    return -1;
}

/* ---------------- live RX ---------------- */

static struct {
    FloatBuf buf;
    int active;
    int silence;
} g_sstv_rx;

void sstv_reset(void) {
    fbuf_free(&g_sstv_rx.buf);
    memset(&g_sstv_rx, 0, sizeof(g_sstv_rx));
    fbuf_init(&g_sstv_rx.buf);
}

static void sstv_process_buffer(void) {
    if (g_sstv_rx.buf.len < SR * 5) { fbuf_clear(&g_sstv_rx.buf); g_sstv_rx.active = 0; return; }
    uint8_t *rgb = NULL;
    int w = 0, h = 0;
    const SstvMode *m = NULL;
    int rc = sstv_decode_buffer_internal(g_sstv_rx.buf.data, g_sstv_rx.buf.len, &rgb, &w, &h, &m);
    if (rc == 0 && rgb && m) {
        char text[256];
        snprintf(text, sizeof(text), "Received %s image", m->label);
        app_log_add(MODE_SSTV, LOG_IMAGE, text, 0, 0, 0, m->id);
        app_set_sstv_image(rgb, w, h, m->id, 1.0f);
        free(rgb);
    } else {
        app_log_add(MODE_SSTV, LOG_ERROR, "SSTV receive finished but no valid VIS/image was found", 0, 0, 0, "");
    }
    fbuf_clear(&g_sstv_rx.buf);
    g_sstv_rx.active = 0;
    g_sstv_rx.silence = 0;
}

void sstv_feed(const float *samples, int n) {
    if (n <= 0) return;
    float sum = 0.0f;
    for (int i = 0; i < n; i++) sum += samples[i] * samples[i];
    float rms = sqrtf(sum / (float)n);
    if (rms > 0.012f) {
        if (!g_sstv_rx.active) {
            fbuf_clear(&g_sstv_rx.buf);
            g_sstv_rx.active = 1;
            g_sstv_rx.silence = 0;
        }
        g_sstv_rx.silence = 0;
    }
    if (g_sstv_rx.active) {
        fbuf_append(&g_sstv_rx.buf, samples, n);
        if (rms <= 0.012f) g_sstv_rx.silence += n;
        if (g_sstv_rx.buf.len > 140 * SR) {
            int drop = g_sstv_rx.buf.len - 130 * SR;
            memmove(g_sstv_rx.buf.data, g_sstv_rx.buf.data + drop, (size_t)(g_sstv_rx.buf.len - drop) * sizeof(float));
            g_sstv_rx.buf.len -= drop;
        }
        EnterCriticalSection(&g_app.sstv_lock);
        g_app.sstv_progress = sd_clampf((float)g_sstv_rx.buf.len / (float)(40 * SR), 0.05f, 0.95f);
        LeaveCriticalSection(&g_app.sstv_lock);
        if (g_sstv_rx.silence > (int)(1.2 * SR)) {
            sstv_process_buffer();
        }
    }
}
