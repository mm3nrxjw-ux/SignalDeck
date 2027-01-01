.DEFAULT_GOAL := all
CC = gcc
CFLAGS = -O2 -std=gnu11 -include src/compat.h -DHAVE_STPCPY -D_WIN32_WINNT=0x0A00 \
         -I src -I third_party/cJSON -I third_party/ft8_lib \
         -I third_party/wspr-decoder -I third_party/codec2/src -I third_party/codec2-build
LDFLAGS = -L third_party/codec2-build/src
LIBS = -lcodec2 -lws2_32 -lwinmm -lshell32 -luser32 -lgdi32 -lhid -lsetupapi -lole32 -lpropsys -luuid -lm

APP_SRC = src/main.c src/app.c src/util.c src/audio.c src/recorder.c src/rig.c \
          src/mode_ftx.c src/mode_wspr.c src/mode_rtty.c src/mode_cw.c \
          src/mode_psk31.c src/mode_sstv.c src/mode_ax25.c src/mode_freedv.c \
          src/qso.c src/server.c

FTX_SRC = $(wildcard third_party/ft8_lib/ft8/*.c) \
          third_party/ft8_lib/fft/kiss_fft.c \
          third_party/ft8_lib/fft/kiss_fftr.c \
          third_party/ft8_lib/common/monitor.c

WSPR_SRC = third_party/wspr-decoder/tab.c \
           third_party/wspr-decoder/mettab.c \
           third_party/wspr-decoder/wsprd_utils.c

WSPR_FANO_OBJ = build/wspr_fano.o
build/wspr_fano.o: third_party/wspr-decoder/fano.c
	mkdir -p build
	$(CC) $(CFLAGS) -Dencode=wspr_fano_encode -c -o $@ $<

CJSON_SRC = third_party/cJSON/cJSON.c

all: web_assets SignalDeck.exe

web_assets: tools/embed.c web/index.html web/style.css web/app.js
	gcc -O2 -std=gnu11 -o tools/embed.exe tools/embed.c
	./tools/embed.exe src/web_assets.h

SignalDeck.exe: web_assets $(WSPR_FANO_OBJ) $(APP_SRC) $(FTX_SRC) $(WSPR_SRC) $(CJSON_SRC) third_party/codec2-build/src/libcodec2.a
	$(CC) $(CFLAGS) -mwindows -o SignalDeck.exe $(APP_SRC) $(FTX_SRC) $(WSPR_SRC) $(WSPR_FANO_OBJ) $(CJSON_SRC) $(LDFLAGS) $(LIBS) -static

console: web_assets $(WSPR_FANO_OBJ) $(APP_SRC) $(FTX_SRC) $(WSPR_SRC) $(CJSON_SRC) third_party/codec2-build/src/libcodec2.a
	$(CC) $(CFLAGS) -mconsole -o SignalDeck-console.exe $(APP_SRC) $(FTX_SRC) $(WSPR_SRC) $(WSPR_FANO_OBJ) $(CJSON_SRC) $(LDFLAGS) $(LIBS)

clean:
	rm -f tools/embed.exe SignalDeck.exe SignalDeck-console.exe src/web_assets.h

.PHONY: all web_assets console clean
