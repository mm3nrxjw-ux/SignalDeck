#include "app.h"

#define REC_ROLL_SECONDS 30
#define REC_MAX_SECONDS 600

static CRITICAL_SECTION g_rec_lock;
static int g_rec_inited = 0;
static FloatBuf g_rec;
static float *g_roll = NULL;
static int g_roll_cap = 0;
static int g_roll_head = 0;
static int g_roll_len = 0;
static int g_rec_active = 0;
static int g_rec_has_data = 0;

void audio_rec_init(void) {
    if (g_rec_inited) return;
    InitializeCriticalSection(&g_rec_lock);
    fbuf_init(&g_rec);
    g_roll_cap = SR * REC_ROLL_SECONDS;
    g_roll = (float *)calloc((size_t)g_roll_cap, sizeof(float));
    g_roll_head = 0;
    g_roll_len = 0;
    g_rec_active = 0;
    g_rec_has_data = 0;
    g_rec_inited = 1;
}

void audio_rec_feed(const float *samples, int n) {
    if (!g_rec_inited || !samples || n <= 0) return;
    EnterCriticalSection(&g_rec_lock);
    if (g_roll) {
        for (int i = 0; i < n; i++) {
            if (g_roll_len >= g_roll_cap) {
                g_roll_head = (g_roll_head + 1) % g_roll_cap;
                g_roll_len--;
            }
            int tail = (g_roll_head + g_roll_len) % g_roll_cap;
            g_roll[tail] = samples[i];
            g_roll_len++;
        }
    }
    if (g_rec_active) {
        int max_len = SR * REC_MAX_SECONDS;
        if (g_rec.len + n > max_len) {
            int drop = g_rec.len + n - max_len;
            if (drop > g_rec.len) drop = g_rec.len;
            memmove(g_rec.data, g_rec.data + drop, (size_t)(g_rec.len - drop) * sizeof(float));
            g_rec.len -= drop;
        }
        if (fbuf_append(&g_rec, samples, n) == 0) g_rec_has_data = 1;
    }
    LeaveCriticalSection(&g_rec_lock);
}

void audio_rec_start(void) {
    if (!g_rec_inited) audio_rec_init();
    EnterCriticalSection(&g_rec_lock);
    fbuf_clear(&g_rec);
    g_rec_active = 1;
    g_rec_has_data = 0;
    LeaveCriticalSection(&g_rec_lock);
}

void audio_rec_stop(void) {
    if (!g_rec_inited) return;
    EnterCriticalSection(&g_rec_lock);
    g_rec_active = 0;
    LeaveCriticalSection(&g_rec_lock);
}

void audio_rec_clear(void) {
    if (!g_rec_inited) return;
    EnterCriticalSection(&g_rec_lock);
    fbuf_clear(&g_rec);
    g_rec_active = 0;
    g_rec_has_data = 0;
    LeaveCriticalSection(&g_rec_lock);
}

void audio_rec_capture_rolling(void) {
    if (!g_rec_inited) return;
    EnterCriticalSection(&g_rec_lock);
    fbuf_clear(&g_rec);
    if (g_roll && g_roll_len > 0) {
        int start = (g_roll_head + g_roll_cap - g_roll_len) % g_roll_cap;
        for (int i = 0; i < g_roll_len; i++) {
            float v = g_roll[(start + i) % g_roll_cap];
            if (fbuf_push(&g_rec, v) != 0) break;
        }
        g_rec_has_data = g_rec.len > 0;
    }
    g_rec_active = 0;
    LeaveCriticalSection(&g_rec_lock);
}

int audio_rec_active(void) {
    if (!g_rec_inited) return 0;
    EnterCriticalSection(&g_rec_lock);
    int v = g_rec_active;
    LeaveCriticalSection(&g_rec_lock);
    return v;
}

float audio_rec_seconds(void) {
    if (!g_rec_inited) return 0.0f;
    EnterCriticalSection(&g_rec_lock);
    float v = (float)g_rec.len / (float)SR;
    LeaveCriticalSection(&g_rec_lock);
    return v;
}

int audio_rec_has_data(void) {
    if (!g_rec_inited) return 0;
    EnterCriticalSection(&g_rec_lock);
    int v = g_rec_has_data || g_rec.len > 0;
    LeaveCriticalSection(&g_rec_lock);
    return v;
}

int audio_rec_get_wav(uint8_t **wav, int *len) {
    if (!g_rec_inited || !wav || !len) return -1;
    EnterCriticalSection(&g_rec_lock);
    int ok = (g_rec.len > 0) ? wav_write_mem(g_rec.data, g_rec.len, SR, wav, len) : -1;
    LeaveCriticalSection(&g_rec_lock);
    return ok;
}

int audio_rec_copy(FloatBuf *out) {
    if (!g_rec_inited || !out) return -1;
    EnterCriticalSection(&g_rec_lock);
    int rc = -1;
    if (g_rec.len > 0) {
        if (fbuf_append(out, g_rec.data, g_rec.len) == 0) rc = 0;
    }
    LeaveCriticalSection(&g_rec_lock);
    return rc;
}
