#include "app.h"
#include <ctype.h>

typedef struct {
    char c;
    const char *code;
} MorseEntry;

static const MorseEntry kMorse[] = {
    {'A', ".-"}, {'B', "-..."}, {'C', "-.-."}, {'D', "-.."}, {'E', "."}, {'F', "..-."},
    {'G', "--."}, {'H', "...."}, {'I', ".."}, {'J', ".---"}, {'K', "-.-"}, {'L', ".-.."},
    {'M', "--"}, {'N', "-."}, {'O', "---"}, {'P', ".--."}, {'Q', "--.-"}, {'R', ".-."},
    {'S', "..."}, {'T', "-"}, {'U', "..-"}, {'V', "...-"}, {'W', ".--"}, {'X', "-..-"},
    {'Y', "-.--"}, {'Z', "--.."},
    {'0', "-----"}, {'1', ".----"}, {'2', "..---"}, {'3', "...--"}, {'4', "....-"},
    {'5', "....."}, {'6', "-...."}, {'7', "--..."}, {'8', "---.."}, {'9', "----."},
    {'.', ".-.-.-"}, {',', "--..--"}, {'?', "..--.."}, {'\'', ".----."}, {'!', "-.-.--"},
    {'/', "-..-."}, {'(', "-.--."}, {')', "-.--.-"}, {'&', ".-..."}, {':', "---..."},
    {';', "-.-.-."}, {'=', "-...-"}, {'+', ".-.-."}, {'-', "-....-"}, {'_', "..--.-"},
    {'"', ".-..-."}, {'$', "...-..-"}, {'@', ".--.-."}
};
static const int kMorseCount = (int)(sizeof(kMorse) / sizeof(kMorse[0]));

static const char *morse_for(char c) {
    for (int i = 0; i < kMorseCount; i++) if (kMorse[i].c == c) return kMorse[i].code;
    return NULL;
}

static char morse_decode(const char *code) {
    for (int i = 0; i < kMorseCount; i++) if (strcmp(kMorse[i].code, code) == 0) return kMorse[i].c;
    return '?';
}

static float g_cw_wpm = 25.0f;
static float g_cw_tone = 700.0f;

static int cw_append_silence(FloatBuf *out, int ns) {
    if (ns <= 0) return 0;
    if (fbuf_reserve(out, out->len + ns) != 0) return -1;
    memset(out->data + out->len, 0, (size_t)ns * sizeof(float));
    out->len += ns;
    return 0;
}

static int cw_append_tone(FloatBuf *out, int ns, float tone, double *phase) {
    if (ns <= 0) return 0;
    if (fbuf_reserve(out, out->len + ns) != 0) return -1;
    int ramp = (int)(0.005f * SR);
    if (ramp > ns / 2) ramp = ns / 2;
    if (ramp < 1) ramp = 1;
    for (int i = 0; i < ns; i++) {
        float env = 0.8f;
        if (i < ramp) env *= (float)i / (float)ramp;
        else if (i >= ns - ramp) env *= (float)(ns - 1 - i) / (float)ramp;
        out->data[out->len++] = (float)(env * sin(*phase));
        *phase += 2.0 * M_PI * tone / (double)SR;
        if (*phase > 2.0 * M_PI) *phase -= 2.0 * M_PI;
    }
    return 0;
}

int cw_prepare_tx(const char *text, float wpm, float tone, FloatBuf *out) {
    if (!text || !out) return -1;
    if (wpm < 5.0f) wpm = 25.0f;
    if (wpm > 60.0f) wpm = 60.0f;
    if (tone < 300.0f) tone = 700.0f;
    if (tone > 2000.0f) tone = 2000.0f;
    double dot = (double)SR * 1.2 / (double)wpm;
    int dot_n = (int)(dot + 0.5);
    int dash_n = dot_n * 3;
    int intra_n = dot_n;
    int char_gap = dot_n * 3;
    int word_gap = dot_n * 7;
    double phase = 0.0;
    if (cw_append_silence(out, (int)(0.1 * SR)) != 0) return -1;
    int n = (int)strlen(text);
    for (int i = 0; i < n; i++) {
        char c = (char)toupper((unsigned char)text[i]);
        if (c == '\r') continue;
        if (c == '\n' || c == ' ') {
            if (cw_append_silence(out, word_gap) != 0) return -1;
            continue;
        }
        const char *code = morse_for(c);
        if (!code) continue;
        int clen = (int)strlen(code);
        for (int k = 0; k < clen; k++) {
            if (cw_append_tone(out, code[k] == '-' ? dash_n : dot_n, tone, &phase) != 0) return -1;
            if (k < clen - 1) {
                if (cw_append_silence(out, intra_n) != 0) return -1;
            }
        }
        int next_is_space = (i + 1 >= n) || text[i + 1] == ' ' || text[i + 1] == '\n' || text[i + 1] == '\r';
        if (!next_is_space) {
            if (cw_append_silence(out, char_gap) != 0) return -1;
        }
    }
    if (cw_append_silence(out, (int)(0.12 * SR)) != 0) return -1;
    return 0;
}

typedef struct {
    float wpm, tone;
    double phase;
    float lpi, lpq, alpha;
    float env, peak, floor;
    int key_down;
    int on_samples, off_samples;
    float dot_samples, init_dot;
    int gap_committed, space_committed;
    char elems[32];
    int elem_len;
    char line[1024];
    int line_len;
    int idle_samples;
    int capture;
    char cap[4096];
    int cap_len;
} CwDemod;

static CwDemod g_cw;

static void cw_demod_init(CwDemod *d) {
    memset(d, 0, sizeof(*d));
    d->wpm = g_cw_wpm;
    d->tone = g_cw_tone;
    float cutoff = 55.0f;
    d->alpha = 1.0f - expf(-2.0f * (float)M_PI * cutoff / (float)SR);
    d->peak = 0.05f;
    d->floor = 0.0005f;
    d->init_dot = (float)(SR * 1.2 / (double)d->wpm);
    d->dot_samples = d->init_dot;
}

static void cw_flush_line(CwDemod *d) {
    if (d->line_len > 0) {
        d->line[d->line_len] = '\0';
        if (!d->capture) app_log_add(MODE_CW, LOG_RX, d->line, 0, 0, 0, "");
        d->line_len = 0;
    }
}

static void cw_append_char(CwDemod *d, char c) {
    if (d->line_len < (int)sizeof(d->line) - 1) d->line[d->line_len++] = c;
    if (d->cap_len < (int)sizeof(d->cap) - 1) d->cap[d->cap_len++] = c;
    if (d->line_len >= 80) cw_flush_line(d);
}

static void cw_commit_char(CwDemod *d) {
    if (d->elem_len <= 0) return;
    d->elems[d->elem_len] = '\0';
    char c = morse_decode(d->elems);
    d->elem_len = 0;
    cw_append_char(d, c);
    d->idle_samples = 0;
}

static void cw_process_sample(CwDemod *d, float x) {
    float c = cosf((float)d->phase), s = sinf((float)d->phase);
    d->phase += 2.0 * M_PI * d->tone / (double)SR;
    if (d->phase > 2.0 * M_PI) d->phase -= 2.0 * M_PI;
    float mi = x * c, mq = -x * s;
    d->lpi += d->alpha * (mi - d->lpi);
    d->lpq += d->alpha * (mq - d->lpq);
    float env = sqrtf(d->lpi * d->lpi + d->lpq * d->lpq);
    if (env > d->peak) d->peak = env;
    else d->peak += (env - d->peak) * 0.00002f;
    if (env < d->floor) d->floor += (env - d->floor) * 0.002f;
    else d->floor += (env - d->floor) * 0.000001f;
    if (d->peak < 0.02f) d->peak = 0.02f;
    float th_on = d->floor + 0.35f * (d->peak - d->floor);
    float th_off = d->floor + 0.18f * (d->peak - d->floor);
    if (th_on < 0.025f) th_on = 0.025f;
    if (th_off < 0.012f) th_off = 0.012f;
    int key = d->key_down ? (env > th_off) : (env > th_on);

    if (key && !d->key_down) {
        if (d->off_samples > 0) {
            if (d->off_samples >= 2.0f * d->dot_samples && !d->gap_committed) {
                cw_commit_char(d);
                d->gap_committed = 1;
            }
            if (d->off_samples >= 5.0f * d->dot_samples && !d->space_committed) {
                if (d->line_len > 0 && d->line[d->line_len - 1] != ' ') cw_append_char(d, ' ');
                d->space_committed = 1;
                d->idle_samples = 0;
            }
        }
        d->key_down = 1;
        d->on_samples = 0;
        d->gap_committed = 0;
        d->space_committed = 0;
    } else if (!key && d->key_down) {
        int on = d->on_samples;
        int is_dash = on >= (int)(2.0f * d->dot_samples);
        if (d->elem_len < (int)sizeof(d->elems) - 1) d->elems[d->elem_len++] = is_dash ? '-' : '.';
        float measured_dot = is_dash ? (float)on / 3.0f : (float)on;
        d->dot_samples = d->dot_samples * 0.85f + measured_dot * 0.15f;
        if (d->dot_samples < 0.5f * d->init_dot) d->dot_samples = 0.5f * d->init_dot;
        if (d->dot_samples > 2.0f * d->init_dot) d->dot_samples = 2.0f * d->init_dot;
        d->key_down = 0;
        d->off_samples = 0;
        d->gap_committed = 0;
        d->space_committed = 0;
        d->idle_samples = 0;
    } else if (d->key_down) {
        d->on_samples++;
    } else {
        d->off_samples++;
        if (d->off_samples >= (int)(2.0f * d->dot_samples) && !d->gap_committed) {
            cw_commit_char(d);
            d->gap_committed = 1;
        }
        if (d->off_samples >= (int)(5.0f * d->dot_samples) && !d->space_committed) {
            if (d->line_len > 0 && d->line[d->line_len - 1] != ' ') cw_append_char(d, ' ');
            d->space_committed = 1;
            d->idle_samples = 0;
        }
    }
    d->idle_samples++;
    if (!d->capture && d->line_len > 0 && d->idle_samples > (int)(0.7f * SR)) {
        cw_flush_line(d);
    }
}

void cw_configure(float wpm, float tone) {
    if (wpm < 5.0f) wpm = 25.0f;
    if (wpm > 60.0f) wpm = 60.0f;
    if (tone < 300.0f) tone = 700.0f;
    if (tone > 2000.0f) tone = 2000.0f;
    g_cw_wpm = wpm;
    g_cw_tone = tone;
    cw_demod_init(&g_cw);
}

void cw_reset(void) {
    if (!g_cw.capture && g_cw.line_len > 0) cw_flush_line(&g_cw);
    cw_demod_init(&g_cw);
}

void cw_feed(const float *samples, int n) {
    for (int i = 0; i < n; i++) cw_process_sample(&g_cw, samples[i]);
}

int cw_selftest(void) {
    const char *msg = "CQ DE MM3NR TEST";
    FloatBuf b;
    fbuf_init(&b);
    if (cw_prepare_tx(msg, 25.0f, 700.0f, &b) != 0) {
        app_log_add(MODE_CW, LOG_ERROR, "CW self-test could not generate signal", 0, 0, 0, "");
        fbuf_free(&b);
        return -1;
    }
    for (int i = 0; i < b.len; i++) b.data[i] += 0.01f * sd_gauss();
    CwDemod d;
    cw_demod_init(&d);
    d.capture = 1;
    for (int i = 0; i < b.len; i++) cw_process_sample(&d, b.data[i]);
    d.cap[d.cap_len] = '\0';
    fbuf_free(&b);
    if (d.cap_len > 0) app_log_add(MODE_CW, LOG_RX, d.cap, 0, 0, 0, "");
    if (strstr(d.cap, "CQ DE MM3NR TEST")) {
        app_log_add(MODE_CW, LOG_INFO, "CW loopback self-test passed (25 WPM, 700 Hz)", 0, 0, 0, "");
        return 0;
    }
    char info[256];
    snprintf(info, sizeof(info), "CW loopback self-test failed: decoded \"%s\"", d.cap);
    app_log_add(MODE_CW, LOG_ERROR, info, 0, 0, 0, "");
    return -1;
}
