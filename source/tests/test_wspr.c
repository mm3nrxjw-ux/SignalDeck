#include "../src/app.h"

App g_app;

void app_broadcast_log(ModeId mode, const LogEntry *e) {
    (void)mode;
    printf("[LOG kind=%d snr=%.1f dt=%.2f df=%.0f extra=%s] %s\n", e->kind, e->snr, e->dt, e->df, e->extra, e->text);
}
void app_log_add(ModeId mode, LogKind kind, const char *text, float snr, float dt, float df, const char *extra) {
    (void)mode; (void)extra;
    printf("[%d] %s (snr=%.1f dt=%.2f df=%.0f)\n", kind, text, snr, dt, df);
}

int main(void) {
    sd_srand(4242);
    strcpy(g_app.callsign, "MM3NR");
    strcpy(g_app.grid, "IO86");
    printf("WSPR self-test...\n");
    int rc = wspr_selftest();
    printf("WSPR rc=%d\n", rc);
    return rc == 0 ? 0 : 1;
}
