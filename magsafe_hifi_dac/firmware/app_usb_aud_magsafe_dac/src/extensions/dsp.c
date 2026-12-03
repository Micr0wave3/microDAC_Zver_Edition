// MagSafe hi-fi DAC, firmware 2.5: the audio threads on tile 1 (see dsp.h for the picture).
//
// lib_xua calls UserBufferManagement() once per sample frame from the audio hub (I2S) thread.
// The hub does only cheap things itself: silence and DoP detection, the bit-depth and oscillator
// meters, and one word in / one word out to each DSP core. The cores are pipelined: each one
// hands on the result of the previous frame before it computes the new one, so the hub never
// waits for arithmetic, only for the channel hops. The processed path runs two frames behind.
//
// Samples are 32-bit (Q31) from USB. The DSP cores work in lib_audio_dsp's Q27 format (4 bits of
// headroom) and the stereo core converts back to Q31 with saturation.
//
// Bank changes: the controller designs a new bank into the one not in use and asks for it. The
// hub fades out over 256 frames, switches the cores to the new bank (they clear their filter
// state when they see the change), outputs silence for 4 frames while the pipeline flushes, and
// fades back in. With DoP the hub always passes the raw samples, untouched.
#include <string.h>
#include <math.h>
#include "board.h"
#include "profile.h"
#include "dsp_internal.h"

#if XSCOPE_PROBES && defined(__xcore__)
#include <xscope.h>
#endif

#define Q30_ONE             (1 << 30)
#define FADE_FRAMES     (256)
#define FLUSH_FRAMES    (4)

/* ---------------------------------------------------------------- shared state */
dsp_bank_t              g_dsp_bank[2];
volatile int            g_dsp_req = -1;
volatile int            g_dsp_cur = -1;
volatile int            g_dsp_bank_sel = -1;
volatile unsigned       g_dsp_fs = 0;
volatile unsigned       g_dsp_designed_fs = 0;

volatile unsigned       g_loud_seq = 0;
q2_30                   g_loud_coeffs[2][8] DSP_ALIGN8;
volatile left_shift_t   g_loud_lsh[2];
volatile int32_t        g_lim_thr = INT32_MAX;
volatile int32_t        g_agc_thr = INT32_MAX;
volatile uint32_t       g_gen_inc = 0;
volatile int32_t        g_gen_amp = 0;
volatile unsigned       g_gen_ch = 3;
volatile unsigned       g_gen_fs = 48000;

volatile int32_t        g_ring[RING_LEN];
volatile unsigned       g_ring_w = 0;
volatile float          g_spl_offset_db = -1000.0f;
volatile int            g_spectrum_on = 0;
volatile int            g_display_on = 0;

/* hub -> controller */
static volatile unsigned s_silent = 0;
static volatile int      s_dop = 0;
static volatile unsigned s_bits = 0;
static volatile int      s_ppm_c = 0;
static volatile int      s_fade = 0;

/* stages -> controller */
static volatile unsigned s_ticks[3];
static volatile uint32_t s_peak[2];
static volatile unsigned s_clips = 0;
static volatile int32_t  s_gain_lim = INT32_MAX, s_gain_agc = INT32_MAX, s_gain_comp = INT32_MAX;

/* analyser -> controller */
static volatile int      s_spl_cdb = -100000;
static volatile float    s_dose = 0.0f;
static volatile unsigned s_play_s = 0;
static volatile unsigned s_ana_pct = 0;
static volatile int      s_spec[DSP_N_OCTAVES];
static volatile int      s_disp[DSP_N_OCTAVES] = {-100000, -100000, -100000, -100000, -100000,
                                                 -100000, -100000, -100000, -100000, -100000};
static volatile unsigned s_disp_seq = 0;

/* the dsp_cfg_t the current request was designed from */
static dsp_cfg_t        s_last_cfg;
static int              s_have_cfg = 0;

/* ---------------------------------------------------------------- small fixed-point helpers */
static inline int32_t sat32(int64_t v)
{
    if (v > INT32_MAX) return INT32_MAX;
    if (v < INT32_MIN) return INT32_MIN;
    return (int32_t) v;
}

static inline int32_t mulq30(int32_t a, int32_t b)
{
    return sat32(((int64_t) a * b + (1 << 29)) >> 30);
}

static inline int32_t mulq31(int32_t a, int32_t b)
{
    return sat32(((int64_t) a * b + (1 << 30)) >> 31);
}

static inline uint32_t uabs(int32_t v)
{
    return (v < 0) ? (uint32_t)(-(int64_t) v) : (uint32_t) v;
}

static inline void note_ticks(unsigned idx, uint32_t t0)
{
    unsigned d = get_reference_time() - t0;
    if (d > s_ticks[idx])
        s_ticks[idx] = d;
}

/* ---------------------------------------------------------------- hub (audio thread) */
static chanend_t s_c_l, s_c_r, s_c_ret;
static volatile int s_registered = 0;

void dsp_hub_register(chanend_t to_eq_l, chanend_t to_eq_r, chanend_t from_st)
{
    s_c_l = to_eq_l;
    s_c_r = to_eq_r;
    s_c_ret = from_st;
    s_registered = 1;
}

/* rev 3.0 headset: ADC slot 0 (left) = mic, slot 1 (right) = remote sense; the USB input is
 * channel 0 only (NUM_USB_CHAN_IN 1). The ADC's own high-pass is all-pass, so the remote's DC
 * reaches channel 1; the mic's DC is removed here (one-pole, about 7 Hz at 44.1 kHz). */
#define MIC_DC_SHIFT        (10)
#define MIC_RAMP_STEP       (1 << 7)        /* gate ramp: Q15 full scale in 256 frames */
#define REM_AVG_LOG2        (8)
static volatile int      s_mic_want = 0;
static volatile unsigned s_mic_peak = 0;
static volatile int      s_rem_avg = 0;
static volatile unsigned s_rem_seq = 0;
static int64_t  h_mic_dc = 0;               /* Q(MIC_DC_SHIFT) */
static int      h_mic_g = 0;                /* Q15 */
static int64_t  h_rem_acc = 0;
static unsigned h_rem_n = 0;

static inline void headset_frame(unsigned io[])
{
    int32_t x = (int32_t) io[0], y;
    int64_t v;
    unsigned a;
    /* remote sense */
    h_rem_acc += ((int32_t) io[1]) >> 8;
    if (++h_rem_n >= (1u << REM_AVG_LOG2))
    {
        s_rem_avg = (int) (h_rem_acc >> REM_AVG_LOG2);
        s_rem_seq = s_rem_seq + 1;
        h_rem_acc = 0;
        h_rem_n = 0;
    }
    /* above 192 kHz the hub has little time to spare: the mic just passes or is muted */
    if (g_dsp_fs > 192000)
    {
        io[0] = s_mic_want ? (unsigned) x : 0;
        return;
    }
    /* mic: DC block, gate ramp */
    h_mic_dc += (((int64_t) x << MIC_DC_SHIFT) - h_mic_dc) >> MIC_DC_SHIFT;
    v = (int64_t) x - (h_mic_dc >> MIC_DC_SHIFT);
    if (s_mic_want)
        h_mic_g = (h_mic_g + MIC_RAMP_STEP > 32768) ? 32768 : h_mic_g + MIC_RAMP_STEP;
    else
        h_mic_g = (h_mic_g - MIC_RAMP_STEP < 0) ? 0 : h_mic_g - MIC_RAMP_STEP;
    v = (v * h_mic_g) >> 15;
    if (v > INT32_MAX) v = INT32_MAX;
    if (v < INT32_MIN) v = INT32_MIN;
    y = (int32_t) v;
    a = (unsigned) (y < 0 ? -(int64_t) y : y) >> 1;
    if (a > s_mic_peak)
        s_mic_peak = a;
    io[0] = (unsigned) y;
}

unsigned dsp_remote_level(int lvl[1])
{
    unsigned q;
    int v;
    do {                                    /* the hub may update between the two reads */
        q = s_rem_seq;
        v = s_rem_avg;
    } while (q != s_rem_seq);
    lvl[0] = v;
    return q;
}

void dsp_set_mic(int live)
{
    s_mic_want = live ? 1 : 0;
}

unsigned dsp_mic_peak(void)
{
    unsigned p = s_mic_peak;
    s_mic_peak = 0;
    return p;
}

static int32_t  h_gain = Q30_ONE;
static unsigned h_flush = 0;
static unsigned h_dop_good = 0, h_dop_bad = 0, h_last_marker = 0;
static uint32_t h_bits_acc = 0;
static unsigned h_frames = 0;
static uint32_t h_t_last = 0;
static int      h_t_valid = 0;

void UserBufferManagementInit(unsigned sampFreq)
{
    g_dsp_cur = -1;                 /* bit-exact until the controller designs for the new rate */
    g_dsp_req = -1;                 /* drop any request made for the old rate */
    g_dsp_bank_sel = -1;
    s_fade = 0;
    h_gain = Q30_ONE;
    h_flush = 0;
    h_dop_good = h_dop_bad = 0;
    s_dop = 0;
    h_bits_acc = 0;
    h_frames = 0;
    h_t_valid = 0;
    g_dsp_fs = sampFreq;
    g_gen_fs = sampFreq;
}

static void detect_dop(unsigned l, unsigned r)
{
    unsigned m = l >> 24;
    if (m == (r >> 24) && (m == 0x05 || m == 0xFA) && m != h_last_marker)
    {
        h_dop_bad = 0;
        if (h_dop_good < 32 && ++h_dop_good == 32)
            s_dop = 1;
    }
    else
    {
        h_dop_good = 0;
        if (h_dop_bad < 32 && ++h_dop_bad == 32)
            s_dop = 0;
    }
    h_last_marker = m;
}

/* once a second of frames: effective bit depth and the oscillator against the reference clock */
static void meters(unsigned l, unsigned r)
{
    h_bits_acc |= l | r;
    if (++h_frames >= g_dsp_fs && g_dsp_fs)
    {
        uint32_t t = get_reference_time();
        if (h_t_valid)
            s_ppm_c = (int)(100000000 - (int)(t - h_t_last));   /* 1 tick in 1e8 = 0.01 ppm */
        h_t_last = t;
        h_t_valid = 1;
        s_bits = h_bits_acc ? 32 - (unsigned) __builtin_ctz(h_bits_acc) : 0;
        h_bits_acc = 0;
        h_frames = 0;
    }
}

void UserBufferManagement(unsigned sampsFromUsbToAudio[], unsigned sampsFromAudioToUsb[])
{
    unsigned l = sampsFromUsbToAudio[0], r = sampsFromUsbToAudio[1];
    int32_t pl = 0, pr = 0, ol, or_;
    int cur;

    if ((l | r) == 0)
    {
        if (s_silent != 0xFFFFFFFFu) s_silent++;
    }
    else
        s_silent = 0;
    detect_dop(l, r);
    meters(l, r);

    if (s_registered)
    {
        s_chan_out_word(s_c_l, l);
        s_chan_out_word(s_c_r, r);
        pl = (int32_t) s_chan_in_word(s_c_ret);
        pr = (int32_t) s_chan_in_word(s_c_ret);
    }

    /* bank changes: fade out, switch, flush, fade in */
    if (g_dsp_req != g_dsp_cur && (s_fade == 0 || s_fade == 3))
        s_fade = 1;
    switch (s_fade)
    {
        case 1:
            h_gain -= Q30_ONE / FADE_FRAMES;
            if (h_gain <= 0)
            {
                int req = g_dsp_req;
                h_gain = 0;
                cur = (req >= 0 && s_registered && g_dsp_bank[req].fs == g_dsp_fs) ? req : -1;
                if (cur != req)
                    g_dsp_req = cur;            /* stale request: settle on bit-exact */
                g_dsp_cur = cur;
                g_dsp_bank_sel = cur;
                h_flush = FLUSH_FRAMES;
                s_fade = 2;
            }
            break;
        case 2:
            if (h_flush == 0 || --h_flush == 0)
                s_fade = 3;
            break;
        case 3:
            h_gain += Q30_ONE / FADE_FRAMES;
            if (h_gain >= Q30_ONE)
            {
                h_gain = Q30_ONE;
                s_fade = 0;
            }
            break;
        default:
            break;
    }

    cur = g_dsp_cur;
    if (s_dop)
    {
        ol = (int32_t) l;                       /* DoP: never touch a bit */
        or_ = (int32_t) r;
    }
    else
    {
        ol = (cur >= 0) ? pl : (int32_t) l;
        or_ = (cur >= 0) ? pr : (int32_t) r;
        if (s_fade)
        {
            ol = mulq30(ol, h_gain);
            or_ = mulq30(or_, h_gain);
        }
    }
    sampsFromUsbToAudio[0] = (unsigned) ol;
    sampsFromUsbToAudio[1] = (unsigned) or_;
#if LOOPBACK_IN
    sampsFromAudioToUsb[0] = (unsigned) ol;
    sampsFromAudioToUsb[1] = (unsigned) or_;
#elif MIC_IN
    headset_frame(sampsFromAudioToUsb);
#else
    (void) sampsFromAudioToUsb;
#endif
}

/* ---------------------------------------------------------------- EQ core (one per channel) */
static int loud_fetch(q2_30 lo[8], left_shift_t *lo_sh, q2_30 hi[8], left_shift_t *hi_sh, unsigned *seen)
{
    unsigned s1 = g_loud_seq, s2;
    if ((s1 & 1) || s1 == *seen)
        return 0;
    for (int i = 0; i < 8; i++)
    {
        lo[i] = g_loud_coeffs[0][i];
        hi[i] = g_loud_coeffs[1][i];
    }
    *lo_sh = g_loud_lsh[0];
    *hi_sh = g_loud_lsh[1];
    s2 = g_loud_seq;
    if (s1 != s2)
        return 0;
    *seen = s1;
    return 1;
}

void dsp_eq_task(chanend_t c_in, chanend_t c_out, unsigned ch)
{
    int32_t y = 0;
    int my = -2;
    int32_t st[64] DSP_ALIGN8;
    int32_t ls[2][8] DSP_ALIGN8;
    q2_30 t_lo[8] DSP_ALIGN8, t_hi[8] DSP_ALIGN8;
    left_shift_t t_lo_sh = 0, t_hi_sh = 0;
    biquad_slew_t sl[2];
    unsigned seen = 0xFFFFFFFFu, div = 0;
    int32_t *p0[1], *p1[1];

    p0[0] = ls[0];
    p1[0] = ls[1];
    ch = ch ? 1 : 0;
    memset(st, 0, sizeof st);
    memset(ls, 0, sizeof ls);
    adsp_design_biquad_bypass(t_lo);
    adsp_design_biquad_bypass(t_hi);
    sl[0] = adsp_biquad_slew_init(t_lo, 0, 3);
    sl[1] = adsp_biquad_slew_init(t_hi, 0, 3);

    while (1)
    {
        int32_t x = (int32_t) s_chan_in_word(c_in);
        uint32_t t0;
        int b;
        const dsp_bank_t *k;
        int32_t v;

        s_chan_out_word(c_out, (uint32_t) y);
        t0 = get_reference_time();
        b = g_dsp_bank_sel;
        if (b != my)
        {
            my = b;
            memset(st, 0, sizeof st);
            memset(ls, 0, sizeof ls);
            seen = 0xFFFFFFFFu;
            if (b >= 0 && loud_fetch(t_lo, &t_lo_sh, t_hi, &t_hi_sh, &seen))
            {
                sl[0] = adsp_biquad_slew_init(t_lo, t_lo_sh, 3);
                sl[1] = adsp_biquad_slew_init(t_hi, t_hi_sh, 3);
            }
        }
        if (b < 0)
        {
            y = x;                              /* pass through, Q31 */
            continue;
        }
        k = &g_dsp_bank[b];
        v = x >> 4;                             /* Q31 -> Q27 */
        if (k->pre != INT32_MAX)
            v = mulq31(v, k->pre);
        if (k->nb)
            v = adsp_cascaded_biquads_8b(v, (q2_30 *) k->coeffs, st, (left_shift_t *) k->lsh);
        if (k->loud)
        {
            if ((++div & 7) == 0)
            {
                if (loud_fetch(t_lo, &t_lo_sh, t_hi, &t_hi_sh, &seen))
                {
                    adsp_biquad_slew_update_coeffs(&sl[0], p0, 1, t_lo, t_lo_sh);
                    adsp_biquad_slew_update_coeffs(&sl[1], p1, 1, t_hi, t_hi_sh);
                }
                adsp_biquad_slew_coeffs(&sl[0], p0, 1);
                adsp_biquad_slew_coeffs(&sl[1], p1, 1);
            }
            v = adsp_biquad(v, sl[0].active_coeffs, ls[0], sl[0].lsh);
            v = adsp_biquad(v, sl[1].active_coeffs, ls[1], sl[1].lsh);
        }
        y = v;
        note_ticks(ch, t0);
    }
}

/* ---------------------------------------------------------------- stereo core */
#define SIN_BITS        (10)
static int32_t s_sin[(1 << SIN_BITS) + 1];  /* Q30_ONE */

static int32_t sin_q30(uint32_t ph)
{
    unsigned i = ph >> (32 - SIN_BITS);
    int32_t a = s_sin[i], b = s_sin[i + 1];
    int32_t f = (int32_t)((ph >> (32 - SIN_BITS - 16)) & 0xFFFF);
    return a + (int32_t)(((int64_t)(b - a) * f) >> 16);
}

typedef struct {
    uint32_t ph;
    uint32_t rng;
    float    p0, p1, p2;
    unsigned t;
    float    sweep_hz;
} gen_t;

static uint32_t xorshift(uint32_t *s)
{
    uint32_t x = *s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *s = x;
    return x;
}

/* one generator frame, Q27; replaces the music */
static void gen_frame(gen_t *g, int mode, int32_t *l, int32_t *r)
{
    int32_t amp = g_gen_amp, s = 0;
    unsigned ch = g_gen_ch, fs = g_gen_fs ? g_gen_fs : 48000;

    switch (mode)
    {
        case GEN_SINE:
            g->ph += g_gen_inc;
            s = mulq30(amp, sin_q30(g->ph));
            break;
        case GEN_WHITE:
            s = mulq31(amp, (int32_t) xorshift(&g->rng));
            break;
        case GEN_PINK:
        {
            /* Paul Kellet's economy pink filter */
            float w = (float)(int32_t) xorshift(&g->rng) * (1.0f / 2147483648.0f);
            float p;
            g->p0 = 0.99765f * g->p0 + w * 0.0990460f;
            g->p1 = 0.96300f * g->p1 + w * 0.2965164f;
            g->p2 = 0.57000f * g->p2 + w * 1.0526913f;
            p = (g->p0 + g->p1 + g->p2 + w * 0.1848f) * 0.2f;
            if (p > 1.0f) p = 1.0f;
            if (p < -1.0f) p = -1.0f;
            s = mulq31(amp, (int32_t)(p * 2147483520.0f));
            break;
        }
        case GEN_LR_ID:
        {
            /* 1 kHz: left 0-1 s, right 1.5-2.5 s, 3 s cycle */
            unsigned per = 3 * fs;
            g->ph += (uint32_t)(((uint64_t) 1000 << 32) / fs);
            s = mulq30(amp, sin_q30(g->ph));
            if (++g->t >= per) g->t = 0;
            ch = (g->t < fs) ? 1 : (g->t >= fs + fs / 2 && g->t < 2 * fs + fs / 2) ? 2 : 0;
            break;
        }
        case GEN_POLARITY:
        {
            /* a 1 ms raised-cosine positive pulse every 0.5 s */
            unsigned w = fs / 1000;
            if (++g->t >= fs / 2) g->t = 0;
            if (g->t < w)
            {
                uint32_t ph = (uint32_t)(((uint64_t) g->t << 32) / w);
                s = mulq30(amp, (Q30_ONE - sin_q30(ph + 0x40000000u)) >> 1);
            }
            break;
        }
        case GEN_SWEEP:
        {
            /* 20 Hz to 20 kHz, logarithmic, 10 s */
            float k = powf(1000.0f, 1.0f / (10.0f * (float) fs));
            if (g->sweep_hz < 20.0f || g->sweep_hz > 20000.0f) g->sweep_hz = 20.0f;
            g->ph += (uint32_t)(g->sweep_hz / (float) fs * 4294967296.0f);
            g->sweep_hz *= k;
            s = mulq30(amp, sin_q30(g->ph));
            break;
        }
        default:
            break;
    }
    *l = (ch & 1) ? s : 0;
    *r = (ch & 2) ? s : 0;
}

static inline int32_t out_q31(int32_t q27, unsigned *clips)
{
    if (q27 >= (1 << 27)) { (*clips)++; return INT32_MAX; }
    if (q27 < -(1 << 27)) { (*clips)++; return INT32_MIN; }
    return q27 << 4;
}

static inline void ring_put(int32_t l, int32_t r)
{
    unsigned w = g_ring_w;
    g_ring[w & RING_MASK] = (l >> 1) + (r >> 1);
    g_ring_w = w + 1;
}

void dsp_stereo_task(chanend_t c_l, chanend_t c_r, chanend_t c_out)
{
    int32_t yl = 0, yr = 0;
    int my = -2;
    int32_t bs_lo[2] = {0, 0}, bs_hi[2] = {0, 0}, bs_xp[2] = {0, 0};
    int32_t hx_i[2] = {0, 0}, hy_i[2] = {0, 0}, hx_c[2] = {0, 0}, hy_c[2] = {0, 0};
    static int32_t dl[2][HEAD_DELAY_LEN];
    unsigned dpos = 0, clips = 0, div = 0;
    compressor_stereo_t comp;
    limiter_t agc, lim;
    gen_t gen;

    for (int i = 0; i <= (1 << SIN_BITS); i++)
        s_sin[i] = (int32_t)(sinf(6.2831853f * (float) i / (float)(1 << SIN_BITS)) * 1073741823.0f);
    memset(&gen, 0, sizeof gen);
    gen.rng = 0x12345678u;
    memset(&comp, 0, sizeof comp);
    memset(&agc, 0, sizeof agc);
    memset(&lim, 0, sizeof lim);
    memset(dl, 0, sizeof dl);

    while (1)
    {
        int32_t l = (int32_t) s_chan_in_word(c_l);
        int32_t r = (int32_t) s_chan_in_word(c_r);
        uint32_t t0;
        int b;
        const dsp_bank_t *k;

        s_chan_out_word(c_out, (uint32_t) yl);
        s_chan_out_word(c_out, (uint32_t) yr);
        t0 = get_reference_time();
        b = g_dsp_bank_sel;
        if (b != my)
        {
            my = b;
            for (int c = 0; c < 2; c++)
                bs_lo[c] = bs_hi[c] = bs_xp[c] = hx_i[c] = hy_i[c] = hx_c[c] = hy_c[c] = 0;
            memset(dl, 0, sizeof dl);
            if (b >= 0)
            {
                comp = g_dsp_bank[b].comp_init;
                agc = g_dsp_bank[b].agc_init;
                lim = g_dsp_bank[b].lim_init;
                gen.t = 0;
                gen.sweep_hz = 20.0f;
            }
            s_gain_lim = s_gain_agc = s_gain_comp = INT32_MAX;
        }
        if (b < 0)
        {
            yl = l;                             /* pass through, Q31 */
            yr = r;
            ring_put(yl, yr);
            continue;
        }
        k = &g_dsp_bank[b];

        if (k->mono)
        {
            int32_t m = (int32_t)(((int64_t) l + r) >> 1);
            l = r = m;
        }

        if (k->xfeed == 1)
        {
            int32_t lo[2], hi[2], x[2] = {l, r};
            for (int c = 0; c < 2; c++)
            {
                lo[c] = sat32(((int64_t) k->lo_a0 * x[c] + (int64_t) k->lo_b1 * bs_lo[c]) >> 30);
                hi[c] = sat32(((int64_t) k->hi_a0 * x[c] + (int64_t) k->hi_a1 * bs_xp[c]
                               + (int64_t) k->hi_b1 * bs_hi[c]) >> 30);
                bs_lo[c] = lo[c];
                bs_hi[c] = hi[c];
                bs_xp[c] = x[c];
            }
            l = sat32(((int64_t) k->xgain * ((int64_t) hi[0] + lo[1])) >> 30);
            r = sat32(((int64_t) k->xgain * ((int64_t) hi[1] + lo[0])) >> 30);
        }
        else if (k->xfeed == 2)
        {
            int32_t x[2] = {l, r}, dly[2], yi, yc, o[2];
            unsigned i0 = (dpos - k->h_dint) & (HEAD_DELAY_LEN - 1);
            unsigned i1 = (i0 - 1) & (HEAD_DELAY_LEN - 1);
            dl[0][dpos] = l;
            dl[1][dpos] = r;
            for (int c = 0; c < 2; c++)
            {
                int32_t a = dl[c][i0], bb = dl[c][i1];
                dly[c] = a + (int32_t)(((int64_t)(bb - a) * k->h_dfrac) >> 30);
            }
            for (int c = 0; c < 2; c++)
            {
                int32_t xc = dly[1 - c];        /* the other channel, delayed */
                yi = sat32(((int64_t) k->hi_b0 * x[c] + (int64_t) k->hi_b1x * hx_i[c]
                            + (int64_t) k->hi_a1x * hy_i[c]) >> 30);
                yc = sat32(((int64_t) k->hc_b0 * xc + (int64_t) k->hc_b1 * hx_c[c]
                            + (int64_t) k->hc_a1 * hy_c[c]) >> 30);
                hx_i[c] = x[c]; hy_i[c] = yi;
                hx_c[c] = xc;  hy_c[c] = yc;
                o[c] = mulq30(yi + mulq30(yc, k->h_gc), k->h_norm);
            }
            l = o[0];
            r = o[1];
            dpos = (dpos + 1) & (HEAD_DELAY_LEN - 1);
        }

        if (k->comp)
        {
            int32_t o[2];
            adsp_compressor_rms_sidechain_stereo(&comp, o, l, r, l, r);
            l = o[0];
            r = o[1];
        }

        if (k->gen)
            gen_frame(&gen, k->gen, &l, &r);

        {
            int32_t det = (int32_t)((uabs(l) > uabs(r)) ? uabs(l) : uabs(r));
            if (k->agc)
            {
                agc.threshold = g_agc_thr;
                (void) adsp_limiter_rms(&agc, det);
                l = mulq31(l, agc.gain);
                r = mulq31(r, agc.gain);
                det = mulq31(det, agc.gain);
            }
            if (k->lim)
            {
                int32_t t = g_lim_thr;
                lim.threshold = t;
                (void) adsp_limiter_peak(&lim, det);
                l = mulq31(l, lim.gain);
                r = mulq31(r, lim.gain);
                l = (l > t) ? t : (l < -t) ? -t : l;        /* catch the attack overshoot */
                r = (r > t) ? t : (r < -t) ? -t : r;
            }
        }

        yl = out_q31(l, &clips);
        yr = out_q31(r, &clips);
        ring_put(yl, yr);
        if ((++div & 63) == 0)
        {
            uint32_t pa = uabs(yl), pb = uabs(yr);
            if (pa > s_peak[0]) s_peak[0] = pa;
            if (pb > s_peak[1]) s_peak[1] = pb;
            s_clips = clips;
            s_gain_lim = k->lim ? lim.gain : INT32_MAX;
            s_gain_agc = k->agc ? agc.gain : INT32_MAX;
            s_gain_comp = k->comp ? comp.gain : INT32_MAX;
#if XSCOPE_PROBES && defined(__xcore__)
            xscope_int(0, yl);
            xscope_int(1, yr);
            xscope_int(2, lim.gain);
#endif
        }
        note_ticks(2, t0);
    }
}

/* ---------------------------------------------------------------- analyser core */
static const float s_oct_fc[DSP_N_OCTAVES] = {
    31.5f, 63.0f, 125.0f, 250.0f, 500.0f, 1000.0f, 2000.0f, 4000.0f, 8000.0f, 16000.0f
};

static inline float bq_f(const float c[5], float s[4], float x)
{
    /* direct form I: s = x1 x2 y1 y2 */
    float y = c[0] * x + c[1] * s[0] + c[2] * s[1] - c[3] * s[2] - c[4] * s[3];
    s[1] = s[0]; s[0] = x;
    s[3] = s[2]; s[2] = y;
    return y;
}

static int cdb(float v)
{
    return (v > 1e-30f) ? (int)(1000.0f * log10f(v)) : -100000;     /* 10 log10, in 0.01 dB */
}

void dsp_analysis_task(void)
{
    float aw[3][5], aws[3][4];
    float ob[DSP_N_OCTAVES][5], obs[DSP_N_OCTAVES][4];
    float acc = 0.0f, oacc[DSP_N_OCTAVES], dacc[DSP_N_OCTAVES], dsum = 0.0f, dgain = 1.0f;
    unsigned fs = 0, n = 0, rd = 0, busy = 0, nbands = 0;
    /* octave bands run on the stream averaged down to about 48 kHz (dec samples at a time):
     * on = samples into the 1 s spectrum, dn / dlen = into the 20 ms display frame */
    unsigned dec = 1, dk = 0, on = 0, dn = 0, dlen = 1;
    uint32_t t_disp = get_reference_time();
    uint32_t t_sec = get_reference_time();
    hwtimer_t tmr = hwtimer_alloc();
    float dose = 0.0f;
    unsigned play = 0;

    memset(aws, 0, sizeof aws);
    memset(obs, 0, sizeof obs);
    memset(oacc, 0, sizeof oacc);
    memset(dacc, 0, sizeof dacc);

    while (1)
    {
        unsigned w = g_ring_w, todo, t0;
        int disp = g_display_on;
        int spec = g_spectrum_on || disp;

        if (g_dsp_fs != fs)
        {
            fs = g_dsp_fs;
            if (fs)
            {
                unsigned fsd;
                dsp_design_aweight((float) fs, aw);
                dec = (fs + 24000) / 48000;
                if (dec < 1)
                    dec = 1;
                fsd = fs / dec;
                dgain = 1.0f / (float) dec;
                dlen = fsd / DSP_DISPLAY_HZ;
                nbands = 0;
                for (int i = 0; i < DSP_N_OCTAVES; i++)
                    if (s_oct_fc[i] < 0.4f * (float) fsd)    /* 16 kHz still fits at 44.1 kHz */
                    {
                        dsp_design_octave((float) fsd, s_oct_fc[i], ob[i]);
                        nbands = i + 1;
                    }
            }
            memset(aws, 0, sizeof aws);
            memset(obs, 0, sizeof obs);
            acc = dsum = 0.0f;
            memset(oacc, 0, sizeof oacc);
            memset(dacc, 0, sizeof dacc);
            n = dk = on = dn = 0;
            rd = w;
        }
        /* nothing new for 100 ms (no stream, or the hub stopped): the display goes dark */
        if (get_reference_time() - t_disp > 10000000u)
        {
            for (unsigned b = 0; b < DSP_N_OCTAVES; b++)
                s_disp[b] = -100000;
            s_disp_seq = s_disp_seq + 1;
            t_disp = get_reference_time();
        }
        if (fs == 0)
        {
            hwtimer_wait_until(tmr, hwtimer_get_time(tmr) + 100000);     /* 1 ms */
            continue;
        }
        if (w - rd > RING_LEN - 1024)
            rd = w - 1024;                      /* fell behind: skip ahead */
        todo = w - rd;
        if (todo > 2048)
            todo = 2048;
        t0 = get_reference_time();
        for (unsigned i = 0; i < todo; i++)
        {
            float x = (float) g_ring[(rd + i) & RING_MASK] * (1.0f / 2147483648.0f);
            float y = bq_f(aw[2], aws[2], bq_f(aw[1], aws[1], bq_f(aw[0], aws[0], x)));
            acc += y * y;
            if (spec)
            {
                dsum += x;
                if (++dk >= dec)
                {
                    float xd = dsum * dgain;
                    dsum = 0.0f;
                    dk = 0;
                    for (unsigned b = 0; b < nbands; b++)
                    {
                        float z = bq_f(ob[b], obs[b], xd);
                        oacc[b] += z * z;
                        dacc[b] += z * z;
                    }
                    on++;
                    if (++dn >= dlen)
                    {
                        for (unsigned b = 0; b < DSP_N_OCTAVES; b++)
                        {
                            s_disp[b] = (disp && b < nbands && !s_dop) ? cdb(2.0f * dacc[b] / (float) dn) : -100000;
                            dacc[b] = 0.0f;
                        }
                        dn = 0;
                        s_disp_seq = s_disp_seq + 1;
                        t_disp = get_reference_time();
                    }
                }
            }
            if (++n >= fs)
            {
                float off = g_spl_offset_db;
                float ms = acc / (float) n;
                /* SPL = offset (full-scale sine) + 3 dB + 10 log10(mean square) */
                if (!s_dop && off > -500.0f && ms > 1e-14f)
                {
                    float spl = off + 3.0103f + 10.0f * log10f(ms);
                    float pa2 = 4e-10f * powf(10.0f, spl / 10.0f);
                    dose += pa2;                /* one second */
                    if (spl > 40.0f)
                        play++;
                    s_spl_cdb = (int)(spl * 100.0f);
                }
                else
                    s_spl_cdb = -100000;
                s_dose = dose;
                s_play_s = play;
                for (unsigned b = 0; b < DSP_N_OCTAVES; b++)
                {
                    s_spec[b] = (g_spectrum_on && b < nbands && on) ? cdb(2.0f * oacc[b] / (float) on) : -100000;
                    oacc[b] = 0.0f;
                }
                on = 0;
                acc = 0.0f;
                n = 0;
            }
        }
        rd += todo;
        busy += get_reference_time() - t0;
        if (get_reference_time() - t_sec >= 100000000u)
        {
            s_ana_pct = busy / 1000000u;
            busy = 0;
            t_sec = get_reference_time();
        }
        if (todo < 256)
            hwtimer_wait_until(tmr, hwtimer_get_time(tmr) + 100000);     /* 1 ms */
    }
}

/* ---------------------------------------------------------------- controller side */
static int needs_processing(const dsp_cfg_t *c)
{
    return c->pre_db < -0.005f || c->nb > 0 || c->loud || c->mono || c->xfeed || c->comp
        || c->agc || c->lim || c->gen;
}

int dsp_busy(void)
{
    return g_dsp_req != g_dsp_cur || s_fade != 0;
}

int dsp_apply(const dsp_cfg_t *c)
{
    unsigned fs = g_dsp_fs;
    int cur, target;

    if (dsp_busy())
        return 0;
    if (fs == 0 || c->fs != fs)
        return 1;                               /* nothing playing yet, or a stale rate */
    cur = g_dsp_cur;
    if (c->bypass || fs > DSP_MAX_FS || !needs_processing(c))
    {
        if (cur != -1)
            g_dsp_req = -1;
        g_dsp_designed_fs = fs;
        s_last_cfg = *c;
        s_have_cfg = 1;
        return 1;
    }
    if (s_have_cfg && cur >= 0 && g_dsp_bank[cur].fs == fs && memcmp(&s_last_cfg, c, sizeof *c) == 0)
    {
        g_dsp_designed_fs = fs;
        return 1;                               /* already playing exactly this */
    }
    target = (cur == 0) ? 1 : 0;
    dsp_design_bank(&g_dsp_bank[target], c);
    s_last_cfg = *c;
    s_have_cfg = 1;
    g_dsp_designed_fs = fs;
    g_dsp_req = target;
    return 1;
}

void dsp_set_loudness(unsigned fs, float low_db, float high_db)
{
    q2_30 lo[8], hi[8];
    left_shift_t lo_sh, hi_sh;
    if (fs == 0)
        return;
    dsp_design_loudness(fs, low_db, high_db, lo, &lo_sh, hi, &hi_sh);
    g_loud_seq = g_loud_seq + 1;                /* odd: writing */
    for (int i = 0; i < 8; i++)
    {
        g_loud_coeffs[0][i] = lo[i];
        g_loud_coeffs[1][i] = hi[i];
    }
    g_loud_lsh[0] = lo_sh;
    g_loud_lsh[1] = hi_sh;
    g_loud_seq = g_loud_seq + 1;                /* even: done */
}

void dsp_set_limits(float peak_thr_dbfs, float agc_thr_dbfs)
{
    g_lim_thr = dsp_db_to_q27(peak_thr_dbfs);
    g_agc_thr = dsp_db_to_q27_pow(agc_thr_dbfs);
}

void dsp_set_generator(float freq, float level_dbfs, unsigned ch_mask)
{
    unsigned fs = g_dsp_fs ? g_dsp_fs : 48000;
    if (freq < 1.0f) freq = 1.0f;
    if (freq > 0.45f * (float) fs) freq = 0.45f * (float) fs;
    if (level_dbfs > 0.0f) level_dbfs = 0.0f;
    g_gen_inc = (uint32_t)(freq / (float) fs * 4294967296.0f);
    g_gen_amp = dsp_db_to_q27(level_dbfs);
    g_gen_ch = ch_mask & 3;
}

void dsp_set_spl_offset(float db)
{
    g_spl_offset_db = db;
}

void dsp_set_spectrum(int on)
{
    g_spectrum_on = on ? 1 : 0;
}

void dsp_set_display(int on)
{
    g_display_on = on ? 1 : 0;
}

unsigned dsp_read_bands(int b[DSP_N_OCTAVES])
{
    for (unsigned i = 0; i < DSP_N_OCTAVES; i++)
        b[i] = s_disp[i];
    return s_disp_seq;
}

static int gain_cdb(int32_t g)
{
    if (g >= INT32_MAX - 1)
        return 0;
    if (g <= 0)
        return -100000;
    return (int)(2000.0f * log10f((float) g / 2147483647.0f));
}

void dsp_read_stats(dsp_stats_t *s)
{
    for (int i = 0; i < 3; i++)
    {
        s->ticks[i] = s_ticks[i];
        s_ticks[i] = 0;
    }
    s->analyser_pct = s_ana_pct;
    for (int c = 0; c < 2; c++)
    {
        uint32_t p = s_peak[c];
        s_peak[c] = 0;
        s->peak_cdb[c] = p ? (int)(2000.0f * log10f((float) p / 2147483648.0f)) : -100000;
    }
    s->clips = s_clips;
    s->gr_lim_cdb = gain_cdb(s_gain_lim);
    s->gr_agc_cdb = gain_cdb(s_gain_agc);
    s->gr_comp_cdb = gain_cdb(s_gain_comp);
    s->bits = s_bits;
    s->ppm_c = s_ppm_c;
    s->spl_cdb = s_spl_cdb;
    s->dose_pa2s = s_dose;
    s->play_s = s_play_s;
    for (int b = 0; b < DSP_N_OCTAVES; b++)
        s->spectrum_cdb[b] = s_spec[b];
}

/* ---------------------------------------------------------------- status */
unsigned dsp_fs(void)                   { return g_dsp_fs; }
unsigned dsp_silent_frames(void)        { return s_silent; }
int      dsp_dop_active(void)           { return s_dop; }
int      dsp_needs_design(void)         { return g_dsp_fs != 0 && g_dsp_fs != g_dsp_designed_fs; }
int      dsp_processing(void)           { return g_dsp_cur >= 0 && !s_dop; }

int dsp_active_giveback_cdb(void)
{
    int c = g_dsp_cur;
    return (c >= 0 && !s_dop) ? g_dsp_bank[c].giveback_cdb : 0;
}

int dsp_requested_giveback_cdb(void)
{
    int c = g_dsp_req;
    return (c >= 0) ? g_dsp_bank[c].giveback_cdb : 0;
}

int dsp_active_loud(void)
{
    int c = g_dsp_cur;
    return (c >= 0 && !s_dop) ? g_dsp_bank[c].loud : 0;
}

int dsp_requested_loud(void)
{
    int c = g_dsp_req;
    return (c >= 0) ? g_dsp_bank[c].loud : 0;
}
