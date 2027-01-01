#include "../src/app.h"

int main(void) {
    WavData a, b;
    if (wav_load_file("build/fdv_orig.wav", &a) != 0) { printf("no orig\n"); return 1; }
    if (wav_load_file("build/fdv_dec.wav", &b) != 0) { printf("no dec\n"); return 1; }
    printf("orig sr=%d n=%d, dec sr=%d n=%d\n", a.sample_rate, a.n_samples, b.sample_rate, b.n_samples);
    int block = 1600; /* 0.1s */
    int na = a.n_samples / block, nb = b.n_samples / block;
    double ea[2000], eb[2000];
    for (int i = 0; i < na && i < 2000; i++) {
        double s = 0; for (int k = 0; k < block; k++) { double x = a.samples[i*block+k]; s += x*x; } ea[i] = sqrt(s/block);
    }
    for (int i = 0; i < nb && i < 2000; i++) {
        double s = 0; for (int k = 0; k < block; k++) { double x = b.samples[i*block+k]; s += x*x; } eb[i] = sqrt(s/block);
    }
    printf("orig RMS: "); for (int i = 0; i < 50 && i < na; i++) printf("%.2f ", ea[i]); printf("\n");
    printf("dec  RMS: "); for (int i = 0; i < 50 && i < nb; i++) printf("%.2f ", eb[i]); printf("\n");
    double best = -1; int bestlag = 0;
    for (int lag = 0; lag < 30 && lag < nb; lag++) {
        double dot=0, xa=0, xb=0; int n = na < nb-lag ? na : nb-lag;
        if (n > 30) n = 30;
        for (int i = 0; i < n; i++) { dot += ea[i]*eb[i+lag]; xa += ea[i]*ea[i]; xb += eb[i+lag]*eb[i+lag]; }
        if (xa>0 && xb>0) { double c = dot/sqrt(xa*xb); if (c > best) { best=c; bestlag=lag; } }
    }
    printf("best envelope lag=%d blocks (%.1fs), corr=%.3f\n", bestlag, bestlag*0.1, best);
    int lag = bestlag * block;
    double dot=0, xa=0, xb=0; int n = 24000;
    int start = 8000;
    if (lag < 0) lag = 0;
    for (int i = 0; i < n && start+i < a.n_samples && lag+i < b.n_samples; i++) {
        double x = a.samples[start+i], y = b.samples[lag+i];
        dot += x*y; xa += x*x; xb += y*y;
    }
    printf("waveform corr at lag %d: %.3f\n", lag, (xa>0&&xb>0)?dot/sqrt(xa*xb):0);
    double dotn=0;
    for (int i = 0; i < n && start+i < a.n_samples && lag+i < b.n_samples; i++) {
        dotn += a.samples[start+i]*b.samples[lag+i];
    }
    printf("dot=%.1f xa=%.1f xb=%.1f\n", dot, xa, xb);
    wav_free(&a); wav_free(&b);
    return 0;
}
