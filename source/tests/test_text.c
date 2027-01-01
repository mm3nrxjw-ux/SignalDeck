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

int main(void) {
    sd_srand(777);
    int a = rtty_selftest();
    int b = cw_selftest();
    int c = psk31_selftest();
    printf("RTTY=%d CW=%d PSK31=%d\n", a, b, c);
    return (a == 0 && b == 0 && c == 0) ? 0 : 1;
}
