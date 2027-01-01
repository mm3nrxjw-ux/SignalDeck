#include "../src/app.h"
#include <ft8/constants.h>
#include <ft8/encode.h>
#include <ft8/decode.h>
#include <ft8/message.h>
#include <common/monitor.h>

int main(int argc, char **argv) {
    if (argc < 2) return 1;
    WavData w;
    if (wav_load_file(argv[1], &w) != 0) { printf("load fail\n"); return 1; }
    printf("wav sr=%d n=%d dur=%.3f\n", w.sample_rate, w.n_samples, (double)w.n_samples / w.sample_rate);
    for (int osr = 1; osr <= 2; osr++) {
        monitor_t mon;
        monitor_config_t cfg;
        memset(&cfg, 0, sizeof(cfg));
        cfg.f_min = 200; cfg.f_max = 3000; cfg.sample_rate = w.sample_rate;
        cfg.time_osr = osr; cfg.freq_osr = 2; cfg.protocol = FTX_PROTOCOL_FT4;
        monitor_init(&mon, &cfg);
        int pos = 0;
        while (pos + mon.block_size <= w.n_samples) {
            monitor_process(&mon, w.samples + pos);
            pos += mon.block_size;
        }
        printf("osr=%d blocks=%d max_blocks=%d num_bins=%d block_size=%d\n", osr, mon.wf.num_blocks, mon.wf.max_blocks, mon.wf.num_bins, mon.block_size);
        ftx_candidate_t cands[140];
        int nc = ftx_find_candidates(&mon.wf, 140, cands, 0);
        printf("candidates=%d\n", nc);
        for (int i = 0; i < nc && i < 8; i++) {
            printf("  cand %d score=%d time_off=%d freq_off=%d tsub=%d fsub=%d\n", i, cands[i].score, cands[i].time_offset, cands[i].freq_offset, cands[i].time_sub, cands[i].freq_sub);
        }
        for (int i = 0; i < nc && i < 40; i++) {
            ftx_message_t msg; ftx_decode_status_t st;
            bool ok = ftx_decode_candidate(&mon.wf, &cands[i], 30, &msg, &st);
            if (ok) {
                char text[FTX_MAX_MESSAGE_LENGTH]; ftx_message_offsets_t offs;
                ftx_message_decode(&msg, NULL, text, &offs);
                printf("  DECODED cand %d: %s\n", i, text);
                break;
            }
        }
        monitor_free(&mon);
    }
    wav_free(&w);
    return 0;
}
