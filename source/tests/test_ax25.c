#include "../src/app.h"

App g_app;

void app_broadcast_log(ModeId mode, const LogEntry *e) {
    (void)mode;
    printf("[LOG kind=%d extra=%s] %s\n", e->kind, e->extra, e->text);
}
void app_log_add(ModeId mode, LogKind kind, const char *text, float snr, float dt, float df, const char *extra) {
    (void)mode; (void)extra; (void)snr; (void)dt; (void)df;
    printf("[%d] %s\n", kind, text);
}
void app_set_mode(ModeId m) { g_app.mode = m; }
void app_tx_enqueue(const float *samples, int n) { (void)samples; (void)n; }

int main(void) {
    sd_srand(2027);
    strcpy(g_app.callsign, "MM3NR");
    printf("AX.25 self-test...\n");
    int rc = ax25_selftest();
    printf("AX25 rc=%d\n", rc);
    return rc == 0 ? 0 : 1;
}
