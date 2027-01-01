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
void app_set_sstv_image(const uint8_t *rgb, int w, int h, const char *mode_name, float progress) {
    (void)rgb; (void)progress;
    printf("[IMAGE %dx%d %s]\n", w, h, mode_name ? mode_name : "");
}

int main(void) {
    sd_srand(999);
    const char *modes[] = {"martin_m1", "martin_m2", "scottie_s1", "scottie_s2", "robot_36"};
    int fail = 0;
    for (int i = 0; i < 5; i++) {
        printf("=== %s ===\n", modes[i]);
        int rc = sstv_selftest(modes[i]);
        printf("rc=%d\n", rc);
        if (rc != 0) fail++;
    }
    printf("SSTV failures=%d\n", fail);
    return fail ? 1 : 0;
}
