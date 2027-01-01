#include "../src/app.h"

App g_app;

void app_broadcast_log(ModeId mode, const LogEntry *e) {
    (void)mode;
    printf("[LOG kind=%d snr=%.1f dt=%.2f df=%.0f] %s\n", e->kind, e->snr, e->dt, e->df, e->text);
}
void app_log_add(ModeId mode, LogKind kind, const char *text, float snr, float dt, float df, const char *extra) {
    (void)mode; (void)extra;
    printf("[%d] %s\n", kind, text);
    (void)snr; (void)dt; (void)df;
}

int main(void) {
    sd_srand(1234);
    g_app.callsign[0] = 0; g_app.grid[0] = 0;
    strcpy(g_app.callsign, "MM3NR");
    strcpy(g_app.grid, "IO86");
    printf("FT8 self-test...\n");
    int rc1 = ftx_selftest(false);
    printf("FT8 rc=%d\n", rc1);
    printf("FT4 self-test...\n");
    int rc2 = ftx_selftest(true);
    printf("FT4 rc=%d\n", rc2);
    return (rc1 == 0 && rc2 == 0) ? 0 : 1;
}
