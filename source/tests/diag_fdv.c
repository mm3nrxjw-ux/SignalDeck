#include "../src/app.h"

App g_app;

void app_broadcast_log(ModeId mode, const LogEntry *e) { (void)mode; (void)e; }
void app_log_add(ModeId mode, LogKind kind, const char *text, float snr, float dt, float df, const char *extra) {
    (void)mode; (void)kind; (void)extra;
    printf("[%d] %s\n", kind, text);
}
void app_tx_enqueue(const float *samples, int n) { (void)samples; (void)n; }
void app_play_enqueue(const float *samples, int n) { (void)samples; (void)n; }

int main(void) {
    sd_srand(31415);
    InitializeCriticalSection(&g_app.lock);
    int rc = freedv_selftest(0);
    printf("selftest rc=%d\n", rc);
    WavData w;
    if (wav_load_file("samples/freedv_speech.wav", &w) == 0) {
        FloatBuf b; fbuf_init(&b);
        resample_linear(w.samples, w.n_samples, w.sample_rate, 16000, &b);
        if (b.len > 80000) b.len = 80000;
        wav_write_file("build/fdv_orig.wav", b.data, b.len, 16000);
        printf("orig samples=%d\n", b.len);
        fbuf_free(&b); wav_free(&w);
    }
    uint8_t *wav = NULL; int len = 0;
    if (freedv_get_last_rx_wav(&wav, &len) == 0) {
        FILE *f = fopen("build/fdv_dec.wav", "wb");
        fwrite(wav, 1, len, f);
        fclose(f);
        printf("dec wav bytes=%d\n", len);
        free(wav);
    } else printf("no dec wav\n");
    return 0;
}
