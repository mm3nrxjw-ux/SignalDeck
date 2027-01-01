#include <winsock2.h>
#include <ws2tcpip.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>

#pragma comment(lib, "ws2_32.lib")

static int put_addr(uint8_t *p, const char *call, int ssid, int last) {
    char buf[6];
    memset(buf, ' ', 6);
    int n = (int)strlen(call);
    if (n > 6) n = 6;
    memcpy(buf, call, (size_t)n);
    for (int i = 0; i < 6; i++) p[i] = (uint8_t)((unsigned char)buf[i] << 1);
    p[6] = (uint8_t)(0x60 | ((ssid & 0x0F) << 1) | (last ? 1 : 0));
    return 7;
}

static int kiss_wrap(const uint8_t *frame, int len, uint8_t *out) {
    int p = 0;
    out[p++] = 0xC0;
    out[p++] = 0x00;
    for (int i = 0; i < len; i++) {
        if (frame[i] == 0xC0) { out[p++] = 0xDB; out[p++] = 0xDC; }
        else if (frame[i] == 0xDB) { out[p++] = 0xDB; out[p++] = 0xDD; }
        else out[p++] = frame[i];
    }
    out[p++] = 0xC0;
    return p;
}

int main(void) {
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) { printf("WSAStartup failed\n"); return 1; }
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) { printf("socket failed\n"); return 1; }
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons(8001);
    a.sin_addr.s_addr = inet_addr("127.0.0.1");
    if (connect(s, (struct sockaddr *)&a, sizeof(a)) != 0) { printf("connect failed\n"); return 1; }
    DWORD tv = 5000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&tv, sizeof(tv));
    uint8_t ret[3] = {0xC0, 0xFF, 0xC0};
    send(s, (const char *)ret, 3, 0);
    uint8_t buf[1024];
    int n = recv(s, (char *)buf, sizeof(buf), 0);
    printf("KISS return reply: %d bytes", n);
    for (int i = 0; i < n; i++) printf(" %02X", buf[i]);
    printf("\n");

    uint8_t frame[512];
    int flen = 0;
    flen += put_addr(frame + flen, "APRS", 0, 0);
    flen += put_addr(frame + flen, "MM3NR", 9, 1);
    frame[flen++] = 0x03;
    frame[flen++] = 0xF0;
    const char *info = ">SignalDeck KISS loopback test";
    int ilen = (int)strlen(info);
    memcpy(frame + flen, info, (size_t)ilen);
    flen += ilen;
    uint8_t kiss[1100];
    int klen = kiss_wrap(frame, flen, kiss);
    send(s, (const char *)kiss, klen, 0);
    printf("Sent KISS frame (%d AX.25 bytes)\n", flen);

    int got = 0;
    for (int tries = 0; tries < 6; tries++) {
        int r = recv(s, (char *)buf, sizeof(buf), 0);
        if (r <= 0) break;
        got += r;
        buf[r] = 0;
        printf("KISS RX %d bytes:", r);
        for (int i = 0; i < r && i < 24; i++) printf(" %02X", buf[i]);
        printf(" | ");
        for (int i = 0; i < r; i++) {
            unsigned char c = buf[i];
            if (c >= 32 && c < 127) putchar(c); else putchar('.');
        }
        printf("\n");
        if (strstr((char *)buf, "KISS loopback test")) break;
    }
    printf("Total KISS RX bytes: %d\n", got);
    closesocket(s);
    WSACleanup();
    return got > 0 ? 0 : 1;
}
