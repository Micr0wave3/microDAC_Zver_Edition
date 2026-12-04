// RNNoise, upstream v0.1.1 against the DAC's port (firmware/app_usb_aud_magsafe_dac/src/extensions/
// rnnoise): run_tests.sh builds this twice, once with each, and the outputs must match bit for bit.
// Input: 20 s of a voice-like signal (a pitched buzz in syllables, moving formant-ish) in room noise.
#include <stdio.h>
#include <math.h>
#include "rnnoise.h"

static double ur(unsigned *s) { *s = *s * 1103515245u + 12345u; return ((*s >> 8) & 0xFFFFFF) / 16777216.0 - 0.5; }

int main(int argc, char **argv)
{
    static double mem[4096];                    /* DenoiseState, the size only denoise.c knows */
    DenoiseState *st = (DenoiseState *) mem;
    float x[480], y[480];
    unsigned seed = 1;
    double lp = 0, vsum = 0;
    FILE *f = (argc > 1) ? fopen(argv[1], "wb") : 0;
    if (rnnoise_get_size() > (int) sizeof mem || rnnoise_init(st, NULL) != 0 || !f)
        return 2;
    for (int fr = 0; fr < 2000; fr++)
    {
        for (int i = 0; i < 480; i++)
        {
            double t = (fr * 480 + i) / 48000.0, v = 0;
            double env = (fmod(t, 0.45) < 0.28) ? sin(M_PI * fmod(t, 0.45) / 0.28) : 0.0;
            double f0 = 120 + 30 * sin(2 * M_PI * 0.7 * t);
            for (int h = 1; h <= 12; h++)
                v += sin(2 * M_PI * f0 * h * t) / h * (1.0 + sin(2 * M_PI * (0.3 + 0.1 * h) * t));
            lp += 0.05 * (ur(&seed) - lp);
            x[i] = (float)((0.15 * env * v + 0.6 * lp) * 32768.0 * ((t > 10) ? 0.3 : 1.0));
        }
        vsum += rnnoise_process_frame(st, y, x);
        fwrite(y, sizeof y, 1, f);
    }
    fclose(f);
    printf("%.6f\n", vsum);
    return 0;
}
