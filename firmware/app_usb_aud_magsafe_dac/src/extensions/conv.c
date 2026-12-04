// MagSafe hi-fi DAC, firmware 3.4: the convolution engine (see conv.h for the picture).
//
// Arena layout (complex_float_t slots of CONV_BINS, one per partition):
//
//   [ H: path 0 partitions 0..P-1 | path 1 ... | path S-1 ][ FDL: input L 0..P-1 | input R 0..P-1 ]
//
// While an IR is loading, the FDL half holds the 16-bit taps as they arrive (the staging area);
// the build turns them into the H spectra one path at a time, through a float scratch buffer
// that is the tail's pre-delay line the rest of the time, then clears the FDL.
//
// Threads. The stereo core (conv_frame) writes every frame into the input rings and publishes
// its frame count; the conv thread takes each completed block of 256, convolves it and publishes
// the number of blocks done, tagged with the generation the stereo core started at its last
// restart (a bank switch). The stereo core reads a block's output only when it's done for its own
// generation, so nothing stale ever plays: a late block plays dry instead. If the thread falls
// too far behind to catch up, it asks the stereo core to restart. The controller (dac_ctrl) talks
// to the thread through a request word the thread acknowledges at the top of its loop.
#include <string.h>
#include <math.h>
#include <stdint.h>
#include "board.h"
#include "xcore_compat.h"
#include "xmath/xmath.h"
#include "conv.h"

#define B               CONV_B
#define N               CONV_N
#define RMASK           (CONV_RING - 1)
#define Q27F            (1.0f / 134217728.0f)
#define DONE_NONE       (0xFFFF0000u)       /* generation field no stereo core generation matches */
#define FADE_IN         (256)               /* frames, after the pipeline has filled */

/* late reverb tail: two allpass diffusers, then four delay lines (7.3 - 14.2 ms at 48 kHz) */
#define FDN_LINES       (4)
#define AP_N            (2)
#define AP_G            (0.6f)
#define FDN_BUF         (349 + 467 + 571 + 683 + 142 + 379)
static const unsigned s_fdn_len[FDN_LINES] = {349, 467, 571, 683};
static const unsigned s_ap_len[AP_N] = {142, 379};

/* resampling kernel: Kaiser-windowed sinc, 32 zero crossings a side, 64 table steps per crossing,
   cut off at 0.96 of the lower Nyquist (it lives in the tail's delay lines during a build) */
#define KZ              (32)
#define KOS             (64)
#define KTAB            (KZ * KOS + 2)
#define KAISER_BETA     (8.0f)
#define K_CUT           (0.96f)

#define NWIN            (32)                /* energy envelope windows over the IR */
#define LATE_PER_S      (4)                 /* more late blocks than this in two seconds running, */
                                            /* or two restarts in one: overload */

#define CMD_STOP        (1)                 /* stop using the arena, go to s_next */
#define CMD_BUILD       (2)

typedef struct { uint8_t c, s; } term_t;    /* input channel, path */

/* ---------------------------------------------------------------- memory */
static float              s_arena[CONV_SLOTS * N] DSP_ALIGN8;
static float              s_prev[2][B] DSP_ALIGN8;
static complex_float_t    s_acc[CONV_BINS] DSP_ALIGN8;
static float              s_pd[CONV_MAX_TAPS];          /* tail pre-delay; build scratch */
static float              s_fdn[FDN_BUF];               /* tail lines; resampling kernel */
static volatile float     g_cin[2][CONV_RING];
static volatile float     g_cout[2][CONV_RING];

/* ---------------------------------------------------------------- controller <-> thread */
static volatile int       s_state = CONV_ST_OFF;
static volatile int       s_kind = CONV_KIND_NONE;
static volatile unsigned  s_req = 0, s_ack = 0, s_cmd = 0;
static volatile int       s_next = CONV_ST_OFF;
static volatile int       s_alive = 0;
/* the load being received */
static unsigned           s_paths = 0, s_fs_ir = 0, s_fs = 0, s_send = 0, s_rx = 0;
static int                s_gain_cdb = 0;
/* the engine as built */
static unsigned           s_P = 0, s_S = 0, s_L = 0, s_nterm = 0;
static term_t             s_term[2][2];
static volatile unsigned  s_built_fs = 0;
static volatile int       s_norm_cdb = 0;
static volatile unsigned  s_rt60_10ms = 0;
static volatile unsigned  s_load_pct = 0;
static unsigned           s_period_ticks = 1;

/* ---------------------------------------------------------------- stereo core <-> thread */
static unsigned           c_w = 0, c_gen = 0;           /* stereo core's own */
static volatile unsigned  g_wpub = 0, g_gen = 0;
static volatile unsigned  g_done = DONE_NONE;
static volatile unsigned  g_resync = 0;
static volatile unsigned  s_late = 0;
static volatile unsigned  g_frames = 0;                 /* frames through conv_frame, never reset */

/* ---------------------------------------------------------------- thread's own */
static unsigned           t_gen = 0xFFFFFFFFu, t_k = 0, t_fpos = 0;
static unsigned           t_fchk = 0, t_late_chk = 0, t_load_pk = 0, t_resyncs = 0, t_rs_chk = 0, t_strikes = 0;
/* tail */
static int                s_tail = 0;
static unsigned           s_tail_d = 0, t_pdw = 0;
static float              s_tail_g = 0.0f, s_fdn_g[FDN_LINES], s_fdn_damp[FDN_LINES];
static unsigned           t_fbase[FDN_LINES], t_fpos_l[FDN_LINES], t_abase[AP_N], t_apos[AP_N];
static float              t_fz[FDN_LINES];

static inline complex_float_t *slot(unsigned i)
{
    return (complex_float_t *) &s_arena[i * N];
}

static inline int32_t f2q27(float v)
{
    float s = v * 134217728.0f;
    if (s >= 2147483520.0f) return INT32_MAX;
    if (s <= -2147483648.0f) return INT32_MIN;
    return (int32_t) s;
}

static unsigned paths_for(unsigned kind)
{
    return (kind == CONV_KIND_ROOM4) ? 4 : (kind == CONV_KIND_EQ2 || kind == CONV_KIND_ROOM_SYM) ? 2 : 0;
}

unsigned conv_caps(unsigned kind)
{
    unsigned s = paths_for(kind);
    return s ? (CONV_SLOTS / (s + 2)) * B : 0;
}

/* ================================================================ stereo core */
void conv_restart(void)
{
    g_wpub = 0;
    c_w = 0;
    g_resync = 0;
    c_gen = (c_gen + 1) & 0x7FFF;
    g_gen = c_gen;
}

void conv_frame(int32_t *l, int32_t *r)
{
    unsigned w = c_w, p = w & RMASK;

    if (g_resync)
    {
        conv_restart();
        w = 0;
        p = 0;
    }
    g_cin[0][p] = (float) *l * Q27F;
    g_cin[1][p] = (float) *r * Q27F;
    c_w = w + 1;
    g_wpub = w + 1;
    g_frames++;
    if (w < CONV_LAT)
    {
        *l = *r = 0;                            /* the pipeline filling */
        return;
    }
    {
        unsigned idx = w - CONV_LAT, q = idx & RMASK, bi = idx >> 8;
        unsigned dw = g_done;
        float yl, yr;
        int ready = (dw >> 16) == c_gen && (int16_t)((dw & 0xFFFFu) - ((bi + 1) & 0xFFFFu)) >= 0;
        if (ready)
        {
            yl = g_cout[0][q];
            yr = g_cout[1][q];
        }
        else
        {
            yl = g_cin[0][q];                   /* late: this block plays dry */
            yr = g_cin[1][q];
            if ((idx & (B - 1)) == 0 && s_state == CONV_ST_READY)
                s_late++;
        }
        if (idx < FADE_IN)
        {
            float g = (float) idx * (1.0f / FADE_IN);
            yl *= g;
            yr *= g;
        }
        *l = f2q27(yl);
        *r = f2q27(yr);
    }
}

/* ================================================================ the tail */
static void fdn_clear(void)
{
    unsigned base = 0;
    memset(s_fdn, 0, sizeof s_fdn);
    for (int i = 0; i < FDN_LINES; i++)
    {
        t_fbase[i] = base;
        t_fpos_l[i] = 0;
        t_fz[i] = 0.0f;
        base += s_fdn_len[i];
    }
    for (int i = 0; i < AP_N; i++)
    {
        t_abase[i] = base;
        t_apos[i] = 0;
        base += s_ap_len[i];
    }
}

/* one sample: the diffusers (Schroeder allpasses), then four damped lines and a 4 x 4 Hadamard
   matrix (as the speakers simulation's room) */
static inline void fdn_step(float rin, float *tl, float *tr)
{
    float o[FDN_LINES];
    for (int i = 0; i < AP_N; i++)
    {
        float *v = &s_fdn[t_abase[i] + t_apos[i]];
        float d = *v, x = rin + AP_G * d;
        *v = x;
        rin = d - AP_G * x;
        if (++t_apos[i] >= s_ap_len[i])
            t_apos[i] = 0;
    }
    for (int i = 0; i < FDN_LINES; i++)
    {
        float y = s_fdn[t_fbase[i] + t_fpos_l[i]];
        t_fz[i] += s_fdn_damp[i] * (y - t_fz[i]);
        o[i] = t_fz[i] * s_fdn_g[i];
    }
    {
        float h0 = 0.5f * (o[0] + o[1] + o[2] + o[3]);
        float h1 = 0.5f * (o[0] - o[1] + o[2] - o[3]);
        float h2 = 0.5f * (o[0] + o[1] - o[2] - o[3]);
        float h3 = 0.5f * (o[0] - o[1] - o[2] + o[3]);
        s_fdn[t_fbase[0] + t_fpos_l[0]] = h0 + 0.5f * rin;
        s_fdn[t_fbase[1] + t_fpos_l[1]] = h1 - 0.5f * rin;
        s_fdn[t_fbase[2] + t_fpos_l[2]] = h2 + 0.5f * rin;
        s_fdn[t_fbase[3] + t_fpos_l[3]] = h3 - 0.5f * rin;
    }
    for (int i = 0; i < FDN_LINES; i++)
        if (++t_fpos_l[i] >= s_fdn_len[i])
            t_fpos_l[i] = 0;
    *tl = t_fz[0] - t_fz[2];
    *tr = t_fz[1] - t_fz[3];
}

static void tail_block(unsigned q)
{
    for (unsigned n = 0; n < B; n++)
    {
        /* 0.6: between right for mono (0.5) and for unrelated channels (0.71) */
        float m = 0.6f * (g_cin[0][q + n] + g_cin[1][q + n]), tl, tr;
        unsigned rp = (t_pdw >= s_tail_d) ? t_pdw - s_tail_d : t_pdw + CONV_MAX_TAPS - s_tail_d;
        float rin = s_pd[rp];
        s_pd[t_pdw] = m;
        t_pdw = (t_pdw + 1 >= CONV_MAX_TAPS) ? 0 : t_pdw + 1;
        fdn_step(rin, &tl, &tr);
        g_cout[0][q + n] += s_tail_g * tl;
        g_cout[1][q + n] += s_tail_g * tr;
    }
}

/* ================================================================ one block */
static void process_block(unsigned k)
{
    const unsigned P = s_P, S = s_S, q = (k << 8) & RMASK;

    for (unsigned c = 0; c < 2; c++)
    {
        float *x = (float *) slot(S * P + c * P + t_fpos);
        memcpy(x, s_prev[c], B * sizeof(float));
        for (unsigned n = 0; n < B; n++)
        {
            float v = g_cin[c][q + n];
            x[B + n] = v;
            s_prev[c][n] = v;
        }
        (void) fft_f32_forward(x, N);
    }
    for (unsigned o = 0; o < 2; o++)
    {
        float *y;
        memset(s_acc, 0, sizeof s_acc);
        for (unsigned t = 0; t < s_nterm; t++)
        {
            const complex_float_t *X0 = slot(S * P + s_term[o][t].c * P);
            const complex_float_t *H = slot(s_term[o][t].s * P);
            unsigned f = t_fpos;
            for (unsigned j = 0; j < P; j++)
            {
                const complex_float_t *X = X0 + f * CONV_BINS;
                s_acc[0].re += X[0].re * H[0].re;           /* DC and Nyquist share bin 0 */
                s_acc[0].im += X[0].im * H[0].im;
                vect_complex_f32_macc(&s_acc[1], &X[1], &H[1], CONV_BINS - 1);
                H += CONV_BINS;
                f = f ? f - 1 : P - 1;
            }
        }
        y = fft_f32_inverse(s_acc, N);
        for (unsigned n = 0; n < B; n++)
            g_cout[o][q + n] = y[B + n];
    }
    if (s_tail)
        tail_block(q);
    t_fpos = (t_fpos + 1 >= P) ? 0 : t_fpos + 1;
}

static void run_reset(void)
{
    memset(slot(s_S * s_P), 0, 2 * s_P * CONV_BINS * sizeof(complex_float_t));
    memset(s_prev, 0, sizeof s_prev);
    memset(s_pd, 0, sizeof s_pd);
    fdn_clear();
    t_pdw = 0;
    t_fpos = 0;
}

/* ================================================================ the build */
static float bessel_i0(float x)
{
    float s = 1.0f, t = 1.0f, h = 0.25f * x * x;
    for (int k = 1; k < 40; k++)
    {
        t *= h / (float)(k * k);
        s += t;
        if (t < 1e-9f * s)
            break;
    }
    return s;
}

static void make_kernel(float *tab)
{
    float i0b = bessel_i0(KAISER_BETA);
    for (int i = 0; i < KTAB; i++)
    {
        float x = (float) i / (float) KOS, u = x / (float) KZ, v;
        if (u >= 1.0f)
        {
            tab[i] = 0.0f;
            continue;
        }
        v = (i == 0) ? 1.0f : sinf(3.14159265f * x) / (3.14159265f * x);
        tab[i] = v * bessel_i0(KAISER_BETA * sqrtf(1.0f - u * u)) / i0b;
    }
}

/* one path from the 16-bit staging into out[0 .. L-1], at the stream rate. Resampled IRs start
   half a kernel early (well under a millisecond), so the interpolation of their first taps isn't cut
   short: that would leave images (or aliases) near the old Nyquist at only -45 dB */
static void resample(const int16_t *stg, unsigned s, unsigned n_ir, float *out, unsigned L, const float *tab)
{
    const unsigned np = s_paths, fs = s_fs, fs_ir = s_fs_ir;
    const float k16 = 1.0f / 32768.0f;
    float r, sx, hw, gain;
    int i0;
    unsigned rem = 0;

    if (fs_ir == fs)
    {
        for (unsigned n = 0; n < L; n++)
            out[n] = (n < n_ir) ? (float) stg[n * np + s] * k16 : 0.0f;
        return;
    }
    r = (float) fs_ir / (float) fs;
    sx = K_CUT * ((r > 1.0f) ? 1.0f / r : 1.0f);    /* kernel units per IR sample */
    hw = (float) KZ / sx;                           /* half-width, IR samples */
    gain = K_CUT * ((r > 1.0f) ? k16 : r * k16);    /* r for the sample spacing, the cut-off's area */
    i0 = -(int) ceilf(hw);                          /* t = n fs_ir / fs - ceil(hw), kept exact */
    for (unsigned n = 0; n < L; n++)
    {
        float fr = (float) rem / (float) fs, acc = 0.0f;
        int lo = i0 - (int) hw, hi = i0 + (int) hw + 1;
        if (lo < 0) lo = 0;
        if (hi > (int) n_ir - 1) hi = (int) n_ir - 1;
        for (int m = lo; m <= hi; m++)
        {
            float d = fabsf((float)(i0 - m) + fr) * sx * (float) KOS;
            unsigned xi = (unsigned) d;
            float f, kv;
            if (xi >= KZ * KOS)
                continue;
            f = d - (float) xi;
            kv = tab[xi] + f * (tab[xi + 1] - tab[xi]);
            acc += (float) stg[(unsigned) m * np + s] * kv;
        }
        out[n] = acc * gain;
        rem += fs_ir;
        while (rem >= fs)
        {
            rem -= fs;
            i0++;
        }
    }
}

/* which ears path s reaches: bit 0 left, bit 1 right */
static unsigned ears_of(unsigned s)
{
    switch (s_kind)
    {
        case CONV_KIND_EQ2:      return s ? 2 : 1;
        case CONV_KIND_ROOM_SYM: return 3;
        default:                 return (s & 1) ? 2 : 1;    /* LL LR RL RR: second letter the ear */
    }
}

static void set_terms(void)
{
    switch (s_kind)
    {
        case CONV_KIND_EQ2:
            s_nterm = 1;
            s_term[0][0] = (term_t){0, 0};
            s_term[1][0] = (term_t){1, 1};
            break;
        case CONV_KIND_ROOM_SYM:                /* path 0 ipsilateral, 1 contralateral */
            s_nterm = 2;
            s_term[0][0] = (term_t){0, 0};
            s_term[0][1] = (term_t){1, 1};
            s_term[1][0] = (term_t){1, 0};
            s_term[1][1] = (term_t){0, 1};
            break;
        default:                                /* LL LR RL RR */
            s_nterm = 2;
            s_term[0][0] = (term_t){0, 0};
            s_term[0][1] = (term_t){1, 2};
            s_term[1][0] = (term_t){0, 1};
            s_term[1][1] = (term_t){1, 3};
            break;
    }
}

/* the full IR's response at f = k fs / N, from its partitions: sum_j (-1)^(kj) H_j[k] */
static complex_float_t full_bin(unsigned s, unsigned k)
{
    complex_float_t a = {0.0f, 0.0f};
    const complex_float_t *H = slot(s * s_P);
    for (unsigned j = 0; j < s_P; j++, H += CONV_BINS)
    {
        float sg = ((k & j) & 1) ? -1.0f : 1.0f;
        if (k == 0)
            a.re += H[0].re;
        else if (k == CONV_BINS)
            a.re += H[0].im;                    /* (-1)^(256 j) = 1 */
        else
        {
            a.re += sg * H[k].re;
            a.im += sg * H[k].im;
        }
    }
    return a;
}

static inline float cabs2(complex_float_t a) { return a.re * a.re + a.im * a.im; }

/* scale so the loudest frequency is 1 dB under full scale; returns the gain, 0 if the IR is empty */
static float normalize(int *norm_cdb)
{
    float pk2 = 0.0f, pw = 0.0f, g;
    unsigned pw_n = 0;
    unsigned k_lo = (200u * N + s_fs / 2) / s_fs, k_hi = (4000u * N + s_fs / 2) / s_fs;

    for (unsigned k = 0; k <= CONV_BINS; k++)
    {
        complex_float_t F[4];
        for (unsigned s = 0; s < s_S; s++)
            F[s] = full_bin(s, k);
        for (unsigned o = 0; o < 2; o++)
        {
            complex_float_t a, b, sum, dif;
            float m2;
            if (s_kind == CONV_KIND_EQ2)
            {
                m2 = cabs2(F[o]);
                if (m2 > pk2) pk2 = m2;
                continue;
            }
            a = F[s_term[o][0].s];
            b = F[s_term[o][1].s];
            sum.re = a.re + b.re; sum.im = a.im + b.im;
            dif.re = a.re - b.re; dif.im = a.im - b.im;
            m2 = cabs2(sum);
            if (cabs2(dif) > m2) m2 = cabs2(dif);
            if (m2 > pk2) pk2 = m2;
            if (k >= k_lo && k <= k_hi)
            {
                pw += cabs2(a) + cabs2(b);
                pw_n++;
            }
        }
    }
    if (pk2 < 1e-12f)
        return 0.0f;
    g = 0.891251f / sqrtf(pk2);                 /* -1 dB */
    if (g > 15.8489f) g = 15.8489f;             /* +24 dB at most */
    if (g < 0.01f) g = 0.01f;                   /* -40 dB */
    {
        float *h = s_arena;
        for (unsigned i = 0; i < s_S * s_P * N; i++)
            h[i] *= g;
    }
    if (s_kind == CONV_KIND_EQ2 || pw_n == 0 || pw <= 0.0f)
        *norm_cdb = (int) lrintf(2000.0f * log10f(g)) - s_gain_cdb;
    else
        *norm_cdb = (int) lrintf(2000.0f * log10f(g) + 1000.0f * log10f(pw / (float) pw_n));
    return g;
}

/* the decay of an energy envelope over windows w0..w1, dB per sample (0 if it doesn't fit) */
static float env_slope(const float e[NWIN], unsigned w0, unsigned w1, unsigned wn, float epk)
{
    float sx = 0.0f, sy = 0.0f, sxx = 0.0f, sxy = 0.0f;
    unsigned n = 0;
    for (unsigned w = w0; w <= w1; w++)
    {
        float x = ((float) w + 0.5f) * (float) wn, y;
        if (e[w] < epk * 1e-9f)
            continue;                           /* 90 dB down: the IR has run out */
        y = 10.0f * log10f(e[w]);
        sx += x; sy += y; sxx += x * x; sxy += x * y;
        n++;
    }
    if (n < 4)
        return 0.0f;
    return ((float) n * sxy - sx * sy) / ((float) n * sxx - sx * sx);
}

/* the late tail for a room: decay from the IR's energy envelope (and the treble's, from its first
   difference, for the damping), level matched at the fade */
static void tail_setup(float env[2][NWIN], float env_hf[2][NWIN], unsigned F, float g)
{
    const unsigned L = s_L, wn = L / NWIN, w0 = NWIN / 4, w1 = (L - F) / wn - 1;
    const float fs = (float) s_fs;
    float e[NWIN], eh[NWIN], epk = 1e-30f, ehpk = 1e-30f, a, ah, alpha, rt, a2, p0, ed, dsum, cur;
    unsigned dmin = s_fdn_len[0], dmax = s_fdn_len[FDN_LINES - 1];

    s_tail = 0;
    s_rt60_10ms = 0;
    if (s_kind == CONV_KIND_EQ2 || w1 <= w0 + 3)
        return;
    for (unsigned w = 0; w < NWIN; w++)
    {
        e[w] = 0.5f * (env[0][w] + env[1][w]);
        eh[w] = 0.5f * (env_hf[0][w] + env_hf[1][w]);
        if (e[w] > epk) epk = e[w];
        if (eh[w] > ehpk) ehpk = eh[w];
    }
    a = env_slope(e, w0, w1, wn, epk);                                  /* dB per sample */
    if (!(a < 0.0f))
        return;
    /* treble decay against the whole: the damping's share (1 = none) */
    ah = env_slope(eh, w0, w1, wn, ehpk);
    alpha = (ah < a) ? a / ah : 1.0f;
    if (alpha < 0.25f) alpha = 0.25f;
    a2 = 0.5f * (e[w1 - 1] + e[w1]) / (float) wn;                     /* power per sample ... */
    if (10.0f * log10f(a2 * (float) wn / epk + 1e-30f) < -55.0f)
        return;                                                         /* decayed already */
    a2 *= g * g * powf(10.0f, 0.1f * a * (float) wn);                  /* ... scaled, at the fade */
    rt = -60.0f / a / fs;
    if (rt < 0.05f) rt = 0.05f;
    if (rt > 4.0f) rt = 4.0f;
    for (int i = 0; i < FDN_LINES; i++)
    {
        /* each line: the decay at DC from rt, at Nyquist from rt * alpha, through a one-pole
           low-pass of unity DC gain (Jot's absorbent filter) */
        float r = powf(10.0f, -3.0f * (float) s_fdn_len[i] * (1.0f / alpha - 1.0f) / (rt * fs));
        s_fdn_g[i] = powf(10.0f, -3.0f * (float) s_fdn_len[i] / (rt * fs));
        s_fdn_damp[i] = 1.0f - (1.0f - r) / (1.0f + r);
    }
    s_tail_d = L - F - dmin;

    /* the network's own power, from its impulse response, corrected for the decay */
    fdn_clear();
    ed = expf(-13.8155f / (rt * fs));
    p0 = 0.0f;
    dsum = 0.0f;
    cur = 1.0f;
    for (unsigned t = 0; t < 6 * dmax; t++)
    {
        float tl, tr;
        fdn_step(t == 0 ? 1.0f : 0.0f, &tl, &tr);
        if (t >= 2 * dmax)
        {
            p0 += 0.5f * (tl * tl + tr * tr);
            dsum += cur;
        }
        cur *= ed;
    }
    fdn_clear();
    if (dsum <= 0.0f || p0 <= 1e-20f)
        return;
    p0 /= dsum;
    /* match at the start of the fade: the network has run dmin samples since its input */
    s_tail_g = sqrtf(a2 / (p0 * expf(-13.8155f * (float) dmin / (rt * fs))));
    s_rt60_10ms = (unsigned) lrintf(rt * 100.0f);
    s_tail = 1;
}

static int build(unsigned req)
{
    const unsigned P = s_P, S = s_S, L = P * B;
    const unsigned F = (s_kind == CONV_KIND_EQ2) ? L / 16 : L / 8, wn = L / NWIN;
    const int16_t *stg = (const int16_t *) slot(S * P);
    unsigned n_ir = s_rx / s_paths;
    float env[2][NWIN], env_hf[2][NWIN], g;
    int norm = 0;

    if (n_ir > s_send)
        n_ir = s_send;
    s_L = L;
    s_tail = 0;
    if (n_ir == 0)
        return 0;
    if (s_fs_ir != s_fs)
        make_kernel(s_fdn);
    memset(env, 0, sizeof env);
    memset(env_hf, 0, sizeof env_hf);
    for (unsigned s = 0; s < S; s++)
    {
        unsigned ears = ears_of(s);
        if (s_req != req)
            return -1;                          /* a new load is on its way into the staging */
        resample(stg, s, n_ir, s_pd, L, s_fdn);
        for (unsigned w = 0; w < NWIN; w++)
        {
            float acc = 0.0f, ahf = 0.0f;
            for (unsigned i = 0; i < wn; i++)
            {
                unsigned k = w * wn + i;
                float d = s_pd[k] - ((k > 0) ? s_pd[k - 1] : 0.0f);
                acc += s_pd[k] * s_pd[k];
                ahf += d * d;
            }
            if (ears & 1) { env[0][w] += acc; env_hf[0][w] += ahf; }
            if (ears & 2) { env[1][w] += acc; env_hf[1][w] += ahf; }
        }
        for (unsigned i = 0; i < F; i++)
            s_pd[L - F + i] *= 0.5f * (1.0f + cosf(3.14159265f * ((float) i + 0.5f) / (float) F));
        for (unsigned j = 0; j < P; j++)
        {
            float *h = (float *) slot(s * P + j);
            memcpy(h, &s_pd[j * B], B * sizeof(float));
            memset(&h[B], 0, B * sizeof(float));
            (void) fft_f32_forward(h, N);
        }
    }
    if (s_req != req)
        return -1;
    g = normalize(&norm);
    if (g <= 0.0f)
        return 0;
    s_norm_cdb = norm;
    tail_setup(env, env_hf, F, g);
    run_reset();
    s_period_ticks = (unsigned)((uint64_t) B * 100000000u / s_fs);
    s_built_fs = s_fs;
    return 1;
}

/* ================================================================ the thread */
static void service(void)
{
    unsigned r = s_req;
    if (r == s_ack)
        return;
    g_done = DONE_NONE;
    if (s_cmd == CMD_BUILD)
    {
        int ok;
        s_state = CONV_ST_BUILDING;
        ok = build(r);
        if (s_req == r && ok >= 0)                         /* nothing newer came in meanwhile */
        {
            t_gen = 0xFFFFFFFFu;                /* sync at the stereo core's next restart */
            t_late_chk = s_late;
            t_fchk = g_frames;
            t_rs_chk = t_resyncs;
            t_strikes = 0;
            t_load_pk = 0;
            s_load_pct = 0;
            s_state = ok ? CONV_ST_READY : CONV_ST_OFF;
            if (!ok)
                s_kind = CONV_KIND_NONE;
        }
    }
    else
        s_state = s_next;
    s_ack = r;
}

int conv_poll(void)
{
    unsigned gen, w, ahead, t0, dt, f;

    service();
    if (s_state != CONV_ST_READY)
        return 0;
    f = g_frames;
    if (f - t_fchk >= s_built_fs)
    {
        /* once a second of stream through the engine: the load, and whether the blocks keep up */
        unsigned late = s_late;
        s_load_pct = t_load_pk;
        t_load_pk = 0;
        t_strikes = (late - t_late_chk > LATE_PER_S) ? t_strikes + 1 : 0;
        if (t_strikes >= 2 || t_resyncs - t_rs_chk >= 2)
        {
            g_done = DONE_NONE;
            s_state = CONV_ST_OVERLOAD;
            return 0;
        }
        t_late_chk = late;
        t_rs_chk = t_resyncs;
        t_fchk = f;
    }
    gen = g_gen;
    if (gen != t_gen)
    {
        w = g_wpub;
        if (w > CONV_LAT - B)
        {
            /* mid-stream (or the restart got away from us): have the stereo core start again */
            g_done = DONE_NONE;
            g_resync = 1;
            return 0;
        }
        t_gen = gen;
        t_k = 0;
        run_reset();
        g_done = gen << 16;
        return 1;
    }
    w = g_wpub;
    ahead = w - (t_k << 8);
    if (ahead < B || ahead >= 0x80000000u)
        return 0;
    if (ahead > CONV_LAT)
    {
        /* the input for this block is about to be overwritten: no catching up, start again */
        g_done = DONE_NONE;
        t_gen = 0xFFFFFFFFu;
        g_resync = 1;
        t_resyncs++;
        return 0;
    }
    t0 = get_reference_time();
    process_block(t_k);
    t_k++;
    g_done = (gen << 16) | (t_k & 0xFFFFu);
    dt = get_reference_time() - t0;
    {
        unsigned pct = (unsigned)((uint64_t) dt * 100u / s_period_ticks);
        if (pct > t_load_pk) t_load_pk = pct;
    }
    return 1;
}

void dsp_conv_task(void)
{
    hwtimer_t t = hwtimer_alloc();
    s_alive = 1;
    while (1)
    {
        if (!conv_poll())
            (void) hwtimer_wait_until(t, hwtimer_get_time(t) + 2000);  /* 20 us */
    }
}

/* ================================================================ controller */
static void request(unsigned cmd, int next, int wait)
{
    s_cmd = cmd;
    s_next = next;
    s_req = s_req + 1;
    if (!s_alive)
    {
        service();                              /* host tests: no thread */
        return;
    }
    if (wait)
    {
        uint32_t t0 = get_reference_time();
        while (s_ack != s_req && get_reference_time() - t0 < 200000000u)   /* 2 s: a build takes a while */
            ;
    }
}

unsigned conv_load_begin(unsigned kind, unsigned paths, unsigned taps_ir, unsigned fs_ir, unsigned fs,
                         int gain_cdb)
{
    unsigned S = paths_for(kind), P, L, need, cap;

    request(CMD_STOP, CONV_ST_LOADING, 1);
    if (S == 0 || paths != S || taps_ir == 0 || fs_ir < 8000 || fs_ir > 384000 || fs < 8000)
    {
        request(CMD_STOP, CONV_ST_OFF, 1);
        s_kind = CONV_KIND_NONE;
        return 0;
    }
    s_kind = (int) kind;
    if (fs > CONV_MAX_FS)
    {
        request(CMD_STOP, CONV_ST_RATE, 1);
        return 0;
    }
    P = CONV_SLOTS / (S + 2);
    L = P * B;
    s_P = P;
    s_S = S;
    s_L = L;
    s_paths = paths;
    s_fs_ir = fs_ir;
    s_fs = fs;
    s_gain_cdb = gain_cdb;
    set_terms();
    need = (unsigned)(((uint64_t) L * fs_ir + fs - 1) / fs);
    if (fs_ir != fs)
        need += KZ * ((fs_ir > fs) ? (fs_ir + fs - 1) / fs : 1) + 2;
    cap = (2 * P * CONV_BINS * (unsigned) sizeof(complex_float_t)) / (2 * paths);
    s_send = taps_ir;
    if (s_send > need) s_send = need;
    if (s_send > cap) s_send = cap;
    s_rx = 0;
    return s_send;
}

void conv_load_data(unsigned w[], unsigned n)
{
    int16_t *stg = (int16_t *) slot(s_S * s_P);
    unsigned max = s_send * s_paths;
    if (s_state != CONV_ST_LOADING)
        return;
    for (unsigned i = 0; i < n; i++)
    {
        if (s_rx < max) stg[s_rx++] = (int16_t)(w[i] & 0xFFFFu);
        if (s_rx < max) stg[s_rx++] = (int16_t)(w[i] >> 16);
    }
}

void conv_load_end(void)
{
    if (s_state != CONV_ST_LOADING)
        return;
    request(CMD_BUILD, CONV_ST_BUILDING, 0);
}

void conv_unload(void)
{
    request(CMD_STOP, CONV_ST_OFF, 1);
    s_kind = CONV_KIND_NONE;
}

int conv_rate(unsigned fs)
{
    int st = s_state;
    if (s_kind == CONV_KIND_NONE || st == CONV_ST_OFF || st == CONV_ST_LOADING || st == CONV_ST_BUILDING)
        return 0;
    if (s_built_fs == fs && (st == CONV_ST_READY || st == CONV_ST_OVERLOAD))
        return 0;
    if (fs > CONV_MAX_FS)
    {
        if (st != CONV_ST_RATE)
            request(CMD_STOP, CONV_ST_RATE, 1);
        return 0;
    }
    if (st != CONV_ST_STALE)
        request(CMD_STOP, CONV_ST_STALE, 1);
    return 1;
}

int      conv_state(void)       { return s_state; }
int      conv_kind(void)        { return s_kind; }
int      conv_ready_for(unsigned fs) { return s_state == CONV_ST_READY && s_built_fs == fs; }
int      conv_norm_cdb(void)    { return s_state == CONV_ST_READY ? s_norm_cdb : 0; }
unsigned conv_built_fs(void)    { return s_built_fs; }

unsigned conv_status_word(void)
{
    unsigned late = s_late;
    return ((unsigned) s_state & 0xF) | (((unsigned) s_kind & 0xF) << 4) | ((s_P & 0xFF) << 8)
         | ((s_load_pct > 255 ? 255 : s_load_pct) << 16) | ((late > 255 ? 255 : late) << 24);
}

unsigned conv_info_word(void)
{
    unsigned khz = (s_built_fs + 500) / 1000;
    return (s_L & 0xFFFF) | ((s_rt60_10ms & 0x1FF) << 16) | ((khz & 0x7F) << 25);
}
