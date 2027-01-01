#include "app.h"
#include <time.h>

char *stpcpy(char *dst, const char *src) {
    while ((*dst = *src) != '\0') { dst++; src++; }
    return dst;
}

static uint32_t g_rng = 0x12345678u;

uint32_t sd_rand(void) {
    g_rng = g_rng * 1664525u + 1013904223u;
    return g_rng;
}

void sd_srand(uint32_t seed) { g_rng = seed ? seed : 1; }

float sd_randf(void) { return (float)(sd_rand() >> 8) / 16777216.0f; }

float sd_gauss(void) {
    float u1 = sd_randf();
    float u2 = sd_randf();
    if (u1 < 1e-7f) u1 = 1e-7f;
    return sqrtf(-2.0f * logf(u1)) * cosf(6.28318530718f * u2);
}

float sd_clampf(float x, float lo, float hi) {
    if (x < lo) return lo;
    if (x > hi) return hi;
    return x;
}

int sd_clampi(int x, int lo, int hi) {
    if (x < lo) return lo;
    if (x > hi) return hi;
    return x;
}

double sd_utc_now(void) {
    FILETIME ft;
    GetSystemTimePreciseAsFileTime(&ft);
    ULARGE_INTEGER uli;
    uli.LowPart = ft.dwLowDateTime;
    uli.HighPart = ft.dwHighDateTime;
    return (double)(uli.QuadPart - 116444736000000000ULL) / 10000000.0;
}

void sd_utc_hms(double utc, char *out, int out_sz) {
    time_t t = (time_t)utc;
    struct tm tmv;
    gmtime_s(&tmv, &t);
    snprintf(out, out_sz, "%02d:%02d:%02d", tmv.tm_hour, tmv.tm_min, tmv.tm_sec);
}

void sd_local_time_hms(char *out, int out_sz) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    snprintf(out, out_sz, "%02d:%02d:%02d", st.wHour, st.wMinute, st.wSecond);
}

double sd_wrap_utc(double t, double period) {
    double r = fmod(t, period);
    if (r < 0) r += period;
    return r;
}

void sd_sleep_ms(int ms) { Sleep((DWORD)ms); }

void fbuf_init(FloatBuf *b) {
    memset(b, 0, sizeof(*b));
}

void fbuf_free(FloatBuf *b) {
    free(b->data);
    memset(b, 0, sizeof(*b));
}

void fbuf_clear(FloatBuf *b) { b->len = 0; }

int fbuf_reserve(FloatBuf *b, int n) {
    if (n <= b->cap) return 0;
    int nc = b->cap ? b->cap : 1024;
    while (nc < n) nc *= 2;
    float *p = (float *)realloc(b->data, (size_t)nc * sizeof(float));
    if (!p) return -1;
    b->data = p;
    b->cap = nc;
    return 0;
}

int fbuf_append(FloatBuf *b, const float *x, int n) {
    if (n <= 0) return 0;
    if (fbuf_reserve(b, b->len + n) != 0) return -1;
    memcpy(b->data + b->len, x, (size_t)n * sizeof(float));
    b->len += n;
    return 0;
}

int fbuf_push(FloatBuf *b, float x) { return fbuf_append(b, &x, 1); }

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

int wav_load_mem(const uint8_t *data, int len, WavData *out) {
    memset(out, 0, sizeof(*out));
    if (len < 12 || memcmp(data, "RIFF", 4) != 0 || memcmp(data + 8, "WAVE", 4) != 0) return -1;
    int pos = 12;
    int fmt = 0, channels = 0, sr = 0, bits = 0;
    const uint8_t *pcm = NULL;
    int pcm_len = 0;
    while (pos + 8 <= len) {
        const uint8_t *id = data + pos;
        uint32_t sz = rd32(data + pos + 4);
        int body = pos + 8;
        if (body + (int)sz > len) sz = (uint32_t)(len - body);
        if (memcmp(id, "fmt ", 4) == 0 && sz >= 16) {
            fmt = rd16(data + body);
            channels = rd16(data + body + 2);
            sr = (int)rd32(data + body + 4);
            bits = rd16(data + body + 14);
            if (fmt == 0xFFFE && sz >= 26) {
                fmt = rd16(data + body + 24);
            }
        } else if (memcmp(id, "data", 4) == 0) {
            pcm = data + body;
            pcm_len = (int)sz;
        }
        pos = body + (int)sz + ((int)sz & 1);
    }
    if (!pcm || channels < 1 || sr < 1000 || bits < 8) return -1;
    int bytes_per = bits / 8;
    if (bytes_per < 1 || bytes_per > 4) return -1;
    int frame = bytes_per * channels;
    int frames = pcm_len / frame;
    if (frames <= 0) return -1;
    float *samples = (float *)malloc((size_t)frames * sizeof(float));
    if (!samples) return -1;
    for (int i = 0; i < frames; i++) {
        float acc = 0.0f;
        for (int c = 0; c < channels; c++) {
            const uint8_t *p = pcm + (size_t)i * frame + (size_t)c * bytes_per;
            float v = 0.0f;
            if (fmt == 3 && bits == 32) {
                uint32_t u = rd32(p);
                float f;
                memcpy(&f, &u, 4);
                v = f;
            } else if (bits == 8) {
                v = ((int)p[0] - 128) / 128.0f;
            } else if (bits == 16) {
                int16_t s = (int16_t)rd16(p);
                v = s / 32768.0f;
            } else if (bits == 24) {
                int32_t s = (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16));
                if (s & 0x800000) s |= ~0xFFFFFF;
                v = s / 8388608.0f;
            } else if (bits == 32) {
                int32_t s = (int32_t)rd32(p);
                v = (float)(s / 2147483648.0);
            }
            acc += v;
        }
        samples[i] = acc / channels;
    }
    out->sample_rate = sr;
    out->channels = channels;
    out->bits = bits;
    out->n_samples = frames;
    out->samples = samples;
    return 0;
}

int wav_load_file(const char *path, WavData *out) {
    memset(out, 0, sizeof(*out));
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 64 * 1024 * 1024) { fclose(f); return -1; }
    uint8_t *buf = (uint8_t *)malloc((size_t)sz);
    if (!buf) { fclose(f); return -1; }
    size_t got = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    int rc = wav_load_mem(buf, (int)got, out);
    free(buf);
    return rc;
}

void wav_free(WavData *w) {
    free(w->samples);
    memset(w, 0, sizeof(*w));
}

static void wr16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v & 0xFF); p[1] = (uint8_t)(v >> 8); }
static void wr32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFF); p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF); p[3] = (uint8_t)((v >> 24) & 0xFF);
}

int wav_write_mem(const float *samples, int n, int sample_rate, uint8_t **out, int *out_len) {
    int data_bytes = n * 2;
    int total = 44 + data_bytes;
    uint8_t *buf = (uint8_t *)malloc((size_t)total);
    if (!buf) return -1;
    memcpy(buf, "RIFF", 4);
    wr32(buf + 4, (uint32_t)(36 + data_bytes));
    memcpy(buf + 8, "WAVEfmt ", 8);
    wr32(buf + 16, 16);
    wr16(buf + 20, 1);
    wr16(buf + 22, 1);
    wr32(buf + 24, (uint32_t)sample_rate);
    wr32(buf + 28, (uint32_t)(sample_rate * 2));
    wr16(buf + 32, 2);
    wr16(buf + 34, 16);
    memcpy(buf + 36, "data", 4);
    wr32(buf + 40, (uint32_t)data_bytes);
    int16_t *p = (int16_t *)(buf + 44);
    for (int i = 0; i < n; i++) {
        float v = sd_clampf(samples[i], -1.0f, 1.0f);
        p[i] = (int16_t)lrintf(v * 32767.0f);
    }
    *out = buf;
    *out_len = total;
    return 0;
}

int wav_write_file(const char *path, const float *samples, int n, int sample_rate) {
    uint8_t *buf = NULL;
    int len = 0;
    if (wav_write_mem(samples, n, sample_rate, &buf, &len) != 0) return -1;
    FILE *f = fopen(path, "wb");
    if (!f) { free(buf); return -1; }
    size_t wr = fwrite(buf, 1, (size_t)len, f);
    fclose(f);
    free(buf);
    return wr == (size_t)len ? 0 : -1;
}

int resample_linear(const float *in, int in_n, int in_sr, int out_sr, FloatBuf *out) {
    if (in_n <= 0 || in_sr <= 0 || out_sr <= 0) return 0;
    double ratio = (double)in_sr / (double)out_sr;
    int out_n = (int)(in_n / ratio);
    if (out_n < 1) return 0;
    if (fbuf_reserve(out, out->len + out_n) != 0) return -1;
    for (int i = 0; i < out_n; i++) {
        double pos = i * ratio;
        int i0 = (int)pos;
        double frac = pos - i0;
        if (i0 >= in_n - 1) {
            out->data[out->len++] = in[in_n - 1];
        } else {
            float a = in[i0];
            float b = in[i0 + 1];
            out->data[out->len++] = (float)(a + (b - a) * frac);
        }
    }
    return 0;
}

void fft_radix2(float *re, float *im, int n) {
    int j = 0;
    for (int i = 0; i < n; i++) {
        if (i < j) {
            float tr = re[i]; re[i] = re[j]; re[j] = tr;
            float ti = im[i]; im[i] = im[j]; im[j] = ti;
        }
        int m = n >> 1;
        while (m >= 1 && j >= m) { j -= m; m >>= 1; }
        j += m;
    }
    for (int len = 2; len <= n; len <<= 1) {
        float ang = -6.283185307179586f / (float)len;
        float wlen_r = cosf(ang), wlen_i = sinf(ang);
        for (int i = 0; i < n; i += len) {
            float wr = 1.0f, wi = 0.0f;
            int half = len >> 1;
            for (int k = 0; k < half; k++) {
                int u = i + k, v = i + k + half;
                float vr = re[v] * wr - im[v] * wi;
                float vi = re[v] * wi + im[v] * wr;
                re[v] = re[u] - vr;
                im[v] = im[u] - vi;
                re[u] += vr;
                im[u] += vi;
                float nwr = wr * wlen_r - wi * wlen_i;
                wi = wr * wlen_i + wi * wlen_r;
                wr = nwr;
            }
        }
    }
}

void spectrum_init(Spectrum *s, int n, int bins) {
    memset(s, 0, sizeof(*s));
    s->n = n;
    s->bins = bins;
    s->window = (float *)malloc((size_t)n * sizeof(float));
    s->spec = (float *)malloc((size_t)(n / 2 + 1) * sizeof(float));
    s->fft_re = (float *)malloc((size_t)n * sizeof(float));
    s->fft_im = (float *)malloc((size_t)n * sizeof(float));
    for (int i = 0; i < n; i++) {
        s->window[i] = 0.5f - 0.5f * cosf(6.28318530718f * i / (float)(n - 1));
    }
}

void spectrum_free(Spectrum *s) {
    free(s->window); free(s->spec); free(s->fft_re); free(s->fft_im);
    memset(s, 0, sizeof(*s));
}

void spectrum_compute_span(Spectrum *s, const float *samples, int n, float *out_bins, float span_hz) {
    int nf = s->n;
    if (n < nf) {
        for (int i = 0; i < s->bins; i++) out_bins[i] = -100.0f;
        return;
    }
    if (span_hz < 200.0f) span_hz = 200.0f;
    if (span_hz > (float)(SR / 2)) span_hz = (float)(SR / 2);
    const float *x = samples + (n - nf);
    for (int i = 0; i < nf; i++) {
        s->fft_re[i] = x[i] * s->window[i];
        s->fft_im[i] = 0.0f;
    }
    fft_radix2(s->fft_re, s->fft_im, nf);
    for (int k = 0; k <= nf / 2; k++) {
        float re = s->fft_re[k], im = s->fft_im[k];
        float mag = 4.0f * sqrtf(re * re + im * im) / (float)nf;
        float db = 20.0f * log10f(mag + 1e-9f);
        s->spec[k] = db;
    }
    float bin_hz = span_hz / (float)s->bins;
    for (int i = 0; i < s->bins; i++) {
        float f0 = (float)i * bin_hz;
        float f1 = f0 + bin_hz;
        int k0 = (int)(f0 * (float)nf / (float)SR + 0.5f);
        int k1 = (int)(f1 * (float)nf / (float)SR + 0.5f);
        if (k1 <= k0) k1 = k0 + 1;
        if (k0 < 0) k0 = 0;
        if (k1 > nf / 2 + 1) k1 = nf / 2 + 1;
        float best = -100.0f;
        for (int k = k0; k < k1 && k <= nf / 2; k++) {
            if (s->spec[k] > best) best = s->spec[k];
        }
        out_bins[i] = sd_clampf(best, -100.0f, 0.0f);
    }
}

void spectrum_compute(Spectrum *s, const float *samples, int n, float *out_bins) {
    spectrum_compute_span(s, samples, n, out_bins, 3000.0f);
}
