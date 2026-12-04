// Host tests for firmware 3.5's DSD-to-PCM converter (dsd2pcm.c) on its own. The pipeline test
// (DoP through the hub, the EQ cores and the DAC policy) is in test_main.c's test_audio().
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>
#include "dsd2pcm.h"
#include "dsd_fir.h"

static int *s_p, *s_f;
#define CHECK(c, ...) do { if (c) (*s_p)++; else { (*s_f)++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint32_t dop(unsigned i, unsigned bits16)
{
    return ((i & 1 ? 0xFAu : 0x05u) << 24) | ((bits16 & 0xFFFFu) << 8);
}

/* the filter written out: y = sum h[k] x[n - k], x = +-1, double precision */
static double ref_out(const uint8_t *bits, long n)
{
    double y = 0;
    for (int k = 0; k < DSD_FIR_TAPS; k++)
    {
        int hk = (k < DSD_FIR_TAPS / 2) ? k : DSD_FIR_TAPS - 1 - k;
        long i = n - k;
        int x = (i >= 0) ? (bits[i] ? 1 : -1) : ((0x69 >> (7 - (int)((i + 800) & 7))) & 1 ? 1 : -1);
        y += (double) dsd_fir_half[hk] * x;
    }
    return y;                                   /* Q31 */
}

/* a second-order sigma-delta modulator (error feedback, noise shaped by (1 - z^-1)^2, no delay):
 * 1-bit, the way DSD is made (a gentler one than a real encoder's, but the signal band is what
 * the test looks at) */
typedef struct { double e1, e2; } sdm_t;
static int sdm(sdm_t *m, double x)
{
    double u = x - 2.0 * m->e1 + m->e2, q = (u >= 0) ? 1.0 : -1.0;
    m->e2 = m->e1;
    m->e1 = q - u;
    return q > 0;
}

void test_35(int *pass, int *fail)
{
    static dsd2pcm_t D;
    static uint8_t bits[16 * 20000];
    static int32_t out[20000];
    int32_t y = 0;
    s_p = pass;
    s_f = fail;

    dsd2pcm_init();

    /* 1. DSD silence (0x69) gives digital silence */
    dsd2pcm_reset(&D);
    {
        int32_t pk = 0;
        for (unsigned i = 0; i < 200; i++)
        {
            y = dsd2pcm_word(&D, dop(i, 0x6969));
            if (abs(y) > pk) pk = abs(y);
        }
        CHECK(pk < 6800, "0x69 silence: %d (want below -110 dBFS)", pk);
    }

    /* 2. DC: all ones = full scale, all zeros = minus full scale, 75 % ones = half scale */
    for (unsigned i = 0; i < 40; i++) y = dsd2pcm_word(&D, dop(i, 0xFFFF));
    CHECK(y > 2147000000, "all ones: %d (want +full scale)", y);
    for (unsigned i = 0; i < 40; i++) y = dsd2pcm_word(&D, dop(i, 0x0000));
    CHECK(y < -2147000000, "all zeros: %d (want -full scale)", y);
    for (unsigned i = 0; i < 40; i++) y = dsd2pcm_word(&D, dop(i, 0xEEEE));
    CHECK(fabs(y / 2147483648.0 - 0.5) < 1e-6, "75 %% ones: %.7f (want 0.5)", y / 2147483648.0);

    /* 3. the lookup tables give the filter written out, to a few LSBs, on random bits */
    dsd2pcm_reset(&D);
    {
        unsigned s = 12345;
        double worst = 0;
        for (long i = 0; i < 16 * 2000; i++)
        {
            s = s * 1103515245u + 12345u;
            bits[i] = (s >> 16) & 1;
        }
        for (unsigned f = 0; f < 2000; f++)
        {
            unsigned w = 0;
            for (int b = 0; b < 16; b++)
                w = (w << 1) | bits[16 * f + b];         /* the oldest bit first, MSB */
            y = dsd2pcm_word(&D, dop(f, w));
            {
                double r = ref_out(bits, 16L * f + 15);
                if (r > 2147483647.0) r = 2147483647.0;
                if (r < -2147483648.0) r = -2147483648.0;
                if (fabs(r - y) > worst) worst = fabs(r - y);
            }
        }
        CHECK(worst <= 24.0, "tables against the filter: %.0f LSB apart (want <= 24)", worst);
    }

    /* 4. a word without a DoP marker counts as silence: PCM never turns into noise */
    for (unsigned i = 0; i < 40; i++) y = dsd2pcm_word(&D, dop(i, 0xFFFF));
    {
        int32_t pk = 0;
        unsigned s = 7;
        for (unsigned i = 0; i < 40; i++)
        {
            s = s * 1103515245u + 12345u;
            y = dsd2pcm_word(&D, (s & 0x00FFFF00u) | 0x40000000u);     /* PCM-looking words */
            if (i >= 12 && abs(y) > pk) pk = abs(y);
        }
        CHECK(pk < 100000, "non-DoP words: peak %d after the filter empties (want ~0)", pk);
    }

    /* 5. a 1 kHz sine at -6 dBFS through a sigma-delta modulator at DSD64: level and delay */
    {
        const double fs = 176400.0, f0 = 1000.0, a = 0.5;
        sdm_t m = {0, 0};
        unsigned n = 16000, warm = 400, len = 14994;   /* 85 whole cycles of 1 kHz */
        double re = 0, im = 0, amp, ph, dly;
        dsd2pcm_reset(&D);
        for (unsigned fr = 0; fr < n; fr++)
        {
            unsigned w = 0;
            for (int b = 0; b < 16; b++)
            {
                double t = (16.0 * fr + b) / (16.0 * fs);
                w = (w << 1) | (unsigned) sdm(&m, a * sin(2 * M_PI * f0 * t));
            }
            out[fr] = dsd2pcm_word(&D, dop(fr, w));
        }
        for (unsigned i = warm; i < warm + len; i++)
        {
            double t = i / fs, v = out[i] / 2147483648.0;
            re += v * sin(2 * M_PI * f0 * t);
            im += v * cos(2 * M_PI * f0 * t);
        }
        amp = 2.0 * sqrt(re * re + im * im) / len;
        ph = atan2(im, re);                             /* the output lags: phase < 0 */
        /* frame i's sample ends with bit 16 i + 15, and the filter's centre is 79.5 bits before
         * that: the delay from bit 16 i, in bits, is 79.5 - 15 */
        dly = -ph / (2 * M_PI * f0) * 16.0 * fs + 15.0;
        CHECK(fabs(20 * log10(amp / a)) < 0.01, "1 kHz sine: %.4f dB (want 0 within 0.01)", 20 * log10(amp / a));
        CHECK(fabs(dly - 79.5) < 0.5, "delay %.2f bits (want 79.5)", dly);
    }
}
