#define COBJMACROS
#include <initguid.h>
#include "app.h"
#include <mmsystem.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <wchar.h>

#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "propsys.lib")

#define TICK_SAMPLES 320
#define HW_RATE 48000
#define HW_BUF_SAMPLES 960
#define HW_BUFS 4
#define MAX_DEVS 24
#define CAP_RING_FRAMES (HW_RATE * 2)
#define OUT_RING_FRAMES (HW_RATE * 2)
#define NR_FFT 512
#define NR_HOP 256

typedef struct {
    float b0, b1, b2, a1, a2;
    float z1, z2;
} Biquad;

typedef struct {
    int init;
    int on;
    float prev[NR_HOP];
    float tail[NR_HOP];
    float in_acc[NR_HOP];
    int in_len;
    float outq[NR_FFT * 2];
    int outq_head;
    int outq_len;
    float noise[NR_FFT / 2 + 1];
    float window[NR_FFT];
    float re[NR_FFT];
    float im[NR_FFT];
    int frames;
} NrState;

typedef struct {
    HANDLE thread;
    HANDLE proc_thread;
    HANDLE stop_evt;
    HANDLE in_evt;
    HANDLE out_evt;
    HWAVEIN hwi;
    HWAVEOUT hwo;
    WAVEHDR in_hdr[HW_BUFS];
    WAVEHDR out_hdr[HW_BUFS];
    short in_buf[HW_BUFS][HW_BUF_SAMPLES * 2];
    short out_buf[HW_BUFS][HW_BUF_SAMPLES];
    int in_queued;
    int out_queued;
    int cur_in;
    int cur_out;
    int prefill;
    int64_t last_tick_ms;
    float rx_level_s;
    float tx_level_s;
    int in_is_stereo;

    int wasapi_ok;
    int wasapi_in;
    int wasapi_out;
    IMMDeviceEnumerator *en;
    IAudioClient *in_client;
    IAudioClient *out_client;
    IAudioCaptureClient *capture;
    IAudioRenderClient *render;
    int in_buf_frames;
    int out_buf_frames;
    int in_channels;
    int out_channels;
    int out_started;

    wchar_t in_ids[MAX_DEVS][256];
    wchar_t out_ids[MAX_DEVS][256];
    int ids_valid;

    float *cap_l;
    float *cap_r;
    int cap_head;
    int cap_len;
    int cap_cap;
    float *out_ring;
    int out_head;
    int out_len;
    int out_cap;

    Biquad hp;
    Biquad lp;
    Biquad notch;
    float bp_low_c;
    float bp_high_c;
    float notch_f_c;
    float notch_q_c;
    int bp_on_c;
    int notch_on_c;
    float agc_gain;

    NrState nr;
    int nr_was_on;
    float nr_strength_c;

    double slice_phase;
    double slice_mon_phase;
    Biquad slice_lp;
    float slice_lp_cut_c;
    int dual_was_on;
    float slice_b_mon[TICK_SAMPLES];

    double iq_phase;
    int iq_was_on;
    int iq_side_c;
    float iq_off_c;
} AudioImpl;

static AudioImpl g_ai;
static bool g_audio_inited = false;

static float db_to_lin(float db) { return powf(10.0f, db / 20.0f); }
static float lin_to_db(float x) { return 20.0f * log10f(x + 1e-9f); }

static void ring_clear_locked(float *buf, int cap, int *head, int *len) {
    (void)buf; (void)cap;
    *head = 0;
    *len = 0;
}

static int ring_pop_locked(float *buf, int cap, int *head, int *len, float *out, int n) {
    int got = 0;
    while (got < n && *len > 0) {
        out[got++] = buf[*head];
        *head = (*head + 1) % cap;
        (*len)--;
    }
    while (got < n) out[got++] = 0.0f;
    return got;
}

/* ---------------- biquads and DSP ---------------- */

static void bq_reset(Biquad *b) { b->z1 = 0.0f; b->z2 = 0.0f; }

static void bq_lowpass(Biquad *b, float fc, float q) {
    if (fc < 20.0f) fc = 20.0f;
    if (fc > (float)SR * 0.45f) fc = (float)SR * 0.45f;
    float w0 = 6.28318530718f * fc / (float)SR;
    float cw = cosf(w0), sw = sinf(w0);
    float alpha = sw / (2.0f * q);
    float a0 = 1.0f + alpha;
    b->b0 = ((1.0f - cw) * 0.5f) / a0;
    b->b1 = (1.0f - cw) / a0;
    b->b2 = b->b0;
    b->a1 = (-2.0f * cw) / a0;
    b->a2 = (1.0f - alpha) / a0;
}

static void bq_highpass(Biquad *b, float fc, float q) {
    if (fc < 20.0f) fc = 20.0f;
    if (fc > (float)SR * 0.45f) fc = (float)SR * 0.45f;
    float w0 = 6.28318530718f * fc / (float)SR;
    float cw = cosf(w0), sw = sinf(w0);
    float alpha = sw / (2.0f * q);
    float a0 = 1.0f + alpha;
    b->b0 = ((1.0f + cw) * 0.5f) / a0;
    b->b1 = -(1.0f + cw) / a0;
    b->b2 = b->b0;
    b->a1 = (-2.0f * cw) / a0;
    b->a2 = (1.0f - alpha) / a0;
}

static void bq_notch(Biquad *b, float fc, float q) {
    if (fc < 20.0f) fc = 20.0f;
    if (fc > (float)SR * 0.45f) fc = (float)SR * 0.45f;
    if (q < 0.2f) q = 0.2f;
    float w0 = 6.28318530718f * fc / (float)SR;
    float cw = cosf(w0), sw = sinf(w0);
    float alpha = sw / (2.0f * q);
    float a0 = 1.0f + alpha;
    b->b0 = 1.0f / a0;
    b->b1 = (-2.0f * cw) / a0;
    b->b2 = 1.0f / a0;
    b->a1 = (-2.0f * cw) / a0;
    b->a2 = (1.0f - alpha) / a0;
}

static float bq_run(Biquad *b, float x) {
    float y = b->b0 * x + b->z1;
    b->z1 = b->b1 * x - b->a1 * y + b->z2;
    b->z2 = b->b2 * x - b->a2 * y;
    return y;
}

static void nr_reset(NrState *s) {
    memset(s, 0, sizeof(*s));
    for (int i = 0; i < NR_FFT; i++) {
        float w = 0.5f - 0.5f * cosf(6.28318530718f * (float)i / (float)(NR_FFT - 1));
        s->window[i] = sqrtf(w > 0.0f ? w : 0.0f);
    }
    s->init = 1;
}

static void nr_process_frame(NrState *s, const float *hop, float *out) {
    float frame[NR_FFT];
    for (int i = 0; i < NR_HOP; i++) frame[i] = s->prev[i];
    for (int i = 0; i < NR_HOP; i++) frame[NR_HOP + i] = hop[i];
    for (int i = 0; i < NR_FFT; i++) {
        s->re[i] = frame[i] * s->window[i];
        s->im[i] = 0.0f;
    }
    fft_radix2(s->re, s->im, NR_FFT);
    float strength = g_ai.nr_strength_c;
    if (strength < 0.0f) strength = 0.0f;
    if (strength > 1.0f) strength = 1.0f;
    float floor_gain = 1.0f - 0.9f * strength;
    int first = (s->frames < 12);
    for (int k = 0; k <= NR_FFT / 2; k++) {
        float mag = sqrtf(s->re[k] * s->re[k] + s->im[k] * s->im[k]);
        if (s->frames == 0 || mag < s->noise[k]) s->noise[k] = mag;
        else s->noise[k] = s->noise[k] * 0.995f + mag * 0.005f;
        float thr = s->noise[k] * (1.0f + strength * 3.0f);
        float gain;
        if (first) gain = 1.0f;
        else if (mag > thr && mag > 1e-7f) gain = 1.0f - thr / mag;
        else gain = floor_gain;
        if (gain < floor_gain) gain = floor_gain;
        if (gain > 1.0f) gain = 1.0f;
        s->re[k] *= gain;
        s->im[k] *= gain;
        if (k > 0 && k < NR_FFT / 2) {
            s->re[NR_FFT - k] *= gain;
            s->im[NR_FFT - k] *= gain;
        }
    }
    for (int i = 0; i < NR_FFT; i++) s->im[i] = -s->im[i];
    fft_radix2(s->re, s->im, NR_FFT);
    for (int i = 0; i < NR_FFT; i++) s->re[i] /= (float)NR_FFT;
    for (int i = 0; i < NR_HOP; i++) {
        float v = s->re[i] * s->window[i] + s->tail[i];
        out[i] = v;
        s->tail[i] = s->re[NR_HOP + i] * s->window[NR_HOP + i];
    }
    memcpy(s->prev, hop, sizeof(s->prev));
    s->frames++;
}

static void nr_feed(const float *in, int n, float *out) {
    NrState *s = &g_ai.nr;
    if (!s->init) nr_reset(s);
    for (int i = 0; i < n; i++) {
        s->in_acc[s->in_len++] = in[i];
        if (s->in_len >= NR_HOP) {
            float block[NR_HOP];
            nr_process_frame(s, s->in_acc, block);
            s->in_len = 0;
            if (s->outq_len + NR_HOP > (int)(sizeof(s->outq) / sizeof(s->outq[0]))) {
                int drop = s->outq_len + NR_HOP - (int)(sizeof(s->outq) / sizeof(s->outq[0]));
                s->outq_head = (s->outq_head + drop) % (int)(sizeof(s->outq) / sizeof(s->outq[0]));
                s->outq_len -= drop;
            }
            for (int k = 0; k < NR_HOP; k++) {
                int tail = (s->outq_head + s->outq_len) % (int)(sizeof(s->outq) / sizeof(s->outq[0]));
                s->outq[tail] = block[k];
                s->outq_len++;
            }
        }
        if (s->outq_len > 0) {
            out[i] = s->outq[s->outq_head];
            s->outq_head = (s->outq_head + 1) % (int)(sizeof(s->outq) / sizeof(s->outq[0]));
            s->outq_len--;
        } else {
            out[i] = 0.0f;
        }
    }
}

/* ---------------- device enumeration ---------------- */

static int enum_winmm(char names[][128], wchar_t ids[][256], int max, int capture) {
    int count = 0;
    if (capture) {
        UINT n = waveInGetNumDevs();
        if (n > (UINT)max) n = (UINT)max;
        for (UINT i = 0; i < n; i++) {
            WAVEINCAPSA caps;
            if (waveInGetDevCapsA(i, &caps, sizeof(caps)) == MMSYSERR_NOERROR) {
                snprintf(names[count], 128, "%s", caps.szPname);
                if (ids) ids[count][0] = 0;
                count++;
            }
        }
    } else {
        UINT n = waveOutGetNumDevs();
        if (n > (UINT)max) n = (UINT)max;
        for (UINT i = 0; i < n; i++) {
            WAVEOUTCAPSA caps;
            if (waveOutGetDevCapsA(i, &caps, sizeof(caps)) == MMSYSERR_NOERROR) {
                snprintf(names[count], 128, "%s", caps.szPname);
                if (ids) ids[count][0] = 0;
                count++;
            }
        }
    }
    return count;
}

static int enum_wasapi_lists(int capture, char names[][128], wchar_t ids[][256], int max) {
    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    int need_uninit = SUCCEEDED(hr);
    if (FAILED(hr) && hr != RPC_E_CHANGED_MODE) return -1;
    IMMDeviceEnumerator *en = NULL;
    hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&en);
    if (FAILED(hr) || !en) {
        if (need_uninit) CoUninitialize();
        return -1;
    }
    IMMDeviceCollection *coll = NULL;
    hr = IMMDeviceEnumerator_EnumAudioEndpoints(en, capture ? eCapture : eRender, DEVICE_STATE_ACTIVE, &coll);
    if (FAILED(hr) || !coll) {
        IMMDeviceEnumerator_Release(en);
        if (need_uninit) CoUninitialize();
        return -1;
    }
    UINT count = 0;
    IMMDeviceCollection_GetCount(coll, &count);
    int out = 0;
    for (UINT i = 0; i < count && out < max; i++) {
        IMMDevice *dev = NULL;
        if (FAILED(IMMDeviceCollection_Item(coll, i, &dev)) || !dev) continue;
        char nm[128] = "";
        IPropertyStore *store = NULL;
        if (SUCCEEDED(IMMDevice_OpenPropertyStore(dev, STGM_READ, &store)) && store) {
            PROPVARIANT pv;
            PropVariantInit(&pv);
            if (SUCCEEDED(IPropertyStore_GetValue(store, &PKEY_Device_FriendlyName, &pv))) {
                if (pv.vt == VT_LPWSTR && pv.pwszVal) wcstombs(nm, pv.pwszVal, sizeof(nm) - 1);
                PropVariantClear(&pv);
            }
            IPropertyStore_Release(store);
        }
        if (!nm[0]) snprintf(nm, sizeof(nm), "%s %u", capture ? "Capture" : "Playback", (unsigned)i + 1);
        LPWSTR id = NULL;
        if (ids) {
            ids[out][0] = 0;
            if (SUCCEEDED(IMMDevice_GetId(dev, &id)) && id) {
                wcsncpy(ids[out], id, 255);
                ids[out][255] = 0;
                CoTaskMemFree(id);
            }
        }
        snprintf(names[out], 128, "%s", nm);
        out++;
        IMMDevice_Release(dev);
    }
    IMMDeviceCollection_Release(coll);
    IMMDeviceEnumerator_Release(en);
    if (need_uninit) CoUninitialize();
    return out;
}

static void set_backend_name(const char *name) {
    EnterCriticalSection(&g_app.audio.lock);
    snprintf(g_app.audio.backend_name, sizeof(g_app.audio.backend_name), "%s", name);
    LeaveCriticalSection(&g_app.audio.lock);
}

static void copy_lists_to_state(char in_names[][128], wchar_t in_ids[][256], int in_n,
                                char out_names[][128], wchar_t out_ids[][256], int out_n) {
    AudioState *a = &g_app.audio;
    EnterCriticalSection(&a->lock);
    a->in_count = in_n;
    a->out_count = out_n;
    for (int i = 0; i < in_n; i++) snprintf(a->in_names[i], 128, "%s", in_names[i]);
    for (int i = 0; i < out_n; i++) snprintf(a->out_names[i], 128, "%s", out_names[i]);
    LeaveCriticalSection(&a->lock);
    for (int i = 0; i < in_n; i++) wcsncpy(g_ai.in_ids[i], in_ids[i], 255);
    for (int i = 0; i < out_n; i++) wcsncpy(g_ai.out_ids[i], out_ids[i], 255);
    for (int i = in_n; i < MAX_DEVS; i++) g_ai.in_ids[i][0] = 0;
    for (int i = out_n; i < MAX_DEVS; i++) g_ai.out_ids[i][0] = 0;
}

static int refresh_devices(int force) {
    AudioState *a = &g_app.audio;
    int backend;
    EnterCriticalSection(&a->lock);
    backend = a->backend;
    LeaveCriticalSection(&a->lock);
    char in_names[MAX_DEVS][128], out_names[MAX_DEVS][128];
    wchar_t in_ids[MAX_DEVS][256], out_ids[MAX_DEVS][256];
    memset(in_names, 0, sizeof(in_names));
    memset(out_names, 0, sizeof(out_names));
    memset(in_ids, 0, sizeof(in_ids));
    memset(out_ids, 0, sizeof(out_ids));
    int in_n = 0, out_n = 0;
    const char *bname = "WASAPI shared";
    if (backend == 3) {
        in_n = enum_winmm(in_names, in_ids, MAX_DEVS, 1);
        out_n = enum_winmm(out_names, out_ids, MAX_DEVS, 0);
        bname = "WinMM (legacy)";
        g_ai.wasapi_ok = 0;
    } else {
        in_n = enum_wasapi_lists(1, in_names, in_ids, MAX_DEVS);
        out_n = enum_wasapi_lists(0, out_names, out_ids, MAX_DEVS);
        if (in_n < 0 || out_n < 0) {
            in_n = enum_winmm(in_names, in_ids, MAX_DEVS, 1);
            out_n = enum_winmm(out_names, out_ids, MAX_DEVS, 0);
            bname = "WinMM (legacy fallback)";
            g_ai.wasapi_ok = 0;
        } else {
            g_ai.wasapi_ok = 1;
            if (backend == 2) bname = "WASAPI exclusive";
        }
    }
    if (in_n < 0) in_n = 0;
    if (out_n < 0) out_n = 0;
    EnterCriticalSection(&a->lock);
    int changed = (in_n != a->in_count || out_n != a->out_count || strcmp(bname, a->backend_name) != 0);
    if (!changed) {
        for (int i = 0; i < in_n && !changed; i++) if (strcmp(a->in_names[i], in_names[i]) != 0) changed = 1;
        for (int i = 0; i < out_n && !changed; i++) if (strcmp(a->out_names[i], out_names[i]) != 0) changed = 1;
    }
    if (!changed && !force) {
        LeaveCriticalSection(&a->lock);
        return 0;
    }
    char old_in[128] = "", old_out[128] = "";
    int old_in_dev = a->in_dev, old_out_dev = a->out_dev;
    if (old_in_dev >= 0 && old_in_dev < a->in_count) snprintf(old_in, sizeof(old_in), "%s", a->in_names[old_in_dev]);
    if (old_out_dev >= 0 && old_out_dev < a->out_count) snprintf(old_out, sizeof(old_out), "%s", a->out_names[old_out_dev]);
    int old_in_count = a->in_count, old_out_count = a->out_count;
    LeaveCriticalSection(&a->lock);

    copy_lists_to_state(in_names, in_ids, in_n, out_names, out_ids, out_n);

    EnterCriticalSection(&a->lock);
    snprintf(a->backend_name, sizeof(a->backend_name), "%s", bname);
    a->dev_version++;
    int dirty = 0;
    if (old_in_dev >= 0 && old_in_count > 0 && old_in[0]) {
        int found = -1;
        for (int i = 0; i < in_n; i++) if (strcmp(in_names[i], old_in) == 0) { found = i; break; }
        if (found >= 0) { if (a->in_dev != found) { a->in_dev = found; dirty = 1; } }
        else { a->in_dev = -1; dirty = 1; }
    } else if (old_in_dev >= 0 && old_in_dev >= in_n) {
        a->in_dev = -1; dirty = 1;
    }
    if (old_out_dev >= 0 && old_out_count > 0 && old_out[0]) {
        int found = -1;
        for (int i = 0; i < out_n; i++) if (strcmp(out_names[i], old_out) == 0) { found = i; break; }
        if (found >= 0) { if (a->out_dev != found) { a->out_dev = found; dirty = 1; } }
        else { a->out_dev = -1; dirty = 1; }
    } else if (old_out_dev >= 0 && old_out_dev >= out_n) {
        a->out_dev = -1; dirty = 1;
    }
    if (dirty) a->dirty = true;
    LeaveCriticalSection(&a->lock);
    if (dirty) app_set_status("Audio device list changed - reconnected to available device");
    return changed;
}

/* ---------------- WASAPI backend ---------------- */

static int wasapi_ensure_enumerator(void) {
    if (g_ai.en) return 0;
    HRESULT hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&g_ai.en);
    if (FAILED(hr) || !g_ai.en) { g_ai.en = NULL; return -1; }
    return 0;
}

static int wasapi_open_client(int capture, int dev_idx, int exclusive, int channels, char *err, int err_sz) {
    if (wasapi_ensure_enumerator() != 0) { snprintf(err, err_sz, "WASAPI enumerator failed"); return -1; }
    IMMDevice *dev = NULL;
    HRESULT hr;
    if (dev_idx < 0) {
        hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(g_ai.en, capture ? eCapture : eRender, eConsole, &dev);
    } else {
        const wchar_t *id = capture ? g_ai.in_ids[dev_idx] : g_ai.out_ids[dev_idx];
        if (!id || !id[0]) { snprintf(err, err_sz, "WASAPI device id missing"); return -1; }
        hr = IMMDeviceEnumerator_GetDevice(g_ai.en, id, &dev);
    }
    if (FAILED(hr) || !dev) { snprintf(err, err_sz, "WASAPI device open failed (0x%08lx)", (unsigned long)hr); return -1; }
    IAudioClient *client = NULL;
    hr = IMMDevice_Activate(dev, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&client);
    IMMDevice_Release(dev);
    if (FAILED(hr) || !client) { snprintf(err, err_sz, "WASAPI activate failed (0x%08lx)", (unsigned long)hr); return -1; }
    WAVEFORMATEX wfx;
    memset(&wfx, 0, sizeof(wfx));
    wfx.wFormatTag = WAVE_FORMAT_PCM;
    wfx.nChannels = (WORD)channels;
    wfx.nSamplesPerSec = HW_RATE;
    wfx.wBitsPerSample = 16;
    wfx.nBlockAlign = (WORD)(channels * 2);
    wfx.nAvgBytesPerSec = HW_RATE * wfx.nBlockAlign;
    wfx.cbSize = 0;
    int opened = 0;
    if (exclusive) {
        WAVEFORMATEX *closest = NULL;
        hr = IAudioClient_IsFormatSupported(client, AUDCLNT_SHAREMODE_EXCLUSIVE, &wfx, &closest);
        if (closest) CoTaskMemFree(closest);
        if (hr == S_OK) {
            hr = IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_EXCLUSIVE, 0, 200000, 200000, &wfx, NULL);
            if (SUCCEEDED(hr)) opened = 1;
        }
    }
    if (!opened) {
        DWORD flags = AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        hr = IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_SHARED, flags, 200000, 0, &wfx, NULL);
        if (FAILED(hr)) {
            snprintf(err, err_sz, "WASAPI init failed (0x%08lx)", (unsigned long)hr);
            IAudioClient_Release(client);
            return -1;
        }
    }
    UINT32 frames = 0;
    IAudioClient_GetBufferSize(client, &frames);
    if (capture) {
        IAudioCaptureClient *cap = NULL;
        hr = IAudioClient_GetService(client, &IID_IAudioCaptureClient, (void **)&cap);
        if (FAILED(hr) || !cap) {
            snprintf(err, err_sz, "WASAPI capture service failed (0x%08lx)", (unsigned long)hr);
            IAudioClient_Release(client);
            return -1;
        }
        g_ai.in_client = client;
        g_ai.capture = cap;
        g_ai.in_buf_frames = (int)frames;
        g_ai.in_channels = channels;
        hr = IAudioClient_Start(client);
        if (FAILED(hr)) {
            snprintf(err, err_sz, "WASAPI capture start failed (0x%08lx)", (unsigned long)hr);
            IAudioCaptureClient_Release(cap); cap = NULL; g_ai.capture = NULL;
            IAudioClient_Release(client); g_ai.in_client = NULL;
            return -1;
        }
        g_ai.wasapi_in = 1;
        return 0;
    } else {
        IAudioRenderClient *ren = NULL;
        hr = IAudioClient_GetService(client, &IID_IAudioRenderClient, (void **)&ren);
        if (FAILED(hr) || !ren) {
            snprintf(err, err_sz, "WASAPI render service failed (0x%08lx)", (unsigned long)hr);
            IAudioClient_Release(client);
            return -1;
        }
        g_ai.out_client = client;
        g_ai.render = ren;
        g_ai.out_buf_frames = (int)frames;
        g_ai.out_channels = channels;
        hr = IAudioClient_Start(client);
        if (FAILED(hr)) {
            snprintf(err, err_sz, "WASAPI render start failed (0x%08lx)", (unsigned long)hr);
            IAudioRenderClient_Release(ren); ren = NULL; g_ai.render = NULL;
            IAudioClient_Release(client); g_ai.out_client = NULL;
            return -1;
        }
        g_ai.wasapi_out = 1;
        g_ai.out_started = 1;
        return 0;
    }
}

static void cap_push_frame(float l, float r) {
    if (!g_ai.cap_l || !g_ai.cap_r) return;
    if (g_ai.cap_len >= g_ai.cap_cap) {
        g_ai.cap_head = (g_ai.cap_head + 1) % g_ai.cap_cap;
        g_ai.cap_len--;
    }
    int tail = (g_ai.cap_head + g_ai.cap_len) % g_ai.cap_cap;
    g_ai.cap_l[tail] = l;
    g_ai.cap_r[tail] = r;
    g_ai.cap_len++;
}

static int cap_pop_frame(float *l, float *r) {
    if (!g_ai.cap_l || g_ai.cap_len <= 0) { *l = 0.0f; *r = 0.0f; return 0; }
    *l = g_ai.cap_l[g_ai.cap_head];
    *r = g_ai.cap_r[g_ai.cap_head];
    g_ai.cap_head = (g_ai.cap_head + 1) % g_ai.cap_cap;
    g_ai.cap_len--;
    return 1;
}

static void cap_push_pcm16(const short *p, int frames, int channels) {
    if (channels == 1) {
        for (int i = 0; i < frames; i++) {
            float v = (float)p[i] / 32768.0f;
            cap_push_frame(v, v);
        }
    } else {
        for (int i = 0; i < frames; i++) {
            float l = (float)p[i * 2] / 32768.0f;
            float r = (float)p[i * 2 + 1] / 32768.0f;
            cap_push_frame(l, r);
        }
    }
}

static void wasapi_capture_poll(void) {
    if (!g_ai.wasapi_in || !g_ai.capture) return;
    UINT32 packets = 0;
    while (SUCCEEDED(IAudioCaptureClient_GetNextPacketSize(g_ai.capture, &packets)) && packets > 0) {
        BYTE *data = NULL;
        UINT32 frames = 0;
        DWORD flags = 0;
        if (FAILED(IAudioCaptureClient_GetBuffer(g_ai.capture, &data, &frames, &flags, NULL, NULL))) break;
        if (frames > 0) {
            if (flags & AUDCLNT_BUFFERFLAGS_SILENT) {
                for (UINT32 i = 0; i < frames; i++) cap_push_frame(0.0f, 0.0f);
            } else if (g_ai.in_channels == 1) {
                cap_push_pcm16((const short *)data, (int)frames, 1);
            } else {
                cap_push_pcm16((const short *)data, (int)frames, 2);
            }
        }
        IAudioCaptureClient_ReleaseBuffer(g_ai.capture, frames);
    }
    if (g_ai.cap_len > (int)(HW_RATE * 0.25)) {
        int drop = g_ai.cap_len - (int)(HW_RATE * 0.25);
        g_ai.cap_head = (g_ai.cap_head + drop) % g_ai.cap_cap;
        g_ai.cap_len -= drop;
    }
}

static void out_push(float v) {
    if (!g_ai.out_ring) return;
    if (g_ai.out_len >= g_ai.out_cap) {
        g_ai.out_head = (g_ai.out_head + 1) % g_ai.out_cap;
        g_ai.out_len--;
    }
    int tail = (g_ai.out_head + g_ai.out_len) % g_ai.out_cap;
    g_ai.out_ring[tail] = v;
    g_ai.out_len++;
}

static void wasapi_render_poll(void) {
    if (!g_ai.wasapi_out || !g_ai.render || !g_ai.out_client) return;
    UINT32 padding = 0;
    if (FAILED(IAudioClient_GetCurrentPadding(g_ai.out_client, &padding))) return;
    if ((int)padding > g_ai.out_buf_frames) return;
    UINT32 chunk = HW_RATE / 50;
    if (chunk > (UINT32)g_ai.out_buf_frames) chunk = (UINT32)g_ai.out_buf_frames;
    if (padding >= chunk) return;
    UINT32 avail = chunk - padding;
    if ((int)(padding + avail) > g_ai.out_buf_frames) avail = (UINT32)g_ai.out_buf_frames - padding;
    if (avail == 0) return;
    if (g_ai.out_len > (int)(HW_RATE * 0.2)) {
        int drop = g_ai.out_len - (int)(HW_RATE * 0.2);
        g_ai.out_head = (g_ai.out_head + drop) % g_ai.out_cap;
        g_ai.out_len -= drop;
    }
    BYTE *data = NULL;
    if (FAILED(IAudioRenderClient_GetBuffer(g_ai.render, avail, &data))) return;
    short *p = (short *)data;
    int ch = g_ai.out_channels;
    for (UINT32 i = 0; i < avail; i++) {
        float v = 0.0f;
        if (g_ai.out_len > 0) {
            v = g_ai.out_ring[g_ai.out_head];
            g_ai.out_head = (g_ai.out_head + 1) % g_ai.out_cap;
            g_ai.out_len--;
        }
        v = sd_clampf(v, -1.0f, 1.0f);
        short s = (short)lrintf(v * 32767.0f);
        if (ch == 1) p[i] = s;
        else { p[i * 2] = s; p[i * 2 + 1] = s; }
    }
    IAudioRenderClient_ReleaseBuffer(g_ai.render, avail, 0);
}

/* ---------------- open / close ---------------- */

static void close_devices(void) {
    if (g_ai.hwi) {
        waveInStop(g_ai.hwi);
        waveInReset(g_ai.hwi);
        for (int i = 0; i < HW_BUFS; i++) {
            if (g_ai.in_hdr[i].dwFlags & WHDR_PREPARED) waveInUnprepareHeader(g_ai.hwi, &g_ai.in_hdr[i], sizeof(WAVEHDR));
        }
        waveInClose(g_ai.hwi);
        g_ai.hwi = NULL;
    }
    if (g_ai.hwo) {
        waveOutReset(g_ai.hwo);
        for (int i = 0; i < HW_BUFS; i++) {
            if (g_ai.out_hdr[i].dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(g_ai.hwo, &g_ai.out_hdr[i], sizeof(WAVEHDR));
        }
        waveOutClose(g_ai.hwo);
        g_ai.hwo = NULL;
    }
    if (g_ai.capture) { IAudioCaptureClient_Release(g_ai.capture); g_ai.capture = NULL; }
    if (g_ai.render) { IAudioRenderClient_Release(g_ai.render); g_ai.render = NULL; }
    if (g_ai.in_client) { IAudioClient_Stop(g_ai.in_client); IAudioClient_Release(g_ai.in_client); g_ai.in_client = NULL; }
    if (g_ai.out_client) { IAudioClient_Stop(g_ai.out_client); IAudioClient_Release(g_ai.out_client); g_ai.out_client = NULL; }
    if (g_ai.en) { IMMDeviceEnumerator_Release(g_ai.en); g_ai.en = NULL; }
    if (g_ai.in_evt) { CloseHandle(g_ai.in_evt); g_ai.in_evt = NULL; }
    if (g_ai.out_evt) { CloseHandle(g_ai.out_evt); g_ai.out_evt = NULL; }
    g_ai.in_queued = 0;
    g_ai.out_queued = 0;
    g_ai.prefill = 0;
    g_ai.cur_in = -999;
    g_ai.cur_out = -999;
    g_ai.wasapi_in = 0;
    g_ai.wasapi_out = 0;
    g_ai.in_buf_frames = 0;
    g_ai.out_buf_frames = 0;
    g_ai.out_started = 0;
    g_ai.cap_head = g_ai.cap_len = 0;
    g_ai.out_head = g_ai.out_len = 0;
    EnterCriticalSection(&g_app.audio.lock);
    g_app.audio.hw_in_open = false;
    g_app.audio.hw_out_open = false;
    LeaveCriticalSection(&g_app.audio.lock);
}

static void open_devices(void) {
    close_devices();
    AudioState *a = &g_app.audio;
    int in_dev, out_dev, backend, iq;
    EnterCriticalSection(&a->lock);
    in_dev = a->in_dev;
    out_dev = a->out_dev;
    backend = a->backend;
    iq = a->iq_enabled;
    LeaveCriticalSection(&a->lock);

    int use_wasapi = (backend != 3);
    int exclusive = (backend == 2);
    char err[160] = "";
    int in_channels = (iq && in_dev != -2) ? 2 : 1;

    if (in_dev != -2 && (in_dev < 0 || in_dev < a->in_count)) {
        int opened = 0;
        if (use_wasapi) {
            err[0] = 0;
            if (wasapi_open_client(1, in_dev, exclusive, in_channels, err, sizeof(err)) == 0) {
                opened = 1;
                EnterCriticalSection(&a->lock);
                a->hw_in_open = true;
                LeaveCriticalSection(&a->lock);
            } else if (exclusive) {
                err[0] = 0;
                if (wasapi_open_client(1, in_dev, 0, in_channels, err, sizeof(err)) == 0) {
                    opened = 1;
                    set_backend_name("WASAPI shared (exclusive unsupported)");
                    EnterCriticalSection(&a->lock);
                    a->hw_in_open = true;
                    LeaveCriticalSection(&a->lock);
                }
            }
        }
        if (!opened && (backend == 3 || !use_wasapi || !g_ai.wasapi_ok)) {
            g_ai.in_evt = CreateEventA(NULL, FALSE, FALSE, NULL);
            WAVEFORMATEX wfx;
            memset(&wfx, 0, sizeof(wfx));
            wfx.wFormatTag = WAVE_FORMAT_PCM;
            wfx.nChannels = (WORD)in_channels;
            wfx.nSamplesPerSec = HW_RATE;
            wfx.wBitsPerSample = 16;
            wfx.nBlockAlign = (WORD)(in_channels * 2);
            wfx.nAvgBytesPerSec = HW_RATE * wfx.nBlockAlign;
            UINT dev = (in_dev < 0) ? WAVE_MAPPER : (UINT)in_dev;
            MMRESULT mr = waveInOpen(&g_ai.hwi, dev, &wfx, (DWORD_PTR)g_ai.in_evt, 0, CALLBACK_EVENT);
            if (mr == MMSYSERR_NOERROR) {
                memset(g_ai.in_hdr, 0, sizeof(g_ai.in_hdr));
                int blen = HW_BUF_SAMPLES * in_channels * 2;
                for (int i = 0; i < HW_BUFS; i++) {
                    g_ai.in_hdr[i].lpData = (LPSTR)g_ai.in_buf[i];
                    g_ai.in_hdr[i].dwBufferLength = blen;
                    waveInPrepareHeader(g_ai.hwi, &g_ai.in_hdr[i], sizeof(WAVEHDR));
                    waveInAddBuffer(g_ai.hwi, &g_ai.in_hdr[i], sizeof(WAVEHDR));
                }
                waveInStart(g_ai.hwi);
                g_ai.in_queued = 1;
                g_ai.in_is_stereo = (in_channels == 2);
                EnterCriticalSection(&a->lock);
                a->hw_in_open = true;
                LeaveCriticalSection(&a->lock);
                opened = 1;
            } else {
                if (g_ai.in_evt) { CloseHandle(g_ai.in_evt); g_ai.in_evt = NULL; }
                app_set_status("Input device open failed (%u)", (unsigned)mr);
            }
        } else if (!opened && err[0]) {
            app_set_status("Input device open failed: %s", err);
        }
    }

    if (out_dev != -2 && (out_dev < 0 || out_dev < a->out_count)) {
        int opened = 0;
        if (use_wasapi) {
            err[0] = 0;
            if (wasapi_open_client(0, out_dev, exclusive, 1, err, sizeof(err)) == 0) {
                opened = 1;
                EnterCriticalSection(&a->lock);
                a->hw_out_open = true;
                LeaveCriticalSection(&a->lock);
            } else if (exclusive) {
                err[0] = 0;
                if (wasapi_open_client(0, out_dev, 0, 1, err, sizeof(err)) == 0) {
                    opened = 1;
                    set_backend_name("WASAPI shared (exclusive unsupported)");
                    EnterCriticalSection(&a->lock);
                    a->hw_out_open = true;
                    LeaveCriticalSection(&a->lock);
                }
            }
        }
        if (!opened && (backend == 3 || !use_wasapi || !g_ai.wasapi_ok)) {
            g_ai.out_evt = CreateEventA(NULL, FALSE, FALSE, NULL);
            WAVEFORMATEX wfx;
            memset(&wfx, 0, sizeof(wfx));
            wfx.wFormatTag = WAVE_FORMAT_PCM;
            wfx.nChannels = 1;
            wfx.nSamplesPerSec = HW_RATE;
            wfx.wBitsPerSample = 16;
            wfx.nBlockAlign = 2;
            wfx.nAvgBytesPerSec = HW_RATE * 2;
            UINT dev = (out_dev < 0) ? WAVE_MAPPER : (UINT)out_dev;
            MMRESULT mr = waveOutOpen(&g_ai.hwo, dev, &wfx, (DWORD_PTR)g_ai.out_evt, 0, CALLBACK_EVENT);
            if (mr == MMSYSERR_NOERROR) {
                memset(g_ai.out_hdr, 0, sizeof(g_ai.out_hdr));
                for (int i = 0; i < HW_BUFS; i++) {
                    g_ai.out_hdr[i].lpData = (LPSTR)g_ai.out_buf[i];
                    g_ai.out_hdr[i].dwBufferLength = HW_BUF_SAMPLES * 2;
                    waveOutPrepareHeader(g_ai.hwo, &g_ai.out_hdr[i], sizeof(WAVEHDR));
                }
                g_ai.prefill = 3;
                EnterCriticalSection(&a->lock);
                a->hw_out_open = true;
                LeaveCriticalSection(&a->lock);
                opened = 1;
            } else {
                if (g_ai.out_evt) { CloseHandle(g_ai.out_evt); g_ai.out_evt = NULL; }
                app_set_status("Output device open failed (%u)", (unsigned)mr);
            }
        } else if (!opened && err[0]) {
            app_set_status("Output device open failed: %s", err);
        }
    }
    g_ai.cur_in = in_dev;
    g_ai.cur_out = out_dev;
    g_ai.last_tick_ms = GetTickCount64();
}

/* ---------------- processing ---------------- */

static void update_rx_fx_settings(void) {
    AudioState *a = &g_app.audio;
    float low, high, nf, nq;
    int bp, notch;
    EnterCriticalSection(&a->lock);
    low = a->bp_low_hz; high = a->bp_high_hz; bp = a->bp_enabled;
    nf = a->notch_freq_hz; nq = a->notch_q; notch = a->notch_enabled;
    LeaveCriticalSection(&a->lock);
    if (low < 50.0f) low = 50.0f;
    if (high > (float)SR * 0.45f) high = (float)SR * 0.45f;
    if (high < low + 50.0f) high = low + 50.0f;
    if (bp != g_ai.bp_on_c || low != g_ai.bp_low_c || high != g_ai.bp_high_c) {
        float fc = sqrtf(low * high);
        float q = fc / (high - low);
        if (q < 0.3f) q = 0.3f;
        bq_highpass(&g_ai.hp, low, 0.707f);
        bq_lowpass(&g_ai.lp, high, 0.707f);
        (void)q;
        g_ai.bp_on_c = bp; g_ai.bp_low_c = low; g_ai.bp_high_c = high;
        bq_reset(&g_ai.hp); bq_reset(&g_ai.lp);
    }
    if (notch != g_ai.notch_on_c || nf != g_ai.notch_f_c || nq != g_ai.notch_q_c) {
        bq_notch(&g_ai.notch, nf, nq);
        g_ai.notch_on_c = notch; g_ai.notch_f_c = nf; g_ai.notch_q_c = nq;
        bq_reset(&g_ai.notch);
    }
}

static void process_rx_block(float *rx, int n) {
    AudioState *a = &g_app.audio;
    float in_gain_db, agc_target, agc_max;
    int agc_on, bp_on, notch_on, nr_on;
    float nr_strength;
    EnterCriticalSection(&a->lock);
    in_gain_db = a->in_gain_db;
    agc_on = a->agc_enabled;
    agc_target = a->agc_target_db;
    agc_max = a->agc_max_gain_db;
    bp_on = a->bp_enabled;
    notch_on = a->notch_enabled;
    nr_on = a->nr_enabled;
    nr_strength = a->nr_strength;
    LeaveCriticalSection(&a->lock);

    float gain = db_to_lin(in_gain_db);
    for (int i = 0; i < n; i++) rx[i] *= gain;

    if (agc_on) {
        float sum = 0.0f;
        for (int i = 0; i < n; i++) sum += rx[i] * rx[i];
        float rms = sqrtf(sum / (float)n);
        float target = db_to_lin(agc_target);
        float desired = target / (rms + 1e-5f);
        float maxg = db_to_lin(agc_max);
        if (desired > maxg) desired = maxg;
        if (desired < 0.05f) desired = 0.05f;
        if (g_ai.agc_gain <= 0.0f) g_ai.agc_gain = desired;
        float coeff = (desired < g_ai.agc_gain) ? 0.35f : 0.02f;
        g_ai.agc_gain += (desired - g_ai.agc_gain) * coeff;
        for (int i = 0; i < n; i++) rx[i] *= g_ai.agc_gain;
    } else {
        g_ai.agc_gain = 1.0f;
    }

    update_rx_fx_settings();
    if (bp_on) {
        for (int i = 0; i < n; i++) rx[i] = bq_run(&g_ai.lp, bq_run(&g_ai.hp, rx[i]));
    }
    if (notch_on) {
        for (int i = 0; i < n; i++) rx[i] = bq_run(&g_ai.notch, rx[i]);
    }
    if (nr_on) {
        float tmp[TICK_SAMPLES];
        g_ai.nr_strength_c = nr_strength;
        nr_feed(rx, n, tmp);
        memcpy(rx, tmp, (size_t)n * sizeof(float));
        g_ai.nr_was_on = 1;
    } else if (g_ai.nr_was_on) {
        nr_reset(&g_ai.nr);
        g_ai.nr_was_on = 0;
    }

    float sum = 0.0f, peak = 0.0f;
    for (int i = 0; i < n; i++) {
        float v = rx[i];
        sum += v * v;
        float av = fabsf(v);
        if (av > peak) peak = av;
    }
    float rms = sqrtf(sum / (float)n);
    EnterCriticalSection(&a->lock);
    a->rx_db = lin_to_db(rms);
    a->rx_peak_db = lin_to_db(peak);
    a->slice_a_db = a->rx_db;
    LeaveCriticalSection(&a->lock);
}

static void process_dual_watch(const float *rx, int n) {
    AudioState *a = &g_app.audio;
    int on, was_on;
    float off, width, mon_gain;
    EnterCriticalSection(&a->lock);
    on = a->dual_enabled;
    off = a->slice_b_offset_hz;
    width = a->slice_b_width_hz;
    mon_gain = a->slice_b_monitor_gain;
    LeaveCriticalSection(&a->lock);
    was_on = g_ai.dual_was_on;
    if (!on) {
        if (was_on) { g_ai.dual_was_on = 0; g_ai.slice_phase = 0.0; g_ai.slice_mon_phase = 0.0; }
        EnterCriticalSection(&a->lock);
        a->slice_b_db = -120.0f;
        LeaveCriticalSection(&a->lock);
        return;
    }
    if (!was_on) {
        g_ai.dual_was_on = 1;
        g_ai.slice_phase = 0.0;
        g_ai.slice_mon_phase = 0.0;
        bq_reset(&g_ai.slice_lp);
        g_ai.slice_lp_cut_c = -1.0f;
    }
    float cut = width * 0.5f;
    if (cut < 40.0f) cut = 40.0f;
    if (cut > 3000.0f) cut = 3000.0f;
    if (cut != g_ai.slice_lp_cut_c) {
        bq_lowpass(&g_ai.slice_lp, cut, 0.707f);
        bq_reset(&g_ai.slice_lp);
        g_ai.slice_lp_cut_c = cut;
    }
    double inc = 6.283185307179586 * (double)off / (double)SR;
    double mon_inc = 6.283185307179586 * 700.0 / (double)SR;
    float sum = 0.0f;
    for (int i = 0; i < n; i++) {
        float b = 2.0f * rx[i] * (float)cos(g_ai.slice_phase);
        g_ai.slice_phase += inc;
        if (g_ai.slice_phase > 6.283185307179586) g_ai.slice_phase -= 6.283185307179586;
        b = bq_run(&g_ai.slice_lp, b);
        sum += b * b;
        float m = 2.0f * b * (float)cos(g_ai.slice_mon_phase);
        g_ai.slice_mon_phase += mon_inc;
        if (g_ai.slice_mon_phase > 6.283185307179586) g_ai.slice_mon_phase -= 6.283185307179586;
        g_ai.slice_b_mon[i] = m * mon_gain;
    }
    float rms = sqrtf(sum / (float)n);
    EnterCriticalSection(&a->lock);
    a->slice_b_db = lin_to_db(rms);
    LeaveCriticalSection(&a->lock);
}

static void append_rx(const float *samples, int n) {
    AudioState *a = &g_app.audio;
    EnterCriticalSection(&a->lock);
    for (int i = 0; i < n; i++) {
        if (a->rx_len >= a->rx_cap) {
            a->rx_head = (a->rx_head + 1) % a->rx_cap;
            a->rx_len--;
        }
        int tail = (a->rx_head + a->rx_len) % a->rx_cap;
        a->rx[tail] = samples[i];
        a->rx_len++;
    }
    LeaveCriticalSection(&a->lock);
}

static void consume_capture_block(float *rx, int n) {
    AudioState *a = &g_app.audio;
    int iq_on, iq_side;
    float iq_off;
    EnterCriticalSection(&a->lock);
    iq_on = a->iq_enabled;
    iq_side = a->iq_sideband;
    iq_off = a->iq_offset_hz;
    LeaveCriticalSection(&a->lock);
    if (iq_on != g_ai.iq_was_on || iq_side != g_ai.iq_side_c || iq_off != g_ai.iq_off_c) {
        g_ai.iq_was_on = iq_on;
        g_ai.iq_side_c = iq_side;
        g_ai.iq_off_c = iq_off;
        g_ai.iq_phase = 0.0;
    }
    int frames = n * 3;
    if (iq_on) {
        double inc = 6.283185307179586 * (double)iq_off / (double)HW_RATE;
        if (iq_side) inc = -inc;
        float acc = 0.0f;
        int ac = 0, oi = 0;
        for (int i = 0; i < frames && oi < n; i++) {
            float l = 0.0f, r = 0.0f;
            cap_pop_frame(&l, &r);
            float v = l * (float)cos(g_ai.iq_phase) + r * (float)sin(g_ai.iq_phase);
            g_ai.iq_phase += inc;
            if (g_ai.iq_phase > 6.283185307179586) g_ai.iq_phase -= 6.283185307179586;
            if (g_ai.iq_phase < 0.0) g_ai.iq_phase += 6.283185307179586;
            acc += v;
            ac++;
            if (ac == 3) {
                rx[oi++] = acc / 3.0f;
                acc = 0.0f;
                ac = 0;
            }
        }
        while (oi < n) rx[oi++] = 0.0f;
    } else {
        float acc = 0.0f;
        int ac = 0, oi = 0;
        for (int i = 0; i < frames && oi < n; i++) {
            float l = 0.0f, r = 0.0f;
            cap_pop_frame(&l, &r);
            acc += (l + r) * 0.5f;
            ac++;
            if (ac == 3) {
                rx[oi++] = acc / 3.0f;
                acc = 0.0f;
                ac = 0;
            }
        }
        while (oi < n) rx[oi++] = 0.0f;
    }
}

static void render_tick(void) {
    AudioState *a = &g_app.audio;
    float tx[TICK_SAMPLES];
    float play[TICK_SAMPLES];
    float rx[TICK_SAMPLES];
    float mix[TICK_SAMPLES];

    EnterCriticalSection(&a->lock);
    ring_pop_locked(a->tx, a->tx_cap, &a->tx_head, &a->tx_len, tx, TICK_SAMPLES);
    ring_pop_locked(a->play, a->play_cap, &a->play_head, &a->play_len, play, TICK_SAMPLES);
    int in_dev = a->in_dev;
    int out_dev = a->out_dev;
    float noise = a->loop_noise;
    int hw_in = a->hw_in_open;
    int hw_out = a->hw_out_open;
    float out_gain_db = a->out_gain_db;
    int limiter = a->limiter_enabled;
    float ceiling_db = a->limiter_ceiling_db;
    LeaveCriticalSection(&a->lock);

    if (in_dev == -2) {
        for (int i = 0; i < TICK_SAMPLES; i++) {
            float v = tx[i];
            if (noise > 0.0f) v += noise * sd_gauss() * 0.15f;
            rx[i] = v;
        }
    } else if (hw_in) {
        if (!g_ai.wasapi_in) {
            for (int b = 0; b < HW_BUFS; b++) {
                if (g_ai.in_hdr[b].dwFlags & WHDR_DONE) {
                    cap_push_pcm16(g_ai.in_buf[b], HW_BUF_SAMPLES, g_ai.in_is_stereo ? 2 : 1);
                    waveInAddBuffer(g_ai.hwi, &g_ai.in_hdr[b], sizeof(WAVEHDR));
                }
            }
        }
        consume_capture_block(rx, TICK_SAMPLES);
    } else {
        memset(rx, 0, sizeof(rx));
    }

    process_rx_block(rx, TICK_SAMPLES);
    process_dual_watch(rx, TICK_SAMPLES);
    append_rx(rx, TICK_SAMPLES);
    audio_rec_feed(rx, TICK_SAMPLES);

    float out_gain = db_to_lin(out_gain_db);
    float ceiling = db_to_lin(ceiling_db);
    if (ceiling < 0.05f) ceiling = 0.05f;
    if (ceiling > 1.0f) ceiling = 1.0f;
    for (int i = 0; i < TICK_SAMPLES; i++) {
        float v = tx[i] * 0.92f + play[i] * 1.0f;
        if (g_ai.dual_was_on) v += g_ai.slice_b_mon[i];
        v *= out_gain;
        if (limiter) {
            if (v > ceiling) v = ceiling;
            else if (v < -ceiling) v = -ceiling;
        }
        mix[i] = v;
    }

    if (hw_out) {
        if (g_ai.wasapi_out) {
            for (int i = 0; i < TICK_SAMPLES; i++) {
                float v = mix[i];
                out_push(v);
                out_push(v);
                out_push(v);
            }
        } else if (g_ai.hwo) {
            for (int b = 0; b < HW_BUFS; b++) {
                if (g_ai.prefill > 0 || (g_ai.out_hdr[b].dwFlags & WHDR_DONE)) {
                    short *p = g_ai.out_buf[b];
                    for (int i = 0; i < TICK_SAMPLES; i++) {
                        float v = sd_clampf(mix[i], -1.0f, 1.0f);
                        short s = (short)lrintf(v * 32767.0f);
                        p[i * 3] = s;
                        p[i * 3 + 1] = s;
                        p[i * 3 + 2] = s;
                    }
                    waveOutWrite(g_ai.hwo, &g_ai.out_hdr[b], sizeof(WAVEHDR));
                    if (g_ai.prefill > 0) g_ai.prefill--;
                    break;
                }
            }
        }
    }

    float txsum = 0.0f, rxsum = 0.0f, outsum = 0.0f;
    float txpeak = 0.0f, outpeak = 0.0f;
    for (int i = 0; i < TICK_SAMPLES; i++) {
        txsum += tx[i] * tx[i];
        rxsum += rx[i] * rx[i];
        outsum += mix[i] * mix[i];
        if (fabsf(tx[i]) > txpeak) txpeak = fabsf(tx[i]);
        if (fabsf(mix[i]) > outpeak) outpeak = fabsf(mix[i]);
    }
    float txrms = sqrtf(txsum / TICK_SAMPLES);
    float rxrms = sqrtf(rxsum / TICK_SAMPLES);
    float outrms = sqrtf(outsum / TICK_SAMPLES);
    g_ai.tx_level_s = g_ai.tx_level_s * 0.8f + txrms * 0.2f;
    g_ai.rx_level_s = g_ai.rx_level_s * 0.8f + rxrms * 0.2f;
    if (g_ai.tx_level_s < 1e-6f) g_ai.tx_level_s = 0.0f;
    if (g_ai.rx_level_s < 1e-6f) g_ai.rx_level_s = 0.0f;
    EnterCriticalSection(&a->lock);
    a->tx_level = g_ai.tx_level_s;
    a->rx_level = g_ai.rx_level_s;
    a->tx_db = lin_to_db(txrms);
    a->tx_peak_db = lin_to_db(txpeak);
    a->out_db = lin_to_db(outrms);
    a->out_peak_db = lin_to_db(outpeak);
    LeaveCriticalSection(&a->lock);
}

/* ---------------- threads ---------------- */

static DWORD WINAPI dsp_thread_proc(LPVOID arg) {
    (void)arg;
    float buf[320];
    AudioState *a = &g_app.audio;
    while (WaitForSingleObject(g_ai.stop_evt, 10) == WAIT_TIMEOUT) {
        int n = 0;
        EnterCriticalSection(&a->lock);
        while (n < (int)(sizeof(buf) / sizeof(buf[0])) && a->rx_len > 0) {
            buf[n++] = a->rx[a->rx_head];
            a->rx_head = (a->rx_head + 1) % a->rx_cap;
            a->rx_len--;
        }
        LeaveCriticalSection(&a->lock);
        if (n <= 0) continue;
        app_spectrum_update(buf, n);
        double utc = sd_utc_now();
        EnterCriticalSection(&g_app.lock);
        ModeId mode = g_app.mode;
        switch (mode) {
            case MODE_FT8: ftx_feed(buf, n, utc); break;
            case MODE_FT4: ftx_feed(buf, n, utc); break;
            case MODE_WSPR: wspr_feed(buf, n, utc); break;
            case MODE_RTTY: rtty_feed(buf, n); break;
            case MODE_CW: cw_feed(buf, n); break;
            case MODE_PSK31: psk31_feed(buf, n); break;
            case MODE_SSTV: sstv_feed(buf, n); break;
            case MODE_AX25: ax25_feed(buf, n); break;
            case MODE_FREEDV: freedv_feed(buf, n); break;
            default: break;
        }
        LeaveCriticalSection(&g_app.lock);
    }
    return 0;
}

static DWORD WINAPI audio_thread_proc(LPVOID arg) {
    (void)arg;
    HRESULT co = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    timeBeginPeriod(1);
    AudioState *a = &g_app.audio;
    int64_t last_enum = 0;
    while (WaitForSingleObject(g_ai.stop_evt, 2) == WAIT_TIMEOUT) {
        EnterCriticalSection(&a->lock);
        bool dirty = a->dirty;
        a->dirty = false;
        LeaveCriticalSection(&a->lock);
        if (dirty) {
            open_devices();
            g_ai.last_tick_ms = GetTickCount64();
        }
        int64_t now = GetTickCount64();
        if (now - last_enum >= 1000) {
            last_enum = now;
            refresh_devices(0);
            EnterCriticalSection(&a->lock);
            dirty = a->dirty;
            a->dirty = false;
            LeaveCriticalSection(&a->lock);
            if (dirty) {
                open_devices();
                g_ai.last_tick_ms = GetTickCount64();
            }
        }
        if (g_ai.wasapi_in) wasapi_capture_poll();
        if (g_ai.wasapi_out) wasapi_render_poll();
        now = GetTickCount64();
        int ticks = 0;
        while (now - g_ai.last_tick_ms >= 20 && ticks < 5) {
            render_tick();
            if (g_ai.wasapi_out) wasapi_render_poll();
            g_ai.last_tick_ms += 20;
            ticks++;
        }
        if (now - g_ai.last_tick_ms > 400) g_ai.last_tick_ms = now;
    }
    close_devices();
    if (SUCCEEDED(co)) CoUninitialize();
    timeEndPeriod(1);
    return 0;
}

/* ---------------- public API ---------------- */

int audio_init(void) {
    if (g_audio_inited) return 0;
    memset(&g_ai, 0, sizeof(g_ai));
    AudioState *a = &g_app.audio;
    EnterCriticalSection(&a->lock);
    a->tx_cap = SR * 300;
    a->rx_cap = SR * 16;
    a->play_cap = SR * 30;
    a->tx = (float *)calloc((size_t)a->tx_cap, sizeof(float));
    a->rx = (float *)calloc((size_t)a->rx_cap, sizeof(float));
    a->play = (float *)calloc((size_t)a->play_cap, sizeof(float));
    a->tx_head = a->tx_len = 0;
    a->rx_head = a->rx_len = 0;
    a->play_head = a->play_len = 0;
    a->in_dev = -2;
    a->out_dev = -1;
    a->dirty = false;
    a->running = false;
    a->in_count = 0;
    a->out_count = 0;
    a->backend = 0;
    a->dev_version = 1;
    snprintf(a->backend_name, sizeof(a->backend_name), "WASAPI shared");
    a->in_gain_db = 0.0f;
    a->out_gain_db = 0.0f;
    a->agc_enabled = 0;
    a->agc_target_db = -18.0f;
    a->agc_max_gain_db = 24.0f;
    a->limiter_enabled = 1;
    a->limiter_ceiling_db = -1.0f;
    a->bp_enabled = 0;
    a->bp_low_hz = 300.0f;
    a->bp_high_hz = 2700.0f;
    a->notch_enabled = 0;
    a->notch_freq_hz = 1000.0f;
    a->notch_q = 10.0f;
    a->nr_enabled = 0;
    a->nr_strength = 0.5f;
    a->rx_db = -120.0f;
    a->rx_peak_db = -120.0f;
    a->tx_db = -120.0f;
    a->tx_peak_db = -120.0f;
    a->out_db = -120.0f;
    a->out_peak_db = -120.0f;
    a->slice_a_db = -120.0f;
    a->slice_b_db = -120.0f;
    a->smeter_offset_db = 0.0f;
    a->dual_enabled = 0;
    a->slice_b_offset_hz = 1000.0f;
    a->slice_b_width_hz = 300.0f;
    a->slice_b_monitor_gain = 0.7f;
    a->iq_enabled = 0;
    a->iq_sideband = 0;
    a->iq_offset_hz = 1500.0f;
    LeaveCriticalSection(&a->lock);

    g_ai.cap_cap = CAP_RING_FRAMES;
    g_ai.cap_l = (float *)calloc((size_t)g_ai.cap_cap, sizeof(float));
    g_ai.cap_r = (float *)calloc((size_t)g_ai.cap_cap, sizeof(float));
    g_ai.out_cap = OUT_RING_FRAMES;
    g_ai.out_ring = (float *)calloc((size_t)g_ai.out_cap, sizeof(float));
    g_ai.cap_head = g_ai.cap_len = 0;
    g_ai.out_head = g_ai.out_len = 0;
    g_ai.bp_low_c = g_ai.bp_high_c = -1.0f;
    g_ai.notch_f_c = g_ai.notch_q_c = -1.0f;
    g_ai.slice_lp_cut_c = -1.0f;
    g_ai.agc_gain = 1.0f;
    g_ai.iq_was_on = -1;
    g_ai.iq_side_c = -1;
    g_ai.iq_off_c = -1.0f;
    g_ai.dual_was_on = 0;
    nr_reset(&g_ai.nr);

    refresh_devices(1);
    audio_rec_init();
    g_ai.cur_in = -999;
    g_ai.cur_out = -999;
    g_audio_inited = true;
    return 0;
}

void audio_start(void) {
    if (!g_audio_inited) audio_init();
    if (g_ai.thread) return;
    g_ai.stop_evt = CreateEventA(NULL, TRUE, FALSE, NULL);
    g_ai.thread = CreateThread(NULL, 0, audio_thread_proc, NULL, 0, NULL);
    g_ai.proc_thread = CreateThread(NULL, 0, dsp_thread_proc, NULL, 0, NULL);
    EnterCriticalSection(&g_app.audio.lock);
    g_app.audio.running = true;
    g_app.audio.dirty = true;
    LeaveCriticalSection(&g_app.audio.lock);
}

void audio_stop(void) {
    if (!g_ai.thread) return;
    SetEvent(g_ai.stop_evt);
    WaitForSingleObject(g_ai.thread, 3000);
    CloseHandle(g_ai.thread);
    if (g_ai.proc_thread) {
        WaitForSingleObject(g_ai.proc_thread, 6000);
        CloseHandle(g_ai.proc_thread);
        g_ai.proc_thread = NULL;
    }
    CloseHandle(g_ai.stop_evt);
    g_ai.thread = NULL;
    g_ai.stop_evt = NULL;
    g_app.audio.running = false;
}

void audio_request_reconfigure(void) {
    AudioState *a = &g_app.audio;
    EnterCriticalSection(&a->lock);
    a->dirty = true;
    a->tx_head = a->tx_len = 0;
    a->rx_head = a->rx_len = 0;
    a->play_head = a->play_len = 0;
    LeaveCriticalSection(&a->lock);
}

void audio_processing_changed(void) {
    /* filters read settings each block; reset transient state */
    g_ai.agc_gain = 1.0f;
    bq_reset(&g_ai.hp);
    bq_reset(&g_ai.lp);
    bq_reset(&g_ai.notch);
    nr_reset(&g_ai.nr);
    g_ai.nr_was_on = 0;
}

void audio_loopback_set_noise(float noise) {
    EnterCriticalSection(&g_app.audio.lock);
    g_app.audio.loop_noise = sd_clampf(noise, 0.0f, 1.0f);
    LeaveCriticalSection(&g_app.audio.lock);
}

void audio_reset_buffers(void) {
    AudioState *a = &g_app.audio;
    EnterCriticalSection(&a->lock);
    a->tx_head = a->tx_len = 0;
    a->rx_head = a->rx_len = 0;
    a->play_head = a->play_len = 0;
    LeaveCriticalSection(&a->lock);
}
