# SignalDeck v1.3.0b — HF / VHF Digital Modes Suite (Demo Beta)

SignalDeck is a native Windows x64 desktop application for amateur-radio digital modes. It combines a C DSP engine with an embedded, offline web interface served on `127.0.0.1:8787`. No internet connection, cloud service or separate browser extension is required.

![SignalDeck FT8 interface](screenshots/ft8.png)

## Supported modes

| Mode | What is implemented |
| --- | --- |
| **FT8** | 15 s slots, 8-FSK / 6.25 baud, LDPC(174,91) via ft8_lib, callsign/grid/report/free-text messages, QSO state machine and optional auto-sequencer, ADIF logging, worked-before/DXCC lookup, band activity, decode tuning and re-decode, contest helpers/validator, loopback test, WAV decode |
| **FT4** | 7.5 s slots, 4-FSK, LDPC(174,91), same QSO automation, logging and tools as FT8 |
| **WSPR** | 2-minute slots (signal starts 2 s into even UTC minutes, 110.6 s duration), 4-FSK / 1.4648 Hz spacing, K=32 Fano decoding, dBm selection, loopback test, WAV decode |
| **RTTY** | ITA2 / 5-bit Baudot, 45.45 / 50 / 75 baud, 170 / 850 Hz shift, mark tone, reverse shift, live terminal, macros, loopback test, WAV decode |
| **CW / CE** | Morse keying 5–45 WPM, adjustable sidetone, adaptive-speed live decoding, keyboard terminal, macros, loopback test, WAV decode |
| **PSK31** | 31.25 baud differential BPSK, full ASCII varicode, cosine phase shaping, live terminal, macros, loopback test, WAV decode |
| **SSTV** | Martin M1, Martin M2, Scottie S1, Scottie S2, Robot 36. FM subcarrier encode/decode, VIS detection, live RX, image upload and transmit, test pattern, PNG save, loopback test, WAV decode |
| **AX.25 / APRS** | AX.25 v2.2 UI frames, HDLC bit-stuffing and FCS, Bell 202 1200 baud AFSK, digipeater paths, packet monitor, built-in KISS TCP TNC on port 8001 |
| **FreeDV** | Codec2/FreeDV digital voice: FreeDV 1600, 700D, 700C and 800XA. Loopback test speech, live microphone PTT path, sync/SNR display, RX level meters, decoded speech WAV download |

![Live RTTY transmission with waterfall](screenshots/rtty-live.png)

## Quick start

1. Extract the ZIP to a folder.
2. Run **`Install.bat`** for a per-user install (no administrator rights needed). It copies the app to `%LOCALAPPDATA%\Programs\SignalDeck`, creates Start Menu and Desktop shortcuts, and registers an uninstall entry in Windows Settings → Apps.
3. Launch **SignalDeck** from the shortcut. A small launcher window appears; SignalDeck opens its interface in a Microsoft Edge app window (or your default browser).
4. Keep the launcher window open while using the app. Use **Open Interface** to reopen the UI, or **Quit** to stop SignalDeck and its KISS TNC.

You can also run `SignalDeck.exe` directly from the extracted folder without installing. `Uninstall.bat` removes the installed copy, shortcuts and registry entry.

Transmission is **disarmed by default**. Click **ARM TX** in the top bar before transmitting; TX commands are refused while disarmed. See **Rig control, PTT and TX safety** below.

### Command-line options

```
SignalDeck.exe [--port N] [--no-browser] [--headless] [--version] [--help]
```

- `--port N` — HTTP port to try first (default 8787; the server tries N…N+9 and uses the first free port).
- `--no-browser` — start the launcher window without opening the UI.
- `--headless` — run without a launcher window or browser (for automation/testing).
- `--version` / `--help` — print version or usage.

The KISS TNC listens on `127.0.0.1:8001` (it tries 8001…8010 if busy; the actual port is shown in the AX.25 panel and footer).

## Rig control, PTT and TX safety

SignalDeck v1.1.0 adds CAT control, hardware PTT, transmit safety interlocks, band presets, split operation, power/SWR/ALC metering and a VOX setup guide.

![SignalDeck rig bar, CAT status and band presets](screenshots/rig-control.png)

### Enabling rigctld / Hamlib CAT

1. Install Hamlib and start `rigctld` for your radio, for example `rigctld -m 3073 -r COM4 -s 38400` (model number, serial port and baud rate depend on your radio).
2. Open **Settings** (gear icon) → **Rig control & PTT**.
3. Tick **Enable rigctld / Hamlib CAT control**, set the host (default `127.0.0.1`) and port (default `4532`), and click **Test connection**. A successful test reports the radio frequency and mode.
4. Click **Save settings**. The rig bar under the mode header shows the connection state, live RX frequency, rig mode, split badge, PTT badge and PWR/SWR/ALC meters. The footer shows `RIG CAT` when connected.

The CAT link is used for:

- **Frequency and mode sync** — changing the dial or mode sends `set_freq` and `set_mode` to the radio. AX.25 and SSTV use `FM 12000` on 50 MHz and above, otherwise `USB 2400`.
- **Split operation** — enable **Split RX/TX frequency** and set an offset in kHz. TX frequency is `RX + offset`; SignalDeck sends `set_split_freq`, `set_split_mode`, `set_split_vfo 1 TX` when split is on, or `set_split_vfo 0 VFOA` when off. The rig bar shows the split offset and the tooltip shows the TX frequency.
- **PTT** — when the PTT method is `rigctld / CAT PTT`, SignalDeck keys and unkeys the radio with `set_ptt 0/1`.
- **Meters** — PWR, SWR and ALC are polled with `get_level RFPOWER`, `get_level SWR` and `get_level ALC` (displayed as percentages or ratios in the rig bar). A warning is written to the current mode log and the status bar when SWR exceeds 3:1 while transmitting.

CAT control is optional. With rig control disabled, SignalDeck still runs in loopback or audio-only mode.

### PTT methods

Select the PTT method in **Settings**:

| Method | Use case |
| --- | --- |
| **None (audio only / manual PTT)** | VOX or a manual PTT switch; SignalDeck produces audio only |
| **rigctld / CAT PTT** | Radio keyed through Hamlib rigctld (requires CAT enabled and connected) |
| **Serial DTR** | DigiRig, SignaLink or similar interface keyed by the serial DTR line |
| **Serial RTS** | Interface keyed by the serial RTS line |
| **CM108 HID (GPIO3)** | CM108/CM119 USB audio dongles with HID GPIO PTT (best effort; see note below) |

For serial PTT, enter the COM port (for example `COM3`), set **PTT tail** in milliseconds (default 150 ms, how long PTT stays keyed after audio ends) and optionally **Invert DTR / RTS / HID output** for active-low interfaces.

**CM108 HID note:** the CM108 path enumerates HID devices matching common CM108/CM119 vendor/product IDs and writes a 5-byte HID output/feature report with GPIO3. It is implemented as best effort and has not been tested against physical CM108 hardware; serial DTR/RTS and rigctld PTT are the primary supported paths. If no matching device is found, the rig bar reports `CM108 HID device not found` and TX remains blocked.

### TX arming, watchdog and interlocks

![SignalDeck with TX armed](screenshots/rig-armed.png)

- **Arming** — **Require TX arming before transmitting** is on by default. The top-bar button reads **ARM TX** (amber), **TX ARMED** (green) or **TX TRIPPED** (red). While disarmed, every transmit command (FT8/FT4/WSPR, RTTY, CW, PSK31, AX.25, SSTV, FreeDV PTT, KISS frames and the VOX test tone) is rejected with `TX is not armed - click ARM TX first`.
- **Disarming** — clicking **TX ARMED** immediately stops the current transmission and clears the TX audio queue.
- **PTT path check** — TX is also blocked when the selected PTT path is unavailable (rigctld enabled but not connected, serial port cannot be opened, CM108 not found). The error is shown in the rig bar and returned to the UI.
- **TX watchdog** — default 180 s, configurable from 10 to 600 s in Settings. The timer counts actual transmission time only (queued pre-slot delay for FT8/FT4/WSPR is excluded, so a full 120 s WSPR slot is safe with the default). When exceeded, SignalDeck clears TX audio, drops PTT, sets **TX TRIPPED**, logs the reason and refuses further TX until you re-arm (click **TX TRIPPED** or **ARM TX**).
- **Input-loss interlock** — if a hardware audio input is selected and becomes unavailable for more than 1.5 s while transmitting, the same trip/re-arm behaviour applies.
- **SWR warning** — SWR above 3:1 during transmission logs a warning; it does not automatically trip TX.

### Band and mode presets

The **BAND PRESET** selector in the top bar lists common FT8, FT4, WSPR, RTTY, CW, PSK31, SSTV, AX.25/APRS and FreeDV frequencies per band. Choosing a preset switches the mode, sets the dial frequency and updates the CAT link. Choosing **Custom / manual** leaves the current settings alone; typing a frequency outside the recognised amateur bands shows **Out of band** in amber next to the dial.

### VOX setup guide

Click **VOX guide** in the rig bar to open a six-step checklist for using the radio's VOX with SignalDeck. **Play test tone** transmits a 1 kHz tone pulsed on/off for 3 seconds (0.35 s on, 0.15 s off) so you can set VOX gain and delay; it obeys the same arming and PTT-path checks as any other transmission.

![VOX setup guide](screenshots/vox-guide.png)

![Rig control and PTT settings](screenshots/rig-settings.png)

Settings are kept in memory for the current session; they reset to defaults (rig disabled, PTT method rigctld, arming required, 180 s watchdog, split off) on the next launch.

## Audio engine, DSP, recorder and spectrum

SignalDeck v1.2.0 replaces the fixed WinMM-only audio path with a WASAPI-first engine and adds calibration, filters, RX recording, dual watch, sound-card I/Q input and a controllable spectrum display.

![Live audio engine with waterfall controls, levels and dual-watch marker](screenshots/audio-live.png)

### Audio backends and device hot-plug

- **Auto — WASAPI shared** is the default: device names come from WASAPI endpoints and streams are opened at 48 kHz with automatic format conversion, then converted to the 16 kHz DSP rate.
- **WASAPI exclusive** attempts exclusive-mode 48 kHz 16-bit operation for lower latency and falls back to shared mode when the device rejects the format.
- **WinMM legacy** is retained as an explicit fallback and is selected automatically if WASAPI enumeration fails.
- **Device hot-plug:** SignalDeck re-enumerates capture and playback endpoints every second. When a USB codec is plugged in or removed, the device lists refresh without restarting the app; if the selected device disappears, the app switches to the system default and reports it in the status bar. `audio_dev_version` is exposed in `/api/state` and SSE status so the UI refreshes its lists automatically.
- **ASIO is not included in this build.** It requires the Steinberg ASIO SDK and a vendor ASIO driver; use WASAPI exclusive or WinMM instead.

### Levels, calibration, AGC and limiter

Click **Audio** in the rig bar to open **Audio Engine, DSP & Recorder** (or use the compact **RX** and **OUT** dBFS readouts in the rig bar).

![Audio engine, DSP and recorder modal](screenshots/audio-dsp.png)

![Audio modal — recorder, dual watch, IQ and audio backend](screenshots/audio-dsp-bottom.png)

- **dBFS meters:** RX input, TX modem and final output levels are shown with peak hold in the Audio modal; the rig bar shows RX and OUT dBFS. The waterfall header shows an **S-meter** in S-units and estimated dBm (HF S9 = -73 dBm, VHF/above 30 MHz S9 = -93 dBm, plus a configurable calibration offset).
- **Input/output gain:** adjustable from -24 to +36 dB input and -24 to +12 dB output.
- **Calibration wizard:** **Set input gain from live level** measures the current RX dBFS and adjusts input gain to reach the target (default -18 dBFS); **Play -18 dBFS / 1 kHz tone** transmits a 2-second reference tone through the TX path (TX must be armed); **Reset calibration** clears input/output gain and S-meter offset.
- **RX AGC:** optional block AGC with adjustable target (-40 to -3 dBFS) and maximum gain (0–48 dB); attack is fast, release slow.
- **TX limiter:** enabled by default at a -1 dBFS ceiling (adjustable -12 to 0 dBFS) to prevent output clipping; the ceiling is a hard limiter on the final output mix.

### Bandpass, notch and spectral noise reduction

- **Bandpass** — enable and set low/high cutoffs (50–3500 Hz / 100–7500 Hz). Implemented as cascaded 2nd-order high-pass and low-pass biquads.
- **Manual notch** — enable and set frequency and Q (0.5–80) to remove a heterodyne or carrier.
- **Spectral noise reduction** — 512-point sqrt-Hann overlap-add spectral gate with adjustable strength 0–1, intended for RTTY, CW and PSK31. Leave it off for FT8/FT4/WSPR weak-signal decoding.
- **Bandpass preset for mode** fills sensible cutoffs for the current mode (for example FT8 200–2700 Hz, CW 400–900 Hz, RTTY 1500–2500 Hz, PSK31 900–1100 Hz).
- Filters apply to the receiver path before the waterfall, S-meter, recorder and mode decoders. All settings are saved with **Apply & close** and are also available via the `audio_config` command.

### RX recorder and rolling buffer

- The **● REC** button in the rig bar toggles recording; the Audio modal has **Start recording**, **Stop**, **Capture last 30 s**, **Download WAV**, **Decode recording** and **Clear**.
- A rolling 30-second buffer of receiver audio is always maintained (post-filter). **Capture last 30 s** replaces the current recording with the rolling buffer.
- Recordings are kept in memory (up to 600 s) and can be downloaded as 16 kHz mono WAV from `/api/rec.wav`, or decoded with the current mode via `/api/rec/decode` (same options as **Decode WAV**; decoded entries appear in the mode log).

### Dual watch / second RX slice

- Enable **Monitor slice B**, set its audio offset (50–3500 Hz) and width (50–3000 Hz) and monitor gain.
- Slice B is mixed down from the selected audio offset, low-pass filtered to its width, re-inserted at 700 Hz into the output mix and shown as a **B** marker on the waterfall with its own dBFS level.
- FT8/FT4/WSPR already decode the whole 0–3000 Hz passband; dual watch is intended for monitoring a second CW/RTTY/PSK signal alongside the main slice.

### IQ / SDR input

- Enable **Stereo I/Q capture** to treat the selected capture device as left = I, right = Q (48 kHz stereo). Choose **USB** or **LSB** sideband and an IQ offset in Hz; SignalDeck mixes the complex signal down to audio and feeds the normal DSP/waterfall path.
- The waterfall acts as a small panadapter for the I/Q input; select **SPAN** up to 8 kHz and use zoom/pan to inspect signals.
- Sound-card SDRs and I/Q taps are supported. Network SDR sources such as SoapySDR and TCI are **not** implemented in this build.

### Spectrum controls

The waterfall header now provides:

- **SPAN** — 1, 2, 3, 4, 6 or 8 kHz (server-side FFT bin mapping over the selected span).
- **FFT** — 512, 1024, 2048 or 4096 points (adjustable resolution/latency).
- **AVG** — 1, 2, 4, 8 or 16 frames of exponential averaging.
- **MAP** — Heat, Inferno, Viridis, Green or Mono colour maps.
- **ZOOM** — 1×, 2×, 4× or 8×; drag horizontally on the waterfall to pan, use the mouse wheel to zoom, and double-click to reset the view.
- **PEAKS** — labels up to three strongest peaks in the visible span.
- **Pause** — freezes the waterfall display; **Resume** continues.
- **S-meter** — live S-units and estimated dBm in the header.

Spectrum settings are available in `/api/state` (`spectrum` object) and each SSE `spectrum` event includes `span_hz`, `fft_size` and `avg`; use the `spectrum_config` command to change them.

## Audio setup and safe testing

SignalDeck works with audio and, optionally, CAT/PTT. For on-air operation, connect your radio's audio interface (USB codec, SignaLink, DigiRig, etc.) and choose the appropriate PTT method above, or use the radio's VOX/manual PTT with **PTT method = None**.

The default audio input is **Loopback (internal demo)**. In loopback, anything SignalDeck transmits is fed straight back into its own receiver, so every mode can be verified without a radio or antenna. This is the safest way to explore the app and is what the **Loopback test** buttons use.

- **Audio input** — `Loopback (internal demo)`, `System default`, or a WinMM capture device.
- **Audio output** — `None (mute)`, `System default`, or a WinMM playback device.
- **Loopback noise** — adds Gaussian noise to the internal loopback path (0–40%). Useful for checking weak-signal behaviour.

To go on air: open **Settings** (gear icon) or use the sidebar selectors, choose your radio interface as input and output, configure rig/PTT if used, select the mode and band preset, click **ARM TX**, verify frequency/offset and transmit. Always check your licence privileges and band plan first.

## FT8 / FT4 QSO automation, logging and band activity

SignalDeck v1.3.0b is a **demo beta** build that adds a full FT8/FT4 QSO state machine, an optional safety-controlled auto-sequencer, worked-before lookup, offline DXCC/CQ/ITU lookup, contest helpers, decode tuning and ADIF export. Treat it as a preview for evaluation and testing; check behaviour against your own radio and use low power into a dummy load before on-air operation.

![FT8 QSO panel with worked-before badges, band activity and auto-sequencer review](screenshots/ft8-qso.png)

### QSO state machine and progress panel

- The **FT8 / FT4 QSO** panel shows the current stage, a six-step progress bar (**CQ → Grid → Report → R-Report → RR73 → 73**), the other station's call/grid/DXCC/CQ/ITU zones, distance and bearing from your grid, and the next proposed message.
- **Call CQ** queues `CQ [TEST|FD|RU] <mycall> <mygrid>` for the next slot. **Answer CQ** uses the selected decoded row (or the last selected decode), sets the TX offset to that station's DF and queues `<theircall> <mycall> <mygrid>` (or your contest exchange).
- The state machine follows the decoded messages addressed to your callsign:
  - CQ answer with grid → you send a signal report;
  - report received → you send an R-prefixed report;
  - R-report received → you send RR73;
  - RR73 received → you send 73 and log the QSO;
  - 73 received after your RR73 → the QSO is logged and the sequence stops.
- **Stop QSO** aborts the sequence and clears queued TX. Switching modes or using **Abort** also stops an active QSO.
- Completed contacts are written immediately to an ADIF file (`%LOCALAPPDATA%\SignalDeck\signaldeck_qso.adi`) with callsign, grid, signal reports, band, mode (FT8/FT4), frequency, UTC date/time on/off, station callsign, operator, my grid, country and CQ/ITU zones. **Download ADIF** serves the current file from `/api/adif`; the ADIF file is loaded at startup to seed worked-before data.
- The panel footer shows total logged QSOs and worked calls/grids/countries; the ADIF path is in the tooltip and `adif_path` in `/api/qso` and `/api/state`.

### Auto-sequencer and safety controls

- **Auto-sequencer** enables automatic slot-by-slot transmission of the next QSO message. It is **off by default** and still requires TX to be armed and the rig/PTT path to be ready (`app_tx_allowed`). If TX is not allowed, the sequencer waits and shows the reason in the panel and log instead of transmitting.
- **Review before TX** is **on by default**: the sequencer proposes the next message in the panel and fills the message box, but waits for **Approve & send** (or manual **Transmit**) before queuing it. Disable it for fully automatic operation.
- **Retry limit** (1–10, default 4) limits repeated transmissions of the same stage (CQ repeats and unanswered QSO steps). When reached, the sequencer stops, proposes the last message for manual approval, and reports `Retry limit reached`.
- **Stop on 73** stops the sequencer once the QSO is complete. The sequencer never starts another CQ automatically.
- The **Report** field sets your signal report (default -10 dB; range -24 to +24 dB). Contest mode and exchange are configured in the contest helpers section.
- The state is exposed in `/api/qso` and in the `qso` object of `/api/state` and SSE status events. Relevant commands: `qso_config`, `qso_call_cq`, `qso_answer_cq`, `qso_approve`, `qso_stop`.

### Worked-before, callsign highlighting and offline lookup

- Every decode row is looked up locally: callsigns get a **WORKED**, **NEW CALL**, **NEW DXCC** and/or **NEW GRID** badge; CQ rows are highlighted in gold, new-DXCC CQ rows in green, and worked stations get an amber left edge. The decoder confidence (`conf N%`) is shown next to each decode.
- Clicking a row selects it and prepares a reply; the QSO panel shows the selected station's DXCC entity, CQ zone, ITU zone and great-circle distance/bearing from your grid.
- **Offline lookup** uses a built-in DXCC prefix table (common entities, CQ/ITU zones) and Maidenhead grid locator math. Unknown prefixes are shown as `Unknown`; the table is a compact offline reference rather than the full ARRL DXCC list.
- Worked-before data comes from the local ADIF log (loaded on startup and updated as QSOs complete). There is no QRZ/HamQTH online lookup in this build.

### Decode tuning, confidence and re-decode

- **Decode tuning & re-decode** exposes **LDPC iterations** (5–60, default 25), **candidates** (20–300, default 140) and **minimum candidate score** (0–50, default 10). **Apply tuning** updates the live decoder; higher values can find weaker signals but take longer.
- **Re-decode last slot** re-runs the decoder on the stored last completed slot with the selected settings (the button is disabled until a slot has been captured). It logs the new decodes and a summary with the settings used.
- Each decode's confidence is derived from the LDPC error count and shown in the row/tooltip and the log `extra` field.

### Contest helpers, free text and validator

- **Contest mode** offers `None`, `CQ TEST`, `ARRL Field Day` and `ARRL RTTY Roundup`. **CQ template** generates `CQ TEST/FD/RU <mycall> <mygrid>`; **Exchange template** and **R-exchange template** generate exchange messages using the selected station, your callsign and the exchange field (for example `1A EMA` or `579 MA`).
- **Free-text 13** builds a 13-character free-text exchange helper (for example `R 1A EMA` or `R 579 MA`), which the bundled encoder can transmit as free text.
- **Validator** shows the message type, whether it can be encoded for FT8/FT4, and an explanation of every token (CQ/contest modifiers, callsign with DXCC/zone lookup, grid, report, R-prefix, RR73/RRR/73/TU, contest exchange tokens).
- **Encoder limitation:** the bundled ft8_lib encoder/decoder supports standard, non-standard, free-text and telemetry messages, plus CQ modifiers such as `CQ FD`/`CQ RU`/`CQ TEST`. Full multi-field ARRL Field Day / RTTY Roundup exchange message types (for example `W1AW MM3NR R 1A EMA`) are explained by the validator but are **not encodable or decodable** by this build; use the 13-character free-text helper for those exchanges on the air.

![FT8 contest helpers, validator and decode tuning](screenshots/ft8-tools.png)

### Band activity overview

- **WHO'S ON THE BAND** groups recent FT8/FT4 decodes by DXCC entity and grid, showing stations, best SNR and latest UTC time, plus a compact **slot history** line of the most recent slots and callsigns. It updates automatically as slots decode; `/api/band` returns the same JSON.

## Using the modes

### FT8 / FT4

- The waterfall covers **0–3000 Hz** and updates at 10 Hz. The dashed marker shows the current TX audio offset.
- Enter your callsign and grid in the TX card (they are shared with WSPR and Settings). The FT8/FT4 panel uses the same station fields for QSO automation and ADIF logging.
- Use **Call CQ** or select a decoded CQ row and click **Answer CQ** to start an automated QSO; see **FT8 / FT4 QSO automation, logging and band activity** above for the progress panel, auto-sequencer, review/approve, retry and contest controls.
- Choose a manual preset (**CQ**, **Reply**, **R+report**, **RR73**, **73**, **Free text**) or type a standard message, then click **Transmit**. The message is queued for the next UTC slot (15 s for FT8, 7.5 s for FT4).
- Decoded rows show UTC time, SNR (dB), DT (s), DF (Hz), confidence and worked-before badges; click a row to select the station and build a reply. The TX offset follows the selected station's DF when answering or replying.
- **Decode WAV** decodes a 16 kHz (or resampled) PCM WAV recording in the current mode. **Re-decode last slot** re-runs the live decoder on the stored last slot with the selected decode tuning.

### WSPR

- WSPR slots are 120 s, aligned to even UTC minutes; the 110.6 s signal begins 2 s into the slot.
- Set callsign, 4-character locator and power (0–60 dBm), then **Transmit WSPR**. The full slot is queued and the slot bar shows queued/transmitting state.
- Spots show UTC, SNR, DT, DF and the decoded callsign/grid/power.

### RTTY, CW / CE and PSK31

- Type in the composer and press Enter, or click a macro button (`{CALL}` and `{GRID}` are substituted from your station settings).
- The terminal shows INFO, RX and TX entries with UTC timestamps. Live RX decodes when the transmission ends and the line is flushed (CW after ~0.7 s idle, PSK31 after ~0.8 s silence, RTTY continuously).
- RTTY baud/shift/mark/reverse, CW WPM/tone and PSK31 tone are applied to transmissions, WAV decode and loopback tests.

### SSTV

- Choose a mode, then **Choose image…** to load a PNG/JPEG/BMP/GIF. The picture is fitted to the mode's dimensions and stored as RGB for transmission.
- **Transmit image** sends the selected image; **Test pattern** sends the built-in colour-bar card; **Save PNG** saves the currently displayed picture.
- Received images are decoded from live audio (or a WAV via **Decode WAV**) and appear in the viewer. The SSTV log records VIS/image events.
- Approximate durations: Martin M1 ~114 s, Martin M2 ~58 s, Scottie S1 ~109 s, Scottie S2 ~71 s, Robot 36 ~37 s.

![SSTV Martin M1 test card](screenshots/sstv.png)

### AX.25 / APRS

- Fill in source/destination callsigns and SSIDs, optional digipeater path (e.g. `WIDE1-1,WIDE2-1`) and information text, then **Send packet**.
- The packet monitor shows transmitted (`TX`) and received (`RX`) frames in `SRC>DST,digis:info` form.
- The built-in **KISS TNC** listens on `127.0.0.1:8001`. Configure APRSIS32, Xastir, YAAC or similar software as a KISS TCP TNC at that host/port. Incoming decoded AX.25 frames are forwarded to connected KISS clients; frames sent by a client are modulated and transmitted. KISS `RETURN` (`0xFF`) is supported. KISS client frames are also gated by TX arming and the watchdog.

### FreeDV

- Select **FreeDV 1600**, **700D**, **700C** or **800XA**.
- In loopback, click **Transmit test speech**: 5 s of speech from `samples/freedv_speech.wav` is encoded, fed through the modem loopback, decoded and played on the selected output. Sync/SNR and the RX/TX meters update live.
- With a microphone selected as input, toggle **PTT** to encode microphone audio. **Stop / TX off** ends PTT and clears the transmit queue.
- **Download last decoded WAV** saves the last decoded speech (16 kHz mono WAV) from `/api/rx_wav`.

![FreeDV voice console](screenshots/freedv.png)

## Waterfall and status

- The waterfall shows 192 FFT bins over 0–3000 Hz, refreshed every 100 ms, with a spectrum trace, frequency grid, TX/audio-tone markers and a rolling heat map.
- The header shows UTC time/date, dial frequency, band, band preset selector, TX arm button, TX/RX state and live server connection state.
- The rig bar under the mode header shows rig connection state, RX frequency, rig mode, split/PTT badges, PWR/SWR/ALC meters and the **VOX guide** button.
- The footer shows the selected input/output devices, server status message, rig summary (`RIG CAT` or `RIG Off`), KISS port and UTC date.
- Toasts report command errors, self-test results, queued transmissions and downloads.

## WAV decoding

**Decode WAV** is available in every mode except FreeDV. It accepts PCM WAV files (8/16/24/32-bit integer or float, mono/stereo; resampled to 16 kHz internally). Mode-specific options from the current UI (RTTY baud/shift/mark/reverse, CW WPM/tone, PSK31 tone) are sent with the upload. Decoded entries appear in the mode's log.

## Files and runtime locations

| Item | Location |
| --- | --- |
| Installed application | `%LOCALAPPDATA%\Programs\SignalDeck\` |
| Launcher / UI | `SignalDeck.exe`, local HTTP server on `http://127.0.0.1:8787/` |
| KISS TNC | `127.0.0.1:8001` (first free port from 8001) |
| Runtime log | `%TEMP%\SignalDeck.log` |
| QSO log (ADIF) | `%LOCALAPPDATA%\SignalDeck\signaldeck_qso.adi` (created/updated when a QSO is logged; path reported by `/api/qso`) |
| Test speech sample | `samples\freedv_speech.wav` next to `SignalDeck.exe` |
| Source snapshot | `source\` inside the package |

SignalDeck stores station/audio/rig settings in memory for the session and does not write configuration files. Completed FT8/FT4 QSOs are appended to the ADIF file above, and that file is read at startup to seed worked-before data. The audio device list comes from WASAPI and WinMM and includes VB-Audio Virtual Cable, Realtek, USB codecs and other installed devices.

## Verification performed

Built and tested on Windows 11 x64 (MinGW-w64 UCRT GCC 16.2.0):

- All nine modes passed their in-memory loopback self-tests, including FT8, FT4, WSPR, RTTY, CW, PSK31, SSTV (Martin M1/M2, Scottie S1/S2, Robot 36) and AX.25.
- FreeDV 1600, 700D, 700C and 800XA each passed the speech loopback self-test with sync and non-silent decoded speech.
- Live internal-loopback TX→RX was verified for FT8 (real slot timing), RTTY, CW, PSK31, AX.25, SSTV Robot 36 (uploaded image, 36.9 s) and FreeDV 1600 test speech (decoded WAV 158 KB).
- KISS TCP was verified with a test client: `RETURN` reply (`C0 FF C0`), client frame TX → AX.25 decode → KISS client RX, and RX/TX counters.
- **Rig control / PTT / safety (v1.1.0):** tested against a purpose-built mock rigctld server implementing the Hamlib TCP commands. Verified:
  - `rig_test` success (`Connected: 14.0740 MHz USB`) and failure on a closed port.
  - CAT connection, live polling of frequency/mode/PTT/PWR/SWR/ALC, and state reporting in `/api/state` and SSE status.
  - `set_freq`, `set_mode` (`USB 2400`, `FM 12000` for VHF SSTV), split commands (`set_split_freq`, `set_split_mode`, `set_split_vfo 1 TX`/`0 VFOA`) and TX frequency = RX + offset (e.g. 145.800 MHz + 2.5 kHz → 145.8025 MHz).
  - Arming gate rejection while disarmed (`TX is not armed - click ARM TX first`), acceptance after arming, immediate TX abort on disarm, and PTT assert/release (`set_ptt 1/0`) during RTTY transmission with PTT tail.
  - TX watchdog trip at a 10 s test limit (TX cleared, PTT dropped, `TX TRIPPED`, TX refused with `TX watchdog tripped - re-arm TX to continue`), and clearing/re-arming by arming again.
  - High-SWR warning (`High SWR 5.0:1 while transmitting`) logged while transmitting against a mock reporting SWR 5.0.
  - Serial PTT failure paths for `COM99`/`COM98` (`Cannot open COMxx`), reopening when the COM port changes, CM108 HID not-found path (`CM108 HID device not found`), and TX blocking when the PTT path is unavailable; `none` PTT clears hardware errors.
  - Optional arming (`require_arm=false`) allowing TX while disarmed; VOX test tone rejected when disarmed and keying PTT for ~3 s when armed, both via API and UI button.
- **UI (v1.1.0):** verified in headless Chrome at 1440×900: rig bar with live CAT state, split badge, PWR/SWR/ALC meters; ARM TX → TX ARMED state; band preset selection switching mode/frequency and CAT; settings modal rig/PTT/split/watchdog fields and save flow (verified offset, tail and watchdog changes reached the backend); VOX guide modal and test-tone toast; compact settings modal fits without clipping.
- `SignalDeck.exe` v1.1.0 was verified headless (`/api/state` reports `1.1.0`, `rig_test` succeeds, CAT connects and reports frequency/split) and the embedded UI was served from the GUI binary.
- **Audio engine, DSP, recorder and spectrum (v1.2.0):** tested on Windows 11 with the build machine's audio devices and loopback:
  - WASAPI shared opened output successfully (`backend_name` = WASAPI shared, `hw_out` true); WASAPI exclusive opened successfully; switching to WinMM legacy and back re-opened the output and incremented `audio_dev_version`; device lists enumerate 9 capture and 11 playback endpoints via WASAPI.
  - Device hot-plug logic re-enumerates every second and refreshes lists/selection; backend switching exercised the reopen/refresh path (physical USB plug/unplug was not available to test).
  - dBFS meters update from RX/TX/output; bandpass + notch + spectral NR all passed audio without zeroing the signal (RX -7.3 dBFS during loopback RTTY); AGC drove RX to -18.0 dBFS at a -18 dBFS target; the TX limiter held output peaks at -12 dBFS when set to -12 dBFS.
  - Input calibration computed -12.8 dB gain to bring -5.2 dBFS RX to -18 dBFS and the measured RX settled at -18.0 dBFS; the calibration tone was refused while disarmed and transmitted when armed; reset cleared calibration.
  - RX recorder started/stopped, captured a 13.7 s recording, downloaded a valid WAV (`/api/rec.wav`, HTTP 200), captured the rolling 30 s buffer, and decoded the recording with the RTTY decoder (`Decoded RTTY WAV`).
  - Dual watch produced a slice B level and marker; IQ mode opened a stereo WASAPI capture endpoint and demodulated without crashing; spectrum span/FFT/average changes were applied and confirmed in `/api/state`; zoom/pan/colour-map/peak/S-meter UI was verified in headless Chrome at 1440×900 with a live RTTY transmission.
  - `SignalDeck.exe` v1.2.0 was verified headless and the embedded UI was served from the GUI binary.
- **FT8/FT4 QSO automation, logging and band activity (v1.3.0b demo beta):** tested on Windows 11 with the mock rigctld server, internal audio loopback and simulated/loopback FT4/FT8 messages (no physical radio or on-air RF):
  - Callsign lookup and worked-before: lookup returned DXCC/CQ/ITU zones and grid distance/bearing; NEW CALL / NEW DXCC / NEW GRID / WORKED badges changed correctly after a QSO was logged; ADIF was reloaded at startup to seed worked-before.
  - Message validation: standard CQ/callsign/grid/report/R-report/RR73/73 messages, CQ modifiers (`CQ FD`, `CQ RU`, `CQ TEST`), free-text 13-character messages and unencodable multi-field contest exchanges were classified and tokenised correctly.
  - Manual FT4 QSO via internal loopback TX/RX and simulated station replies: CQ → answer with grid → report → R-report → RR73 → 73 completed the six-step progress panel and appended the QSO to `%LOCALAPPDATA%\SignalDeck\signaldeck_qso.adi`; ADIF export contained the expected callsign, grid, reports, band, mode, frequency and UTC times.
  - Auto-sequencer: with **Review before TX** enabled, the next message was proposed and waited for **Approve & send**; with review disabled, a full QSO sequence completed automatically using simulated decodes; the **Retry limit** stopped repeated unanswered transmissions and reported the limit; **Stop on 73** ended the sequence after the QSO was logged; TX-arming/PTT gating prevented auto TX when disallowed.
  - Decode tuning (`ftx_config`) applied LDPC/candidate/score settings; **Re-decode last slot** (`ftx_redecode`) re-ran the stored slot and returned decodes with settings; per-decode confidence was present in the decode rows.
  - Band activity (`/api/band`, UI **WHO'S ON THE BAND** and slot history) grouped recent decodes by DXCC/grid with best SNR and latest time and updated as slots decoded.
  - UI verified in headless Chrome at 1440×900: QSO progress panel, worked-before badges and confidence, selected-station lookup, pending-message **Approve & send**, auto controls, decode tuning/re-decode details, contest helpers/exchange/validator and **Free-text 13**, band activity and slot history, ADIF download, and footer `v1.3.0b`.
  - `SignalDeck.exe` v1.3.0b was verified headless (`/api/state` reports `1.3.0b` with `qso`/`ftx` objects, WASAPI shared output opened, `/api/qso`, `/api/band` and `/api/adif` served) and the embedded UI was served from the GUI binary.
  - Package `Install.bat /silent /nolaunch` and `Uninstall.bat /silent` were verified for the v1.3.0b tree (files, shortcuts and `DisplayVersion` 1.3.0b).
  - The auto-sequencer non-review and retry tests used simulated decode injection/loopback messages rather than real RF reception; contest exchanges beyond CQ modifiers/free-text are not encodable by the bundled ft8_lib (see the contest limitation above).

**Not verified on this machine:** on-air RF transmission, physical radio audio levels/squelch, a real Hamlib `rigctld` instance with physical radio hardware, serial DTR/RTS PTT on a real COM port, CM108 HID PTT on physical hardware, live microphone capture with a hardware input device, ASIO playback (not included in this build), network SDR sources (SoapySDR/TCI not implemented), true physical USB audio hot-plug, and QSO automation against a real remote station over RF. All rig/PTT tests used the mock rigctld server; serial/CM108 paths were tested only for graceful failure. IQ capture was opened against an installed virtual capture device rather than a hardware SDR. The offline DXCC prefix table is a compact common-entity reference, not the full ARRL DXCC list, and there is no online callsign lookup. Check these with your own interface and low power into a dummy load before on-air use.

## Building from source

The package includes the SignalDeck source snapshot in `source\`. To rebuild you also need the third-party trees used by the build:

- **ft8_lib** (MIT) — `ft8/`, `fft/`, `common/monitor.c`
- **cJSON 1.7.18** (MIT) — `cJSON.c`, `cJSON.h`
- **Codec2 1.2.0** (LGPL-2.1) — headers and static `libcodec2.a` built with CMake/MinGW
- **wspr-decoder** (GPL-3.0) — `fano.c`, `tab.c`, `mettab.c`, `wsprd_utils.c` (included under `source\third_party\wspr-decoder\`)

Place those under `third_party/` as laid out in `Makefile`, then from an MSYS2/MinGW-w64 UCRT shell:

```sh
mingw32-make console   # console test build: SignalDeck-console.exe
mingw32-make           # final Windows GUI build: SignalDeck.exe
```

`tools/embed.c` regenerates `src/web_assets.h` from `web/index.html`, `web/style.css` and `web/app.js`. `tools/cdp_shot.c`, `tests/mock_rigctld.c` and the other `tests/` files are development/verification helpers and are not required at runtime. The mock rigctld server can be built with `gcc -O2 -std=gnu11 -o tests/mock_rigctld.exe tests/mock_rigctld.c -lws2_32` and run as `tests/mock_rigctld.exe [port] [swr] [logfile]`.

The v1.3.0b source snapshot includes `src/qso.c` (QSO state machine, ADIF log, lookup/worked-before, band activity and message validation); the Makefile builds it into both `SignalDeck-console.exe` and `SignalDeck.exe`. The v1.2.0 audio engine links `-lole32 -lpropsys -luuid` for WASAPI and includes `src/recorder.c`. ASIO is not built; no Steinberg ASIO SDK is required or used.

## Troubleshooting

- **“Output device open failed” / no sound** — choose another output device in Settings, or set output to `System default`. In the Audio modal, try switching the backend between **Auto — WASAPI shared** and **WinMM legacy**. The app continues running in loopback even if hardware audio cannot be opened.
- **WASAPI exclusive fails or sounds wrong** — exclusive mode falls back to shared mode automatically when the device rejects 48 kHz 16-bit; choose Auto — WASAPI shared or WinMM legacy if the device remains unstable.
- **USB audio device plugged in but not listed** — wait a second for the hot-plug refresh; the device list updates automatically and a toast reports the refresh. If the selected device disappears, SignalDeck falls back to the system default.
- **AGC pumps or lifts noise** — turn RX AGC off for weak-signal FT8/FT4/WSPR work; use input gain calibration and leave AGC for voice/keyboard modes. Spectral NR can distort weak signals; leave it off unless using RTTY/CW/PSK31.
- **Recorder decode finds nothing** — select the mode that matches the recorded signal before clicking **Decode recording**; FT8/FT4/WSPR recordings need at least one complete slot (15 s / 7.5 s / 120 s).
- **IQ input has no signal or sounds wrong** — IQ mode needs a stereo capture device with left = I and right = Q at 48 kHz; a normal mono microphone or audio interface will not produce a useful I/Q stream. Check sideband (USB/LSB) and IQ offset. Network SDR protocols (SoapySDR/TCI) are not supported.
- **Waterfall appears empty after zoom/pan** — double-click the waterfall to reset zoom and pan; check the selected SPAN covers the signal frequency and that the display is not paused.
- **TX is not armed** — click **ARM TX** in the top bar. If the button shows **TX TRIPPED**, click it again to clear the watchdog trip and re-arm.
- **TX blocked with “PTT device not ready”** — the selected PTT path is unavailable. Check the rigctld connection, COM port, or CM108 device; the rig bar shows the detailed error. Switch PTT method to `None` to use VOX/manual PTT.
- **Rig bar says rigctld unreachable** — confirm `rigctld` is running, the host/port match Settings, and Windows Firewall allows the local TCP connection. Click **Test connection** to check.
- **CAT changes frequency but not mode (or vice versa)** — ensure the radio accepts Hamlib `set_mode` for the selected mode/passband; AX.25/SSTV at VHF request `FM 12000`.
- **Watchdog trips during long SSTV or RTTY transmissions** — raise the TX watchdog in Settings (up to 600 s) for long SSTV images, or re-arm after a trip. A full WSPR slot is safe at the default 180 s.
- **High SWR warning** — check antenna/ATU tuning; the warning is logged while transmitting but does not automatically stop TX.
- **Nothing decodes on a real radio** — confirm the radio/interface is selected as input, the mode's tone/offset matches the signal, audio levels are not clipping, and the correct sideband (USB for most modes; FM/1200 AFSK for VHF APRS) is used.
- **Loopback test passes but live RX seems slow** — CW/PSK31/SSTV need a short period of silence after the signal before the decoder flushes the decoded result.
- **Port already in use** — SignalDeck automatically tries the next 9 ports; check the footer or `%TEMP%\SignalDeck.log` for the actual HTTP/KISS ports.
- **SSTV image looks stretched or letterboxed** — uploaded images are fitted with aspect ratio preserved and black padding to the selected mode's exact dimensions.
- **FreeDV test speech fails** — ensure `samples\freedv_speech.wav` is next to `SignalDeck.exe`; the app also checks `freedv_speech.wav` in the current folder.
- **FT8/FT4 auto-sequencer does not transmit** — check that TX is armed, the rig/PTT path is ready and the QSO panel shows the reason if blocked. With **Review before TX** enabled, the sequencer waits for **Approve & send**; disable review only when you are ready for fully automatic TX. Press **Stop QSO** to abort a sequence.
- **Auto-sequencer stops with “Retry limit reached”** — the other station did not answer the same stage within the configured retry count. Increase **Retries** if conditions are marginal, or click **Answer CQ**/send manually to continue.
- **QSO was not logged to ADIF** — a contact is logged when the 73/RR73 completion rule is met (or after the final 73 following your RR73). Check the QSO panel's logged count and `%LOCALAPPDATA%\SignalDeck\signaldeck_qso.adi`; the path is shown in `/api/qso`. The log is not overwritten between sessions.
- **Contest exchange cannot be encoded** — the bundled ft8_lib supports CQ modifiers (`CQ TEST`/`FD`/`RU`) and standard/non-standard/free-text messages, but not full multi-field ARRL Field Day/RTTY Roundup exchange message types. The validator explains the exchange tokens and flags them as unencodable; use **Free-text 13** for a 13-character exchange such as `R 1A EMA`.
- **Worked-before badges look wrong** — they are seeded from the local ADIF file at startup and the compact offline DXCC prefix table. Check the ADIF file for old test contacts and restart after editing it; online QRZ/HamQTH lookup is not implemented.
- **Decode tuning made decoding slow or worse** — return LDPC iterations/candidates/min score to 25/140/10 and click **Apply tuning**, then use **Re-decode last slot** to compare; higher iteration/candidate values trade speed for weak-signal sensitivity.
- **Windows SmartScreen** — this is an unsigned locally built binary; use “More info → Run anyway” if you trust the source.

## Licence

SignalDeck is distributed under the **GNU General Public License v3.0** because it links the GPLv3 wspr-decoder components. Third-party components and their licences are listed in `THIRD_PARTY_NOTICES.md`; full licence texts are in `licenses/`. This program comes with no warranty, including no warranty of fitness for on-air use.
