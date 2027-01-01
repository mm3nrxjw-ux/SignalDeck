#ifndef SIGNALDECK_APP_H
#define SIGNALDECK_APP_H

#ifndef _WIN32
#define _WIN32
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "cJSON.h"

#define SD_VERSION "1.3.0b"
#define SD_NAME "SignalDeck"

#define SR 16000
#define SR_DV 8000
#define SPECTRUM_BINS 256
#define SPECTRUM_FFT 1024
#define SPECTRUM_MAX_FFT 4096
#define LOG_CAP 200
#define LOG_TEXT_MAX 1024
#define LOG_EXTRA_MAX 64

typedef enum {
    MODE_FT8 = 0,
    MODE_FT4,
    MODE_WSPR,
    MODE_RTTY,
    MODE_CW,
    MODE_PSK31,
    MODE_SSTV,
    MODE_AX25,
    MODE_FREEDV,
    MODE_COUNT
} ModeId;

typedef enum {
    LOG_INFO = 0,
    LOG_RX,
    LOG_TX,
    LOG_DECODE,
    LOG_FRAME,
    LOG_IMAGE,
    LOG_VOICE,
    LOG_ERROR
} LogKind;

typedef struct {
    int id;
    char time[16];
    int kind;
    float snr;
    float dt;
    float df;
    char extra[LOG_EXTRA_MAX];
    char text[LOG_TEXT_MAX];
} LogEntry;

typedef struct {
    LogEntry entries[LOG_CAP];
    int head;
    int count;
    int next_id;
    CRITICAL_SECTION lock;
} ModeLog;

typedef struct {
    CRITICAL_SECTION lock;
    float *tx;
    int tx_cap;
    int tx_head;
    int tx_len;
    float *rx;
    int rx_cap;
    int rx_head;
    int rx_len;
    float *play;
    int play_cap;
    int play_head;
    int play_len;
    int in_dev;
    int out_dev;
    bool dirty;
    bool running;
    bool hw_in_open;
    bool hw_out_open;
    float rx_level;
    float tx_level;
    float loop_noise;
    int in_count;
    int out_count;
    char in_names[24][128];
    char out_names[24][128];
    int backend;
    int dev_version;
    char backend_name[48];
    float in_gain_db;
    float out_gain_db;
    int agc_enabled;
    float agc_target_db;
    float agc_max_gain_db;
    int limiter_enabled;
    float limiter_ceiling_db;
    int bp_enabled;
    float bp_low_hz;
    float bp_high_hz;
    int notch_enabled;
    float notch_freq_hz;
    float notch_q;
    int nr_enabled;
    float nr_strength;
    float rx_db;
    float rx_peak_db;
    float tx_db;
    float tx_peak_db;
    float out_db;
    float out_peak_db;
    float slice_a_db;
    float slice_b_db;
    float smeter_offset_db;
    int dual_enabled;
    float slice_b_offset_hz;
    float slice_b_width_hz;
    float slice_b_monitor_gain;
    int iq_enabled;
    int iq_sideband;
    float iq_offset_hz;
} AudioState;

typedef struct {
    ModeId mode;
    CRITICAL_SECTION lock;
    ModeLog logs[MODE_COUNT];
    AudioState audio;
    bool running;
    int port;
    char callsign[16];
    char grid[8];
    double dial_mhz;
    float spectrum[SPECTRUM_BINS];
    CRITICAL_SECTION spectrum_lock;
    int spec_fft_size;
    int spec_avg;
    float spec_span_hz;
    uint8_t *sstv_img;
    int sstv_w;
    int sstv_h;
    int sstv_version;
    float sstv_progress;
    char sstv_mode[24];
    CRITICAL_SECTION sstv_lock;
    volatile int freedv_sync;
    volatile float freedv_snr;
    volatile int freedv_ptt;
    int freedv_mode_id;
    volatile int kiss_clients;
    volatile int kiss_rx_frames;
    volatile int kiss_tx_frames;
    char status_msg[256];
    uint32_t tx_serial;
    volatile int quit_requested;
    volatile int tx_armed;
    volatile int tx_require_arm;
    volatile int tx_watchdog_s;
    volatile int tx_tripped;
} App;

typedef struct {
    int enabled;
    int connected;
    int split;
    char host[64];
    int port;
    double split_offset_khz;
    char ptt_mode[16];
    char ptt_port[32];
    int ptt_invert;
    int ptt_tail_ms;
    double freq_hz;
    double tx_freq_hz;
    char mode[16];
    int ptt;
    double power;
    double swr;
    double alc;
    int has_power;
    int has_swr;
    int has_alc;
    int hw_ready;
    char rig_name[64];
    char error[160];
} RigSnapshot;

extern App g_app;

/* util.c */
double sd_utc_now(void);
void sd_utc_hms(double utc, char *out, int out_sz);
void sd_local_time_hms(char *out, int out_sz);
uint32_t sd_rand(void);
void sd_srand(uint32_t seed);
float sd_randf(void);
float sd_gauss(void);
float sd_clampf(float x, float lo, float hi);
int sd_clampi(int x, int lo, int hi);
double sd_wrap_utc(double t, double period);
void sd_sleep_ms(int ms);

typedef struct {
    float *data;
    int len;
    int cap;
} FloatBuf;

void fbuf_init(FloatBuf *b);
void fbuf_free(FloatBuf *b);
void fbuf_clear(FloatBuf *b);
int fbuf_reserve(FloatBuf *b, int n);
int fbuf_append(FloatBuf *b, const float *x, int n);
int fbuf_push(FloatBuf *b, float x);

typedef struct {
    int sample_rate;
    int channels;
    int bits;
    int n_samples;
    float *samples; /* mono, normalized -1..1, at original sample rate */
} WavData;

int wav_load_file(const char *path, WavData *out);
int wav_load_mem(const uint8_t *data, int len, WavData *out);
void wav_free(WavData *w);
int wav_write_file(const char *path, const float *samples, int n, int sample_rate);
int wav_write_mem(const float *samples, int n, int sample_rate, uint8_t **out, int *out_len);
int resample_linear(const float *in, int in_n, int in_sr, int out_sr, FloatBuf *out);

typedef struct {
    float *window;
    float *spec;
    float *fft_re;
    float *fft_im;
    int n;
    int bins;
} Spectrum;

void spectrum_init(Spectrum *s, int n, int bins);
void spectrum_free(Spectrum *s);
void spectrum_compute(Spectrum *s, const float *samples, int n, float *out_bins);
void spectrum_compute_span(Spectrum *s, const float *samples, int n, float *out_bins, float span_hz);
void fft_radix2(float *re, float *im, int n);

/* logging and app helpers (app.c) */
void app_init_state(void);
const char *mode_id(ModeId m);
const char *mode_label(ModeId m);
ModeId mode_from_string(const char *s);
void app_log_add(ModeId mode, LogKind kind, const char *text, float snr, float dt, float df, const char *extra);
void app_set_status(const char *fmt, ...);
void app_broadcast_log(ModeId mode, const LogEntry *e);
void app_spectrum_update(const float *samples, int n);
void app_spectrum_configure(int fft_size, int avg, float span_hz);
void app_tx_enqueue(const float *samples, int n);
void app_tx_clear(void);
int app_tx_queued(void);
void app_play_enqueue(const float *samples, int n);
void app_set_sstv_image(const uint8_t *rgb, int w, int h, const char *mode_name, float progress);
void app_reset_mode(ModeId m);
void app_enter_mode(ModeId m);
void app_set_mode(ModeId m);
void app_clear_log(ModeId m);
int app_tx_allowed(char *err, int err_sz);
void app_set_tx_armed(int armed);
void app_set_tx_safety(int require_arm, int watchdog_s);

/* rig control / PTT / safety (rig.c) */
void rig_init(void);
void rig_stop(void);
void rig_configure(const char *host, int port, int enabled, int split, double split_offset_khz,
                   const char *ptt_mode, const char *ptt_port, int ptt_invert, int ptt_tail_ms);
void rig_sync_frequency(double dial_mhz);
void rig_sync_mode(ModeId mode);
int rig_test_connection(const char *host, int port, char *out, int out_sz);
int rig_tx_ready(char *err, int err_sz);
void rig_get_snapshot(RigSnapshot *out);
const char *rig_ptt_mode_name(int mode);

#define MSG_VALIDATION_TOKENS 10

typedef struct {
    char text[24];
    char kind[24];
    char explain[128];
} MsgTokenInfo;

typedef struct {
    int ok;
    char type[32];
    char error[128];
    int token_count;
    MsgTokenInfo tokens[MSG_VALIDATION_TOKENS];
} MsgValidation;

typedef struct {
    char call[16];
    char base_call[16];
    char dxcc[40];
    int cq_zone;
    int itu_zone;
    char grid[8];
    int worked_call;
    int worked_grid;
    int worked_dxcc;
    int new_country;
    int new_grid;
    double distance_km;
    double bearing_deg;
} CallLookup;

/* mode modules */
void ftx_reset(bool is_ft4);
void ftx_feed(const float *samples, int n, double utc);
int ftx_prepare_tx(const char *message, float freq, bool is_ft4, FloatBuf *out);
int ftx_selftest(bool is_ft4);
int ftx_decode_offline(const float *samples, int n, bool is_ft4, int emit);
void ftx_set_config(int iterations, int max_candidates, int min_score);
void ftx_get_config(int *iterations, int *max_candidates, int *min_score);
int ftx_redecode_last(int *count_out);
int ftx_last_slot_valid(void);
double ftx_last_finalized_utc(void);
int ftx_check_message(const char *message);

/* qso.c */
void qso_init(void);
void qso_on_mode_change(ModeId m);
void qso_on_decode(ModeId mode, const char *text, float snr, float dt, float df, double utc);
void qso_tick(double utc);
int qso_start_cq(float freq, char *err, int err_sz);
int qso_answer_cq(const char *message, const char *call, const char *grid, float freq, char *err, int err_sz);
int qso_approve(char *err, int err_sz);
void qso_stop(void);
void qso_note_manual_tx(const char *msg, float freq);
void qso_set_config(int auto_enabled, int review_before_tx, int retry_limit, int stop_on_73,
                    const char *contest, const char *exchange, int report);
void qso_get_config(int *auto_enabled, int *review_before_tx, int *retry_limit, int *stop_on_73,
                    char *contest, int contest_sz, char *exchange, int exchange_sz, int *report);
int qso_validate_message(const char *message, MsgValidation *out);
void qso_lookup_call(const char *message, const char *call, const char *grid, CallLookup *out);
cJSON *qso_build_json(void);
cJSON *qso_build_band_json(void);
cJSON *qso_build_lookup_json(const CallLookup *lk);
cJSON *qso_build_validation_json(const MsgValidation *v);
int qso_adif_read(char **out, int *out_len);
int qso_adif_export(void);
const char *qso_adif_path(void);
int grid_to_latlon(const char *grid, double *lat, double *lon);
double grid_distance_km(double lat1, double lon1, double lat2, double lon2);
double grid_bearing_deg(double lat1, double lon1, double lat2, double lon2);

void wspr_reset(void);
void wspr_feed(const float *samples, int n, double utc);
int wspr_prepare_tx(const char *call, const char *grid, int dbm, FloatBuf *out);
int wspr_selftest(void);
int wspr_decode_offline(const float *samples, int n, int emit);

void rtty_configure(float baud, float shift, float mark, bool reverse);
void rtty_reset(void);
void rtty_feed(const float *samples, int n);
int rtty_prepare_tx(const char *text, float baud, float shift, float mark, bool reverse, FloatBuf *out);
int rtty_selftest(void);

void cw_configure(float wpm, float tone);
void cw_reset(void);
void cw_feed(const float *samples, int n);
int cw_prepare_tx(const char *text, float wpm, float tone, FloatBuf *out);
int cw_selftest(void);

void psk31_configure(float tone);
void psk31_reset(void);
void psk31_feed(const float *samples, int n);
int psk31_prepare_tx(const char *text, float tone, FloatBuf *out);
int psk31_selftest(void);

void sstv_reset(void);
void sstv_feed(const float *samples, int n);
int sstv_prepare_tx(const char *mode_name, const uint8_t *rgb, int w, int h, FloatBuf *out);
int sstv_selftest(const char *mode_name);
int sstv_decode_offline(const float *samples, int n, int emit);
void sstv_make_test_pattern(uint8_t *rgb, int w, int h);
int sstv_mode_dims(const char *mode_name, int *w, int *h, float *duration_s);

void ax25_reset(void);
void ax25_feed(const float *samples, int n);
int ax25_prepare_tx(const char *src, int src_ssid, const char *dst, int dst_ssid,
                    const char *digis, const char *info, FloatBuf *out);
int ax25_selftest(void);
int kiss_start(int port);
void kiss_stop(void);
int kiss_port(void);

void freedv_reset(int mode_id);
void freedv_feed(const float *samples, int n);
int freedv_prepare_tx(const float *speech_16k, int n, int mode_id, FloatBuf *out);
int freedv_selftest(int mode_id);
int freedv_queue_test_tx(int mode_id);
void freedv_ptt_set(bool on, int mode_id);
int freedv_mode_from_string(const char *s);
const char *freedv_mode_name(int mode_id);
int freedv_get_last_rx_wav(uint8_t **wav, int *len);

/* audio.c */
int audio_init(void);
void audio_start(void);
void audio_stop(void);
void audio_request_reconfigure(void);
void audio_loopback_set_noise(float noise);
void audio_reset_buffers(void);
void audio_processing_changed(void);

/* recorder.c */
void audio_rec_init(void);
void audio_rec_feed(const float *samples, int n);
void audio_rec_start(void);
void audio_rec_stop(void);
void audio_rec_clear(void);
void audio_rec_capture_rolling(void);
int audio_rec_active(void);
float audio_rec_seconds(void);
int audio_rec_has_data(void);
int audio_rec_get_wav(uint8_t **wav, int *len);
int audio_rec_copy(FloatBuf *out);

/* server.c */
int server_start(int port);
void server_stop(void);
void server_broadcast_event(const char *json);
void server_broadcast_log(ModeId mode, const LogEntry *e);
void server_broadcast_status(void);
int server_port(void);

#endif
