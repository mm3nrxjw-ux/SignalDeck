#include "../src/app.h"

App g_app;

void app_broadcast_log(ModeId mode, const LogEntry *e) {
    (void)mode;
    printf("[LOG kind=%d] %s\n", e->kind, e->text);
}
void app_log_add(ModeId mode, LogKind kind, const char *text, float snr, float dt, float df, const char *extra) {
    (void)mode; (void)extra; (void)snr; (void)dt; (void)df;
    printf("[%d] %s\n", kind, text);
}
void app_tx_enqueue(const float *samples, int n) { (void)samples; (void)n; }
void app_play_enqueue(const float *samples, int n) { (void)samples; (void)n; }

int main(void) {
    sd_srand(31415);
    InitializeCriticalSection(&g_app.lock);
    int modes[] = {0, 7, 6};
    const char *names[] = {"1600", "700D", "700C"};
    int fail = 0;
    for (int i = 0; i < 3; i++) {
        printf("=== FreeDV %s ===\n", names[i]);
        int rc = freedv_selftest(modes[i]);
        printf("rc=%d\n", rc);
        if (rc != 0) fail++;
    }
    printf("FreeDV failures=%d\n", fail);
    return fail ? 1 : 0;
}
