#include "app.h"
#include <stdarg.h>
#include <shellapi.h>

#define ID_OPEN 101
#define ID_QUIT 102

static HFONT g_font = NULL;
static HFONT g_title_font = NULL;
static int g_ui_port = 8787;
static int g_kiss_port_show = 8001;

static void log_line(const char *fmt, ...) {
    char path[MAX_PATH];
    char tmp[MAX_PATH];
    GetTempPathA(MAX_PATH, tmp);
    snprintf(path, sizeof(path), "%sSignalDeck.log", tmp);
    FILE *f = fopen(path, "a");
    if (!f) return;
    SYSTEMTIME st;
    GetLocalTime(&st);
    fprintf(f, "%04d-%02d-%02d %02d:%02d:%02d ", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fprintf(f, "\n");
    fclose(f);
}

static void open_ui(int port) {
    char url[128];
    snprintf(url, sizeof(url), "http://127.0.0.1:%d/", port);
    const char *edges[] = {
        "C:\\Program Files (x86)\\Microsoft\\Edge\\Application\\msedge.exe",
        "C:\\Program Files\\Microsoft\\Edge\\Application\\msedge.exe"
    };
    for (int i = 0; i < 2; i++) {
        if (GetFileAttributesA(edges[i]) != INVALID_FILE_ATTRIBUTES) {
            char args[512];
            snprintf(args, sizeof(args), "--app=%s --window-size=1440,920", url);
            ShellExecuteA(NULL, "open", edges[i], args, NULL, SW_SHOWNORMAL);
            return;
        }
    }
    ShellExecuteA(NULL, "open", url, NULL, NULL, SW_SHOWNORMAL);
}

static LRESULT CALLBACK launcher_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    switch (msg) {
        case WM_CREATE: {
            g_font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
            g_title_font = CreateFontA(20, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                       CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, "Segoe UI");
            HWND t = CreateWindowExA(0, "STATIC", "SignalDeck  " SD_VERSION, WS_CHILD | WS_VISIBLE,
                                     24, 18, 400, 30, hwnd, NULL, NULL, NULL);
            SendMessageA(t, WM_SETFONT, (WPARAM)g_title_font, TRUE);
            char line1[128], line2[128];
            snprintf(line1, sizeof(line1), "Interface:  http://127.0.0.1:%d", g_ui_port);
            snprintf(line2, sizeof(line2), "KISS TNC:  127.0.0.1:%d", g_kiss_port_show);
            HWND s1 = CreateWindowExA(0, "STATIC", line1, WS_CHILD | WS_VISIBLE, 26, 58, 400, 20, hwnd, NULL, NULL, NULL);
            HWND s2 = CreateWindowExA(0, "STATIC", line2, WS_CHILD | WS_VISIBLE, 26, 80, 400, 20, hwnd, NULL, NULL, NULL);
            HWND s3 = CreateWindowExA(0, "STATIC", "HF / VHF digital modes suite: FT8, FT4, WSPR, RTTY, CW, PSK31, SSTV, AX.25/APRS and FreeDV.",
                                      WS_CHILD | WS_VISIBLE, 26, 108, 420, 20, hwnd, NULL, NULL, NULL);
            HWND b1 = CreateWindowExA(0, "BUTTON", "Open Interface", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                                      26, 142, 150, 30, hwnd, (HMENU)ID_OPEN, NULL, NULL);
            HWND b2 = CreateWindowExA(0, "BUTTON", "Quit", WS_CHILD | WS_VISIBLE,
                                      188, 142, 100, 30, hwnd, (HMENU)ID_QUIT, NULL, NULL);
            SendMessageA(s1, WM_SETFONT, (WPARAM)g_font, TRUE);
            SendMessageA(s2, WM_SETFONT, (WPARAM)g_font, TRUE);
            SendMessageA(s3, WM_SETFONT, (WPARAM)g_font, TRUE);
            SendMessageA(b1, WM_SETFONT, (WPARAM)g_font, TRUE);
            SendMessageA(b2, WM_SETFONT, (WPARAM)g_font, TRUE);
            return 0;
        }
        case WM_COMMAND:
            if (LOWORD(wparam) == ID_OPEN) open_ui(g_ui_port);
            else if (LOWORD(wparam) == ID_QUIT) {
                g_app.quit_requested = 1;
                PostQuitMessage(0);
            }
            return 0;
        case WM_CLOSE:
            g_app.quit_requested = 1;
            PostQuitMessage(0);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProcA(hwnd, msg, wparam, lparam);
    }
}

static HWND create_launcher(void) {
    WNDCLASSEXA wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = launcher_proc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = "SignalDeckLauncher";
    RegisterClassExA(&wc);
    RECT r = {0, 0, 470, 192};
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    AdjustWindowRect(&r, style, FALSE);
    HWND hwnd = CreateWindowExA(0, wc.lpszClassName, "SignalDeck", style,
                                CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top,
                                NULL, NULL, wc.hInstance, NULL);
    if (hwnd) {
        ShowWindow(hwnd, SW_SHOW);
        UpdateWindow(hwnd);
    }
    return hwnd;
}

static BOOL WINAPI console_ctrl_handler(DWORD type) {
    (void)type;
    g_app.quit_requested = 1;
    return TRUE;
}

int main(int argc, char **argv) {
    int port = 8787;
    bool headless = false;
    bool open_browser = true;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) port = atoi(argv[++i]);
        else if (strcmp(argv[i], "--headless") == 0) { headless = true; open_browser = false; }
        else if (strcmp(argv[i], "--no-browser") == 0) open_browser = false;
        else if (strcmp(argv[i], "--version") == 0) {
            printf("%s %s\n", SD_NAME, SD_VERSION);
            return 0;
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            printf("%s %s - HF/VHF digital modes suite\n", SD_NAME, SD_VERSION);
            printf("Usage: SignalDeck [--port N] [--no-browser] [--headless] [--version]\n");
            return 0;
        }
    }
    SetConsoleCtrlHandler(console_ctrl_handler, TRUE);
    app_init_state();
    audio_init();
    rig_init();
    audio_start();
    if (kiss_start(8001) != 0) log_line("KISS TNC failed to start");
    if (server_start(port) != 0) {
        log_line("Failed to bind HTTP port %d", port);
        if (!headless) MessageBoxA(NULL, "SignalDeck could not start its local web server.", "SignalDeck", MB_ICONERROR);
        audio_stop();
        kiss_stop();
        rig_stop();
        return 1;
    }
    g_ui_port = server_port();
    g_kiss_port_show = kiss_port();
    g_app.port = g_ui_port;
    log_line("SignalDeck %s started: http=%d kiss=%d headless=%d", SD_VERSION, g_ui_port, g_kiss_port_show, headless ? 1 : 0);
    app_set_status("Ready - %s", mode_label(g_app.mode));
    HWND hwnd = NULL;
    if (!headless) {
        hwnd = create_launcher();
        if (open_browser) open_ui(g_ui_port);
    }
    if (headless || !hwnd) {
        while (!g_app.quit_requested) Sleep(50);
    } else {
        MSG msg;
        while (!g_app.quit_requested) {
            while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
                if (msg.message == WM_QUIT) { g_app.quit_requested = 1; break; }
                TranslateMessage(&msg);
                DispatchMessageA(&msg);
            }
            Sleep(10);
        }
    }
    Sleep(150);
    audio_stop();
    kiss_stop();
    rig_stop();
    server_stop();
    log_line("SignalDeck stopped");
    return 0;
}
