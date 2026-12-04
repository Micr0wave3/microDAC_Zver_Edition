// Host tests for firmware 3.4's modules on their own: character (dsp_char.c), the convolution
// engine (conv.c), game sounds (sfx.c), the beat tracker (beat.c), own-voice detection
// (aware.c), the IR store (ir_store.c) with the console's DC_IR, the settings store's second
// ring, and the noise suppressor's sample exchange (ns.c). The pipeline tests (dsp.c, dac_logic.c)
// are in test_main.c's test_audio().
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>
#include "board.h"
#include "dsp_char.h"
#include "conv.h"
#include "sfx.h"
#include "beat.h"
#include "aware.h"
#include "devcon.h"
#include "settings_store.h"
#include "ir_store.h"
#include "ns.h"
#include "games.h"

static int *s_p, *s_f;
#define CHECK(c, ...) do { if (c) (*s_p)++; else { (*s_f)++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static double urand(unsigned *s) { *s = *s * 1103515245u + 12345u; return ((*s >> 8) & 0xFFFFFF) / 16777216.0 - 0.5; }

/* Hann-windowed amplitude of a tone */
static double tone(const float *y, int n, double f, double fs)
{
    double re = 0, im = 0;
    for (int i = 0; i < n; i++)
    {
        double w = 0.5 - 0.5 * cos(2 * M_PI * i / (n - 1));
        re += w * y[i] * cos(2 * M_PI * f * i / fs);
        im += w * y[i] * sin(2 * M_PI * f * i / fs);
    }
    return 4 * sqrt(re * re + im * im) / n;
}

/* ================================================================ character */
static float s_y[96000], s_y2[96000];

static void test_char(void)
{
    static char_state_t S, S2;
    static char_design_t D;
    const float fs = 48000.0f;
    const int N = 48000;
    double h[4][3];

    for (int m = CHAR_TAPE; m <= CHAR_VINYL; m++)
    {
        double g;
        char_design(&D, m, 50, 0, 0, fs);
        char_reset(&S, 0);
        for (int i = 0; i < N; i++)
            s_y[i] = char_process(&S, &D, 0.01f * (float) sin(2 * M_PI * 1000 * i / fs), 0);
        g = tone(s_y + 8000, N - 8000, 1000, fs) / 0.01;
        CHECK(fabs(20 * log10(g)) < 0.15, "character %d: small signal at unity (%.2f dB)", m, 20 * log10(g));
        char_reset(&S, 0);
        for (int i = 0; i < N; i++)
            s_y[i] = char_process(&S, &D, 0.5f * (float) sin(2 * M_PI * 1000 * i / fs), 0);
        for (int k = 0; k < 3; k++)
            h[m][k] = tone(s_y + 8000, N - 8000, 1000.0 * (k + 1), fs);
    }
    CHECK(20 * log10(h[CHAR_TUBE][1] / h[CHAR_TUBE][0]) > -24 && h[CHAR_TUBE][1] > h[CHAR_TUBE][2],
          "tube: second harmonic first (H2 %.1f dB, H3 %.1f dB)", 20 * log10(h[CHAR_TUBE][1] / h[CHAR_TUBE][0]),
          20 * log10(h[CHAR_TUBE][2] / h[CHAR_TUBE][0]));
    CHECK(h[CHAR_TAPE][2] > h[CHAR_TAPE][1] && 20 * log10(h[CHAR_TAPE][2] / h[CHAR_TAPE][0]) > -40,
          "tape: third harmonic first (H2 %.1f, H3 %.1f dB)", 20 * log10(h[CHAR_TAPE][1] / h[CHAR_TAPE][0]),
          20 * log10(h[CHAR_TAPE][2] / h[CHAR_TAPE][0]));
    /* oversampling: tube drive 100 on 9 kHz, the fifth harmonic folds to 3 kHz without it */
    {
        double al[2];
        for (int os = 0; os < 2; os++)
        {
            char_design(&D, CHAR_TUBE, 100, 0, 0, fs);
            D.os = os;
            char_reset(&S, 0);
            for (int i = 0; i < N; i++)
                s_y[i] = char_process(&S, &D, 0.9f * (float) sin(2 * M_PI * 9000 * i / fs), 0);
            al[os] = tone(s_y + 8000, N - 8000, 3000, fs) / tone(s_y + 8000, N - 8000, 9000, fs);
        }
        CHECK(20 * log10(al[0] / al[1]) > 10, "oversampling cuts the alias by %.1f dB", 20 * log10(al[0] / al[1]));
    }
    /* tape wow 100: a 3 kHz tone's frequency swings about 0.2 %, both channels alike */
    {
        double last = -1, t0 = 0, fmin = 1e9, fmax = 0;
        int cnt = 0, n2 = 96000;
        char_design(&D, CHAR_TAPE, 0, 0, 100, fs);
        char_reset(&S, 0);
        char_reset(&S2, 1);
        for (int i = 0; i < n2; i++)
        {
            float x = 0.2f * (float) sin(2 * M_PI * 3000 * i / fs);
            s_y[i] = char_process(&S, &D, x, 0);
            s_y2[i] = char_process(&S2, &D, x, 1);
        }
        for (int i = 2000; i < n2; i++)
            if (s_y[i - 1] < 0 && s_y[i] >= 0)
            {
                double t = i - 1 + (-s_y[i - 1]) / (s_y[i] - s_y[i - 1]);
                if (last > 0)
                {
                    if (++cnt % 30 == 0)
                    {
                        double f = 30 * fs / (t - t0);
                        if (f < fmin) fmin = f;
                        if (f > fmax) fmax = f;
                        t0 = t;
                    }
                }
                else
                    t0 = t;
                last = t;
            }
        CHECK(50 * (fmax - fmin) / 3000 > 0.08 && 50 * (fmax - fmin) / 3000 < 0.3,
              "tape wow +-%.3f %%", 50 * (fmax - fmin) / 3000);
        CHECK(memcmp(s_y, s_y2, sizeof(float) * n2) == 0, "wow the same in both channels");
    }
    /* vinyl: the crackle lands in both channels at once */
    {
        int clicks = 0, both = 0;
        char_design(&D, CHAR_VINYL, 0, 50, 0, fs);
        char_reset(&S, 0);
        char_reset(&S2, 1);
        for (int i = 0; i < 96000; i++)
        {
            s_y[i] = char_process(&S, &D, 0, 0);
            s_y2[i] = char_process(&S2, &D, 0, 1);
        }
        for (int i = 1; i < 96000; i++)
            if (fabsf(s_y[i]) > 3e-3f && fabsf(s_y[i - 1]) <= 3e-3f)
            {
                clicks++;
                if (fabsf(s_y2[i]) > 1e-3f || fabsf(s_y2[i - 1]) > 1e-3f)
                    both++;
            }
        CHECK(clicks >= 5 && both >= clicks * 8 / 10, "vinyl: %d clicks in 2 s, %d in both channels", clicks, both);
    }
    /* tape hiss at noise 50 */
    {
        double e = 0;
        char_design(&D, CHAR_TAPE, 0, 50, 0, fs);
        char_reset(&S, 0);
        for (int i = 0; i < 96000; i++)
        {
            float v = char_process(&S, &D, 0, 0);
            e += (double) v * v;
        }
        e = 10 * log10(e / 96000);
        CHECK(e > -82 && e < -65, "tape hiss %.1f dBFS", e);
    }
    /* vinyl stereo: the cartridge's crosstalk */
    {
        char_stereo_t cs = {0};
        int32_t l = 1 << 26, r = 0;
        char_design(&D, CHAR_VINYL, 0, 0, 0, fs);
        for (int i = 0; i < 4000; i++)
        {
            l = 1 << 26;
            r = 0;
            char_stereo(&cs, &D, &l, &r);
        }
        CHECK(r > (1 << 26) / 40 && r < (1 << 26) / 2, "vinyl crosstalk and narrower bass: %.1f dB",
              20 * log10((double) r / (1 << 26)));
    }
}

/* ================================================================ convolution */
static float *s_h[4];
#define CNS 24000
static float s_x[2][CNS], s_yc[2][CNS];

static unsigned conv_load(unsigned kind, unsigned paths, unsigned n, unsigned fs_ir, unsigned fs, int gain)
{
    unsigned send = conv_load_begin(kind, paths, n, fs_ir, fs, gain);
    unsigned tot = send * paths, nw = (tot + 1) / 2;
    unsigned *w = calloc(nw + 1, 4);
    for (unsigned i = 0; i < tot; i++)
    {
        unsigned t = i / paths, p = i % paths;
        int q = (int) lrintf(s_h[p][t] * 32768.0f);
        if (q > 32767) q = 32767;
        if (q < -32768) q = -32768;
        w[i / 2] |= ((unsigned)(q & 0xFFFF)) << (16 * (i & 1));
    }
    for (unsigned i = 0; i < nw; i += 29)
        conv_load_data(w + i, (nw - i < 29) ? nw - i : 29);
    conv_load_end();
    (void) conv_poll();                         /* the build */
    free(w);
    return send;
}

static void conv_run(int n, int poll)
{
    conv_restart();
    for (int i = 0; i < n; i++)
    {
        int32_t l = (int32_t)(s_x[0][i] * 134217728.0f), r = (int32_t)(s_x[1][i] * 134217728.0f);
        conv_frame(&l, &r);
        s_yc[0][i] = l / 134217728.0f;
        s_yc[1][i] = r / 134217728.0f;
        if (poll)
            while (conv_poll())
                ;
    }
}

static float q16(float v) { return (float) lrintf(v * 32768.0f) / 32768.0f; }
static double xq(int c, int n) { return (n < 0) ? 0.0 : (int32_t)(s_x[c][n] * 134217728.0f) / 134217728.0; }

static void test_conv(void)
{
    unsigned seed = 7;
    for (int p = 0; p < 4; p++)
        s_h[p] = calloc(40000, sizeof(float));
    CHECK(conv_caps(CONV_KIND_EQ2) == 3072 && conv_caps(CONV_KIND_ROOM_SYM) == 3072 && conv_caps(CONV_KIND_ROOM4) == 2048,
          "taps per kind %u %u %u", conv_caps(1), conv_caps(2), conv_caps(3));
    CHECK(conv_load_begin(0, 2, 100, 48000, 48000, 0) == 0 && conv_state() == CONV_ST_OFF, "no kind: refused");
    CHECK(conv_load_begin(CONV_KIND_ROOM4, 2, 100, 48000, 48000, 0) == 0 && conv_state() == CONV_ST_OFF,
          "wrong path count: refused");

    /* EQ2 against a direct convolution */
    for (int p = 0; p < 2; p++)
        for (int i = 0; i < 2000; i++)
            s_h[p][i] = (float)(urand(&seed) * exp(-i / 400.0) * 1.2);
    s_h[0][0] = 0.9f;
    s_h[1][3] = -0.7f;
    for (int i = 0; i < CNS; i++)
    {
        s_x[0][i] = (float) urand(&seed) * 0.5f;
        s_x[1][i] = (float) urand(&seed) * 0.5f;
    }
    {
        static double ref[2][CNS];
        unsigned send = conv_load(CONV_KIND_EQ2, 2, 2000, 48000, 48000, -300);
        double g = pow(10.0, (conv_norm_cdb() + (-300)) / 2000.0), emax = 0, num = 0, den = 0;
        CHECK(send == 2000 && conv_state() == CONV_ST_READY && conv_ready_for(48000) && !conv_ready_for(44100),
              "EQ2 built (send %u, state %d)", send, conv_state());
        conv_run(CNS, 1);
        for (int c = 0; c < 2; c++)
            for (int i = CONV_LAT + 256; i < CNS; i += 3)
            {
                int n = i - CONV_LAT;
                double acc = 0;
                for (int k = 0; k < 2000 && k <= n; k++)
                    acc += q16(s_h[c][k]) * xq(c, n - k);
                ref[c][i] = acc;
                num += acc * s_yc[c][i];
                den += acc * acc;
            }
        CHECK(fabs(num / den / g - 1) < 0.0015, "normalisation as reported (%.5f vs %.5f)", num / den, g);
        g = num / den;
        for (int c = 0; c < 2; c++)
            for (int i = CONV_LAT + 256; i < CNS; i += 3)
                if (fabs(ref[c][i] * g - s_yc[c][i]) > emax) emax = fabs(ref[c][i] * g - s_yc[c][i]);
        CHECK(emax < 1e-5, "EQ2 = direct convolution (worst error %.2g)", emax);
        CHECK((conv_status_word() & 0xF) == CONV_ST_READY && ((conv_status_word() >> 4) & 0xF) == CONV_KIND_EQ2
              && ((conv_status_word() >> 24) & 0xFF) == 0, "status word %08x", conv_status_word());
    }

    /* four paths: LL 0.9 at 0, LR 0.5 at 5, RL 0.25 at 9, RR -0.8 at 2 */
    for (int p = 0; p < 4; p++) memset(s_h[p], 0, 40000 * sizeof(float));
    s_h[0][0] = 0.9f; s_h[1][5] = 0.5f; s_h[2][9] = 0.25f; s_h[3][2] = -0.8f;
    conv_load(CONV_KIND_ROOM4, 4, 64, 48000, 48000, 0);
    conv_run(CNS, 1);
    {
        int i = 5000, n = i - CONV_LAT;
        double g = s_yc[0][i] / (q16(0.9f) * xq(0, n) + q16(0.25f) * xq(1, n - 9)), emax = 0;
        for (i = 2000; i < CNS; i++)
        {
            double rl, rr;
            n = i - CONV_LAT;
            rl = g * (q16(0.9f) * xq(0, n) + q16(0.25f) * xq(1, n - 9));
            rr = g * (q16(0.5f) * xq(0, n - 5) + q16(-0.8f) * xq(1, n - 2));
            emax = fmax(emax, fmax(fabs(rl - s_yc[0][i]), fabs(rr - s_yc[1][i])));
        }
        CHECK(emax < 1e-6 && fabs(g - 0.891251 / 1.3) < 0.002, "four-path routing (gain %.4f, error %.2g)", g, emax);
    }
    /* symmetric: ipsilateral 0.8 at 0, contralateral 0.4 at 7 */
    for (int p = 0; p < 4; p++) memset(s_h[p], 0, 40000 * sizeof(float));
    s_h[0][0] = 0.8f; s_h[1][7] = 0.4f;
    conv_load(CONV_KIND_ROOM_SYM, 2, 64, 48000, 48000, 0);
    conv_run(CNS, 1);
    {
        int i = 5000, n = i - CONV_LAT;
        double g = s_yc[0][i] / (q16(0.8f) * xq(0, n) + q16(0.4f) * xq(1, n - 7)), emax = 0;
        for (i = 2000; i < CNS; i++)
        {
            double rl, rr;
            n = i - CONV_LAT;
            rl = g * (q16(0.8f) * xq(0, n) + q16(0.4f) * xq(1, n - 7));
            rr = g * (q16(0.8f) * xq(1, n) + q16(0.4f) * xq(0, n - 7));
            emax = fmax(emax, fmax(fabs(rl - s_yc[0][i]), fabs(rr - s_yc[1][i])));
        }
        CHECK(emax < 1e-6 && fabs(g - 0.891251 / (q16(0.8f) + q16(0.4f))) < 0.002,
              "symmetric routing, either-sign peak at -1 dB (gain %.4f, error %.2g)", g, emax);
    }

    /* resampling 48 -> 96 kHz: a tap at 10 lands at 20 (plus the half-kernel start), flat to
       20 kHz, the images gone */
    for (int p = 0; p < 4; p++) memset(s_h[p], 0, 40000 * sizeof(float));
    s_h[0][10] = 0.5f; s_h[1][10] = 0.5f;
    conv_load(CONV_KIND_EQ2, 2, 200, 48000, 96000, 0);
    CHECK(conv_ready_for(96000) && (conv_info_word() >> 25) == 96, "built for 96 kHz (info %08x)", conv_info_word());
    memset(s_x, 0, sizeof s_x);
    s_x[0][100] = 0.5f;
    conv_run(CNS, 1);
    {
        int pk = 0;
        float pv = 0;
        for (int i = 0; i < CNS; i++)
            if (fabsf(s_yc[0][i]) > pv) { pv = fabsf(s_yc[0][i]); pk = i; }
        CHECK(pk == 100 + CONV_LAT + 20 + 68, "resampled tap at %d (want %d)", pk, 100 + CONV_LAT + 20 + 68);
    }
    {
        double gmin = 1e9, gmax = -1e9, stop;
        const double fr[4] = {1000, 4000, 10000, 20000};
        for (int k = 0; k <= 4; k++)
        {
            double f = (k < 4) ? fr[k] : 32000, a = 0;
            for (int i = 0; i < CNS; i++)
                s_x[0][i] = s_x[1][i] = (float)(0.25 * sin(2 * M_PI * f * (double) i / 96000.0));
            conv_run(CNS, 1);
            for (int i = 4000; i < CNS; i++)
                a += (double) s_yc[0][i] * s_yc[0][i];
            a = 20 * log10(sqrt(2 * a / (CNS - 4000)) / 0.25);
            if (k < 4) { if (a < gmin) gmin = a; if (a > gmax) gmax = a; }
            else stop = a;
        }
        CHECK(gmax - gmin < 0.05 && fabs(gmax + 1.0) < 0.05, "flat to 20 kHz at -1 dB (%.3f ... %.3f dB)", gmin, gmax);
        CHECK(stop < -70, "images above the old Nyquist %.1f dB", stop);
    }

    /* a room's tail: 3072 taps of a 0.5 s decay at 48 kHz, the network carrying on past the end */
    for (int p = 0; p < 4; p++)
        for (int i = 0; i < 8000; i++)
            s_h[p][i] = (float)(urand(&seed) * 0.25 * exp(-6.9078 * i / (0.5 * 48000.0)));
    s_h[0][0] = 0.6f; s_h[1][12] = 0.3f;
    conv_load(CONV_KIND_ROOM_SYM, 2, 8000, 48000, 48000, 0);
    {
        unsigned rt = (conv_info_word() >> 16) & 0x1FF;
        double e[40];
        int st = 2000 + CONV_LAT, wn = 240, bad = 0;
        CHECK(rt >= 45 && rt <= 55, "decay estimated at %u0 ms (0.5 s)", rt);
        memset(s_x, 0, sizeof s_x);
        s_x[0][2000] = 0.5f;                    /* one side: the ear hears ipsi only, the tail half */
        conv_run(CNS, 1);
        for (int w = 0; w < 40; w++)
        {
            e[w] = 0;
            for (int i = 0; i < wn; i++)
                e[w] += (double) s_yc[0][st + w * wn + i] * s_yc[0][st + w * wn + i];
            e[w] = 10 * log10(e[w] / wn + 1e-30);
        }
        /* windows 2-10 (inside the IR) set the trend; 13-30 (the tail) stay near it */
        {
            double sx = 0, sy = 0, sxx = 0, sxy = 0, a, b;
            int n = 0;
            for (int w = 2; w <= 10; w++) { sx += w; sy += e[w]; sxx += w * w; sxy += w * e[w]; n++; }
            a = (n * sxy - sx * sy) / (n * sxx - sx * sx);
            b = (sy - a * sx) / n;
            for (int w = 13; w <= 30; w++)
                if (fabs(e[w] - (a * w + b)) > 4.0) bad++;
            CHECK(bad <= 2, "the tail continues the IR's decay (%d windows off; slope %.2f dB per 5 ms)", bad, a);
            if (bad > 2)
                for (int w = 0; w < 32; w++)
                    printf("  %d: %.1f (trend %.1f)\n", w, e[w], a * w + b);
        }
    }

    /* late blocks: nobody runs the thread, the stereo core plays the input dry (delayed) and
       counts; then the overload check gives up on it */
    for (int p = 0; p < 4; p++) memset(s_h[p], 0, 40000 * sizeof(float));
    s_h[0][0] = 0.5f; s_h[1][0] = 0.5f;
    conv_load(CONV_KIND_EQ2, 2, 64, 48000, 48000, 0);
    for (int i = 0; i < CNS; i++) { s_x[0][i] = (float) urand(&seed); s_x[1][i] = (float) urand(&seed); }
    {
        int same = 1;
        unsigned late0 = conv_status_word() >> 24;
        conv_run(CNS, 0);
        for (int i = CONV_LAT + 300; i < CNS; i++)
            if (fabs(s_yc[0][i] - xq(0, i - CONV_LAT)) > 1e-6) same = 0;
        CHECK(same && (conv_status_word() >> 24) > late0 + 4, "late: the dry signal, %u blocks counted",
              (conv_status_word() >> 24) - late0);
        conv_run(CNS, 0);
        (void) conv_poll();                     /* one bad second: a strike */
        CHECK(conv_state() == CONV_ST_READY, "one bad second is forgiven");
        conv_run(CNS, 0);
        conv_run(CNS, 0);
        (void) conv_poll();
        CHECK(conv_state() == CONV_ST_OVERLOAD && !conv_ready_for(48000), "two bad seconds: overload (%d)",
              conv_state());
    }
    /* a stall then catching up: the stereo core starts again, and it runs on */
    conv_load(CONV_KIND_EQ2, 2, 64, 48000, 48000, 0);
    conv_restart();
    {
        int ok = 1;
        for (int i = 0; i < 30000; i++)
        {
            int32_t l = 1 << 24, r = 1 << 24;
            conv_frame(&l, &r);
            if (i < 5000 || i > 7000)           /* 2000 frames without the thread */
                while (conv_poll())
                    ;
            if (i > 20000 && abs(l - (int32_t)((1 << 24) * 0.891251)) > 4) ok = 0;
        }
        CHECK(ok && conv_state() == CONV_ST_READY, "after a stall it starts again and runs (%d)", conv_state());
    }
    /* rates: the same rate keeps it, another wants it again, above 96 kHz waits */
    CHECK(conv_rate(48000) == 0 && conv_state() == CONV_ST_READY, "same rate kept");
    CHECK(conv_rate(44100) == 1 && conv_state() == CONV_ST_STALE && !conv_ready_for(44100), "new rate: send it again");
    CHECK(conv_rate(192000) == 0 && conv_state() == CONV_ST_RATE, "above 96 kHz: waits");
    CHECK(conv_load_begin(CONV_KIND_EQ2, 2, 64, 48000, 192000, 0) == 0 && conv_state() == CONV_ST_RATE,
          "load at 192 kHz waits for a lower rate");
    CHECK(conv_rate(48000) == 1 && conv_state() == CONV_ST_STALE, "back to 48 kHz: send it");
    conv_load(CONV_KIND_EQ2, 2, 64, 48000, 48000, 0);
    CHECK(conv_ready_for(48000), "rebuilt");
    conv_unload();
    CHECK(conv_state() == CONV_ST_OFF && conv_kind() == CONV_KIND_NONE && !conv_ready_for(48000), "unloaded");
    for (int p = 0; p < 4; p++)
        free(s_h[p]);
}

/* ================================================================ game sounds */
static void test_sfx(void)
{
    static sfx_t s;
    int ok = 1;
    memset(&s, 0, sizeof s);
    sfx_init(&s, 48000.0f);
    sfx_set_level(&s, -20.0f);
    for (int id = 1; id < SFX_COUNT; id++)
    {
        double e = 0, pk = 0;
        int n = 0;
        sfx_start(&s, id);
        while (sfx_active(&s) && n < 48000)
        {
            float v = sfx_next(&s);
            e += (double) v * v;
            if (fabs(v) > pk) pk = fabs(v);
            n++;
        }
        if (e <= 0 || pk > 0.1001 || pk < 0.03 || n >= 48000)
        {
            ok = 0;
            printf("  sound %d: %d samples, peak %.3f\n", id, n, pk);
        }
    }
    CHECK(ok, "every game sound plays, ends, and stays under its level");
    sfx_start(&s, 99);
    CHECK(!sfx_active(&s) && sfx_next(&s) == 0.0f, "an unknown sound is silence");
}

/* ================================================================ beat tracker */
static void test_beat(void)
{
    const float bpm[3] = {120, 95, 150};
    for (int k = 0; k < 3; k++)
    {
        beat_t b;
        double T = 60.0 / bpm[k], off = 0.137, err = 0;
        int ne = 0, N = 48000 * 16;
        unsigned seed = 3;
        beat_init(&b, 48000.0f);
        for (int i = 0; i < N; i++)
        {
            double t = i / 48000.0, ph = fmod(t - off + 100 * T, T), ph2 = fmod(t - off + 100 * T + T / 2, T), x = 0;
            if (ph < 0.12) x += 0.6 * sin(2 * M_PI * (55 + 60 * exp(-ph * 30)) * ph) * exp(-ph * 25);
            if (ph2 < 0.05) x += 0.2 * urand(&seed) * exp(-ph2 * 80);
            x += 0.1 * sin(2 * M_PI * 220 * t) + 0.02 * urand(&seed);
            if (beat_push(&b, (float) x) && t > 8)
            {
                double e = (ph > T / 2) ? ph - T : ph;
                err += fabs(e);
                ne++;
            }
        }
        CHECK(abs((int) beat_period_ms(&b) - (int)(T * 1000)) <= 8 && ne > 10 && err / ne < 0.025 && beat_conf(&b) >= 50,
              "beat at %.0f BPM: period %u ms, %d beats, mean error %.1f ms, confidence %u", bpm[k],
              beat_period_ms(&b), ne, ne ? err / ne * 1000 : -1.0, beat_conf(&b));
    }
    {
        beat_t b;
        unsigned seed = 5;
        int beats = 0;
        beat_init(&b, 48000.0f);
        for (int i = 0; i < 48000 * 8; i++)
            beats += beat_push(&b, (float)(0.05 * urand(&seed)));
        CHECK(beats < 6, "noise has no beat (%d, confidence %u)", beats, beat_conf(&b));
    }
}

/* ================================================================ own voice */
static void test_aware(void)
{
    aware_t a;
    aware_music_t m;
    const float fs = 48000.0f;
    unsigned seed = 9;
    int on_at = -1, false_on = 0, off_at = -1;

    aware_init(&a, fs);
    aware_music_init(&m, fs);
    /* 4 s of loud music leaking into the mic at -25 dB: never a voice */
    for (int i = 0; i < 4 * 48000; i++)
    {
        float mus = 0.3f * sinf(2 * (float) M_PI * 700 * i / fs) * (0.6f + 0.4f * sinf(2 * (float) M_PI * 2 * i / fs));
        float me = aware_music_push(&m, 2 * mus);
        float mic = 0.056f * mus + 0.001f * (float) urand(&seed);
        if (aware_push(&a, mic, me) && i > 48000)
            false_on++;
    }
    CHECK(false_on == 0, "music leaking into the mic isn't a voice (%d)", false_on);
    /* speech-like bursts over the music: on within 200 ms, off 1-1.6 s after the last word */
    for (int i = 0; i < 4 * 48000; i++)
    {
        float t = i / fs;
        float mus = 0.3f * sinf(2 * (float) M_PI * 700 * i / fs) * (0.6f + 0.4f * sinf(2 * (float) M_PI * 2 * i / fs));
        float me = aware_music_push(&m, 2 * mus);
        float sp = (t < 2.0f && fmodf(t, 0.3f) < 0.2f) ? 0.1f * sinf(2 * (float) M_PI * 1100 * i / fs) : 0.0f;
        float mic = 0.056f * mus + sp + 0.001f * (float) urand(&seed);
        int v = aware_push(&a, mic, me);
        if (v && on_at < 0) on_at = i;
        if (!v && on_at >= 0 && off_at < 0 && t > 2.0f) off_at = i;
    }
    CHECK(on_at >= 0 && on_at < (int)(0.2f * fs), "talking: voice after %.0f ms", on_at * 1000.0 / fs);
    CHECK(off_at > (int)(2.9f * fs) && off_at < (int)(3.7f * fs), "quiet again: voice off %.2f s after the last word",
          off_at / fs - 1.9);
}

/* ================================================================ IR store and DC_IR */
static uint32_t crc32_ieee(const uint8_t *p, unsigned n)
{
    uint32_t c = 0xFFFFFFFFu;
    for (unsigned i = 0; i < n; i++)
    {
        c ^= p[i];
        for (int k = 0; k < 8; k++)
            c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1)));
    }
    return ~c;
}

/* one request through the console, as the board controller handles it */
static unsigned ir_req(unsigned op, unsigned arg, const uint8_t *d, unsigned n, int *accepted)
{
    unsigned char rep[16], bytes[64];
    unsigned rl, c[6], ch = 0;
    int r = devcon_handle(0, DC_IR, op, arg, d, n, rep, &rl);
    if (accepted) *accepted = r;
    while (devcon_pop(c))
        if (c[0] == DCQ_IR)
        {
            devcon_ir_bytes(bytes);
            ch |= ir_cmd(c[1], c[2], bytes, c[3]);
        }
    return ch;
}

static void ir_hdr(uint8_t h[24], unsigned kind, unsigned paths, unsigned taps, int gain, unsigned fs, const char *name)
{
    memset(h, 0, 24);
    h[0] = (uint8_t) kind; h[1] = (uint8_t) paths;
    h[4] = taps & 0xFF; h[5] = taps >> 8;
    h[6] = (uint8_t)(gain & 0xFF); h[7] = (uint8_t)((gain >> 8) & 0xFF);
    h[8] = fs & 0xFF; h[9] = (fs >> 8) & 0xFF; h[10] = (fs >> 16) & 0xFF; h[11] = fs >> 24;
    strncpy((char *) h + 12, name, 12);
}

extern int g_sim_flash_inited;

static void test_ir_store(void)
{
    static uint8_t data[2 * 3000 * 2];
    uint8_t h[24], crc[4];
    unsigned st, w[64], hd[5], blk[IR_BLOCK_WORDS], seed = 11, ch;
    int acc, ok = 1;
    const unsigned taps = 3000, total = 2 * taps;

    g_sim_flash_inited = 0;
    store_init();
    ir_init();
    st = ir_status_word();
    CHECK((st & 0xF) == 0 && ((st >> 4) & 0xF) == 0xF && (st >> 28) == 1, "IR slots empty, available (%08x)", st);
    for (unsigned i = 0; i < total; i++)
    {
        int v = (int)(urand(&seed) * 60000);
        data[2 * i] = v & 0xFF;
        data[2 * i + 1] = (v >> 8) & 0xFF;
    }
    {
        uint32_t c = crc32_ieee(data, 2 * total);
        crc[0] = c; crc[1] = c >> 8; crc[2] = c >> 16; crc[3] = c >> 24;
    }
    ir_hdr(h, 1, 2, taps, -150, 48000, "HD 600");
    ch = ir_req(DIR_BEGIN, 2, h, 24, &acc);
    CHECK(acc == 1 && (ch & IR_CH_SLOTS) && ((ir_status_word() >> 8) & 0xF) == IRU_RX, "upload begins");
    for (unsigned off = 0; off < total; off += 32)
    {
        unsigned n = (total - off < 32) ? total - off : 32;
        (void) ir_req(DIR_DATA, off, data + 2 * off, 2 * n, &acc);
        if (acc != 1) ok = 0;
    }
    CHECK(ok && ((ir_status_word() >> 16) & 0xFF) == 100, "data in (%u %%)", (ir_status_word() >> 16) & 0xFF);
    ch = ir_req(DIR_END, 0, crc, 4, &acc);
    st = ir_status_word();
    CHECK(((st >> 12) & 0xF) == IRR_OK && (st & 4) && ir_valid(2), "slot 2 written and checked (%08x)", st);
    CHECK(ir_header(2, hd) && hd[0] == 1 && hd[1] == 2 && hd[2] == taps && hd[3] == 48000 && (int) hd[4] == -150,
          "header back");
    ok = 1;
    for (unsigned first = 0; first < total && ok; first += 128)
    {
        unsigned n = ir_read(2, first, w, 64);
        for (unsigned k = 0; k < n; k++)
        {
            unsigned i = first + 2 * k;
            unsigned lo = data[2 * i] | (data[2 * i + 1] << 8);
            unsigned hi = (i + 1 < total) ? (unsigned)(data[2 * i + 2] | (data[2 * i + 3] << 8)) : 0;
            if (w[k] != (lo | (hi << 16))) ok = 0;
        }
    }
    CHECK(ok, "samples read back as sent");
    (void) ir_block(blk);
    CHECK((blk[16] >> 16) == 1 && blk[17] == taps && blk[18] == 48000 && memcmp(&blk[20], "HD 600", 6) == 0,
          "slot listing (BLK_IR)");
    /* select it; it survives a power cycle with the selection kept by the settings ring */
    ch = ir_req(DIR_SELECT, 2, 0, 0, &acc);
    CHECK((ch & IR_CH_SELECT) && ir_selected() == 2, "selected");
    store_set_ext(SX_CONV, ir_selected());
    store_save_now();
    for (int k = 0; k < 3; k++) (void) store_tick(STORE_SAVE_DELAY_MS);
    g_sim_flash_inited = 1;                     /* keep the flash: a power cycle */
    store_init();
    ir_set_selected(store_ext(SX_CONV));
    ir_init();
    CHECK(ir_valid(2) && ir_selected() == 2 && store_ext(SX_CONV) == 2, "slot and selection after a restart");
    /* a new upload into the slot in use: tile 1 must stop using it first */
    ch = ir_req(DIR_BEGIN, 2, h, 24, &acc);
    CHECK((ch & IR_CH_UPLOAD_SEL) && !ir_valid(2), "uploading over the slot in use");
    /* out of order */
    (void) ir_req(DIR_DATA, 0, data, 64, &acc);
    (void) ir_req(DIR_DATA, 64, data, 64, &acc);
    CHECK(((ir_status_word() >> 12) & 0xF) == IRR_ORDER, "out of order refused");
    /* a bad CRC leaves the slot empty */
    (void) ir_req(DIR_BEGIN, 1, h, 24, &acc);
    for (unsigned off = 0; off < total; off += 32)
        (void) ir_req(DIR_DATA, off, data + 2 * off, 2 * ((total - off < 32) ? total - off : 32), &acc);
    crc[0] ^= 1;
    (void) ir_req(DIR_END, 0, crc, 4, &acc);
    CHECK(((ir_status_word() >> 12) & 0xF) == IRR_CRC && !ir_valid(1), "bad CRC: slot stays empty");
    crc[0] ^= 1;
    /* short */
    (void) ir_req(DIR_BEGIN, 1, h, 24, &acc);
    (void) ir_req(DIR_DATA, 0, data, 64, &acc);
    (void) ir_req(DIR_END, 0, crc, 4, &acc);
    CHECK(((ir_status_word() >> 12) & 0xF) == IRR_SHORT, "ended early: refused");
    /* bad headers */
    ir_hdr(h, 3, 2, taps, 0, 48000, "x");
    (void) ir_req(DIR_BEGIN, 0, h, 24, &acc);
    CHECK(((ir_status_word() >> 12) & 0xF) == IRR_HEADER, "four-path kind with two paths refused");
    ir_hdr(h, 1, 2, 20000, 0, 48000, "x");
    (void) ir_req(DIR_BEGIN, 0, h, 24, &acc);
    CHECK(((ir_status_word() >> 12) & 0xF) == IRR_HEADER, "too long refused");
    CHECK(devcon_handle(0, DC_IR, DIR_DATA, 0, data, 3, (unsigned char *) w, &st) == -1, "odd byte count refused");
    /* delete */
    ir_hdr(h, 1, 2, taps, -150, 48000, "HD 600");
    (void) ir_req(DIR_BEGIN, 0, h, 24, &acc);
    for (unsigned off = 0; off < total; off += 32)
        (void) ir_req(DIR_DATA, off, data + 2 * off, 2 * ((total - off < 32) ? total - off : 32), &acc);
    (void) ir_req(DIR_END, 0, crc, 4, &acc);
    (void) ir_req(DIR_SELECT, 0, 0, 0, &acc);
    ch = ir_req(DIR_DELETE, 0, 0, 0, &acc);
    CHECK(!ir_valid(0) && ir_selected() == -1 && (ch & IR_CH_SELECT), "deleting the slot in use deselects it");
    g_sim_flash_inited = 0;
    store_init();
}

/* ================================================================ settings, second ring */
static void test_store_ext(void)
{
    g_sim_flash_inited = 0;
    store_init();
    CHECK(store_ext(SX_CHAR) == CHAR_OFF && store_ext(SX_CONV) == -1 && store_ext(SX_DUCK_DB) == DUCK_DB_DEFAULT
          && store_ext(SX_NS) == NS_DEFAULT && store_ext(SX_SFX_DB) == SFX_DB_DEFAULT, "3.4 settings start at defaults");
    CHECK(store_ext_key(P_CHAR_WOW) == SX_CHAR_WOW && store_ext_key(P_TRIM) == -1, "parameter keys map");
    store_set_ext(SX_CHAR, CHAR_TAPE);
    store_set_ext(SX_CHAR_DRIVE, 77);
    store_set_ext(SX_BEST0 + 1, 1234);
    store_set_ext(SX_TALK_DB, -7);
    for (int i = 0; i < 300; i++)
    {
        store_set_ext(SX_CHAR_NOISE, i % 100);  /* many saves: round the ring */
        (void) store_tick(STORE_SAVE_DELAY_MS);
    }
    g_sim_flash_inited = 1;
    store_init();
    CHECK(store_ext(SX_CHAR) == CHAR_TAPE && store_ext(SX_CHAR_DRIVE) == 77 && store_ext(SX_BEST0 + 1) == 1234
          && store_ext(SX_TALK_DB) == -7 && store_ext(SX_CHAR_NOISE) == 299 % 100, "kept across a restart");
    g_sim_flash_inited = 0;
    store_init();
}

/* ================================================================ noise suppressor */
static void test_ns(void)
{
    unsigned seed = 21, lat_ok = 1, n_out = 0;
    double ein = 0, eout = 0;
    CHECK(!ns_ready(), "suppressor idle");
    CHECK(ns_isr_word(12345) == 12345, "not running: samples pass");
    ns_request(1);
    (void) ns_poll();
    CHECK(ns_ready(), "started");
    /* noise in (low-passed, like room noise; RNNoise leaves flat white noise mostly alone, as
       upstream does): the first NS_PREFILL out are silence, then the cleaned noise, much quieter */
    double lp = 0;
    for (int i = 0; i < 48000 * 3; i++)
    {
        int32_t x;
        lp += 0.05 * (urand(&seed) - lp);
        x = (int32_t)(lp * 0.08 * 2147483648.0);
        int32_t y = (int32_t) ns_isr_word((uint32_t) x);
        if (i < NS_PREFILL && y != 0) lat_ok = 0;
        if (i > 48000)
        {
            ein += (double) x * x;
            eout += (double) y * y;
            n_out++;
        }
        if ((i % NS_FRAME) == NS_FRAME - 1)
            (void) ns_poll();
    }
    CHECK(lat_ok && !ns_overloaded(), "primed, keeping up");
    CHECK(10 * log10(eout / ein) < -10, "steady noise taken down %.1f dB", 10 * log10(eout / ein));
    CHECK(((ns_status_word(1, 1) >> 2) & 3) == 1 && (ns_status_word(1, 1) & 3) == 3, "status %08x", ns_status_word(1, 1));
    /* frames stop coming: it runs dry and gives up */
    for (int i = 0; i < 48000 * 2; i++)
    {
        (void) ns_isr_word(0);
        if (i < 48000 && (i % NS_FRAME) == NS_FRAME - 1)
            (void) ns_poll();
    }
    (void) ns_poll();
    CHECK(ns_overloaded() && !ns_ready(), "fell behind: overloaded");
    ns_request(0);
    (void) ns_poll();
    ns_request(1);
    (void) ns_poll();
    CHECK(ns_ready() && !ns_overloaded(), "a new start clears it");
    ns_request(0);
    (void) ns_poll();
    (void) n_out;
}

/* ================================================================ games */
static unsigned g_sfx_seen[SFX_COUNT];

static void gt(unsigned went, unsigned down)
{
    int fx;
    game_tick(5, went, down, 0, 0xFFFF, 0);
    while ((fx = game_take_sfx()) != 0)
        if (fx > 0 && fx < SFX_COUNT)
            g_sfx_seen[fx]++;
}

static void test_games(void)
{
    unsigned char rows[GAME_ROWS];
    unsigned b[2];
    int over;

    game_init(12345);
    CHECK(!game_active() && game_id() == GAME_NONE, "games closed");
    game_toggle();
    game_rows(rows);
    CHECK(game_active() && game_id() == GAME_MENU && rows[0] == (0x0F << 1 >> 0 & 0x3E ? rows[0] : 0) && rows[0] != 0,
          "menu up (S: %02x %02x)", rows[0], rows[3]);
    /* snake, left alone, runs into the right wall */
    gt(GK_ACT, GK_ACT);
    gt(0, 0);
    CHECK(game_id() == GAME_SNAKE && g_sfx_seen[SFX_START], "snake started");
    for (int i = 0; i < 600 && !((game_status_word() >> 4) & 1); i++)
        gt(0, 0);
    CHECK((game_status_word() >> 4) & 1, "snake: the wall ends it");
    for (int i = 0; i < 200; i++) gt(0, 0);
    gt(GK_ACT, GK_ACT);
    CHECK(game_id() == GAME_MENU, "PLAY after game over: the menu");
    /* tetris: soft-drop everything until it tops out */
    gt(GK_RIGHT, GK_RIGHT);
    gt(0, 0);
    gt(GK_ACT, GK_ACT);
    over = 0;
    for (int i = 0; i < 40000 && !over; i++)
    {
        unsigned k = GK_DOWN | ((i % 400 == 0) ? GK_ACT : 0) | ((i % 700 < 50) ? GK_LEFT : (i % 700 < 100) ? GK_RIGHT : 0);
        gt(k & ~(GK_DOWN | GK_LEFT | GK_RIGHT) & ((i % 400 == 0) ? ~0u : 0), k);
        over = (game_status_word() >> 4) & 1;
    }
    CHECK(game_id() == GAME_TETRIS && over && g_sfx_seen[SFX_DROP] >= 4, "tetris: pieces drop and stack to the top (%u drops)",
          g_sfx_seen[SFX_DROP]);
    for (int i = 0; i < 200; i++) gt(0, 0);
    gt(GK_ACT, GK_ACT);
    /* pong: a player that follows the ball */
    gt(GK_RIGHT, GK_RIGHT);
    gt(0, 0);
    gt(GK_ACT, GK_ACT);
    over = 0;
    for (int i = 0; i < 200000 && !over; i++)
    {
        int bx = -1, pp = -1;
        unsigned k = 0;
        game_rows(rows);
        for (int y = 1; y < GAME_ROWS - 1; y++)
            for (int x = 0; x < GAME_COLS; x++)
                if (rows[y] & (1u << x)) bx = x;
        for (int x = 0; x < GAME_COLS; x++)
            if (rows[GAME_ROWS - 1] & (1u << x)) { pp = x; break; }
        if (bx >= 0 && pp >= 0)
            k = (bx < pp + 1) ? GK_LEFT : (bx > pp + 1) ? GK_RIGHT : 0;
        gt((i % 8 == 0) ? k : 0, 0);
        over = (game_status_word() >> 4) & 1;
    }
    CHECK(over && ((game_status_word() >> 8) & 0xFFF) >= 25 && g_sfx_seen[SFX_POINT] >= 5,
          "pong: a good player wins (score %u, points %u)", (game_status_word() >> 8) & 0xFFF, g_sfx_seen[SFX_POINT]);
    for (int i = 0; i < 200; i++) gt(0, 0);
    gt(GK_ACT, GK_ACT);
    /* rhythm on its own metronome: a player who hits every note on the tick */
    gt(GK_RIGHT, GK_RIGHT);
    gt(0, 0);
    gt(GK_ACT, GK_ACT);
    over = 0;
    memset(g_sfx_seen, 0, sizeof g_sfx_seen);
    {
        unsigned ticks = 0;
        for (int i = 0; i < 40000 && !over; i++)
        {
            unsigned k = 0;
            if (g_sfx_seen[SFX_TICK] != ticks)
            {
                ticks = g_sfx_seen[SFX_TICK];
                game_rows(rows);
                for (int l = 0; l < 3; l++)
                    if (rows[GAME_ROWS - 1] & (1u << (1 + 2 * l)))
                        k |= (l == 0) ? GK_LEFT : (l == 1) ? GK_ACT : GK_RIGHT;
            }
            gt(k, k);
            over = (game_status_word() >> 4) & 1;
        }
    }
    CHECK(over && g_sfx_seen[SFX_PERFECT] >= 60 && g_sfx_seen[SFX_MISS] <= 2,
          "rhythm: hits on the beat score (%u perfect, %u good, %u missed, score %u)", g_sfx_seen[SFX_PERFECT],
          g_sfx_seen[SFX_GOOD], g_sfx_seen[SFX_MISS], (game_status_word() >> 8) & 0xFFF);
    CHECK(game_take_best(b) && b[0] == GAME_RHYTHM && b[1] >= 300 && ((game_status_word() >> 5) & 1),
          "a new best to keep (%u)", b[1]);
    /* following the music's beat: no metronome clicks once the tracker is sure */
    game_open(GAME_RHYTHM);
    memset(g_sfx_seen, 0, sizeof g_sfx_seen);
    for (int i = 0; i < 2000; i++)
    {
        unsigned t = (unsigned) i * 5, ago = (t + 37) % 500;
        game_tick(5, 0, 0, 500 | (90u << 16), ago, (i % 5) == 0);
        while (game_take_sfx() > 0)
            ;
    }
    {
        int fx, ticks = 0;
        for (int i = 0; i < 400; i++)
        {
            unsigned t = (unsigned)(2000 + i) * 5, ago = (t + 37) % 500;
            game_tick(5, 0, 0, 500 | (90u << 16), ago, (i % 5) == 0);
            while ((fx = game_take_sfx()) != 0)
                if (fx == SFX_TICK) ticks++;
        }
        CHECK(ticks == 0 && game_id() == GAME_RHYTHM, "rhythm follows the music (no clicks: %d)", ticks);
    }
    game_toggle();
    CHECK(!game_active(), "leaving");
    CHECK(game_keys(1u << 3) == GK_UP && game_keys(1u << 4) == GK_DOWN && game_keys(1u << 2) == GK_LEFT
          && game_keys(1u << 1) == GK_RIGHT && game_keys(1u << 0) == GK_ACT, "keys map");
}

void test_34(int *pass, int *fail)
{
    s_p = pass;
    s_f = fail;
    test_char();
    test_conv();
    test_sfx();
    test_beat();
    test_aware();
    test_store_ext();
    test_ir_store();
    test_ns();
    test_games();
}
