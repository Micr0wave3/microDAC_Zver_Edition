// MagSafe hi-fi DAC, firmware 2.5: filter design for the DSP cores. Runs in the DAC controller
// task (tile 1), never in an audio thread. The XU316 has a hardware FPU, so this is plain float.
//
// - EQ presets and the custom bands: lib_audio_dsp's biquad designs (RBJ cookbook), run by the
//   VPU-optimised cascade in the EQ cores.
// - bs2b crossfeed: libbs2b's coefficient formulas (700 Hz, 4.5 dB), as in firmware 2.4.
// - Head-model crossfeed: the Brown-Duda spherical-head model (head radius 8.75 cm, speakers at
//   +-30 degrees). Each ear hears its own channel through a mild high shelf and the other
//   channel 261 us later through the head-shadow low-pass, 3 dB down.
// - Loudness shelves, the A-weighting filter and the octave bands for the analyser.
#include <math.h>
#include <string.h>
#include "board.h"
#include "profile.h"
#include "dsp_internal.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* ---------------------------------------------------------------- presets
 * Gentle curves for in-ear monitors; pre_db is minus the largest boost, so nothing clips. */
typedef struct { float pre_db; int n; dsp_band_t b[3]; } preset_t;

static const preset_t s_presets[DSP_N_PRESETS] = {
    { 0.0f, 0, {{0}} },                                                                   /* flat */
    {-3.0f, 2, {{BAND_LSC, 120.0f,  3.0f, 0.707f}, {BAND_HSC, 7000.0f, -2.0f, 0.707f}}},  /* warm */
    {-6.0f, 2, {{BAND_LSC,  90.0f,  6.0f, 0.707f}, {BAND_PK,   300.0f, -1.5f, 1.0f}}},    /* bass */
    {-2.0f, 2, {{BAND_PK, 2200.0f,  2.0f, 1.0f},   {BAND_LSC,  150.0f, -2.0f, 0.707f}}},  /* vocal */
    { 0.0f, 2, {{BAND_PK, 6500.0f, -3.0f, 2.0f},   {BAND_HSC, 10000.0f, -1.5f, 0.707f}}}, /* smooth */
};

void dsp_preset(unsigned preset, dsp_band_t band[DSP_MAX_BANDS], int *nb, float *pre_db)
{
    const preset_t *p;
    if (preset >= DSP_N_PRESETS)
        preset = 0;
    p = &s_presets[preset];
    *nb = p->n;
    *pre_db = p->pre_db;
    for (int i = 0; i < p->n; i++)
        band[i] = p->b[i];
}

/* ---------------------------------------------------------------- helpers */
static int32_t q30(float v)
{
    float s = v * 1073741824.0f;
    if (s >= 2147483520.0f) return INT32_MAX;
    if (s <= -2147483648.0f) return INT32_MIN;
    return (int32_t)(s + (s >= 0.0f ? 0.5f : -0.5f));
}

int32_t dsp_db_to_q27(float db)
{
    float v;
    if (db >= 24.0f) return INT32_MAX;
    if (db <= -200.0f) return 0;
    v = powf(10.0f, db / 20.0f) * 134217728.0f;
    if (v >= 2147483520.0f) return INT32_MAX;
    return (int32_t) v;
}

int32_t dsp_db_to_q27_pow(float db)
{
    float v;
    if (db >= 24.0f) return INT32_MAX;
    if (db <= -200.0f) return 0;
    v = powf(10.0f, db / 10.0f) * 134217728.0f;
    if (v >= 2147483520.0f) return INT32_MAX;
    return (int32_t) v;
}

static float clamp_fc(float f, float fs)
{
    float hi = 0.45f * fs;
    if (f < 10.0f) f = 10.0f;
    return (f > hi) ? hi : f;
}

static left_shift_t design_band(q2_30 c[5], const dsp_band_t *b, float fs)
{
    float f = clamp_fc(b->freq, fs);
    float q = (b->q < 0.1f) ? 0.1f : (b->q > 12.0f) ? 12.0f : b->q;
    float g = (b->gain_db > 12.0f) ? 12.0f : (b->gain_db < -24.0f) ? -24.0f : b->gain_db;
    switch (b->type)
    {
        case BAND_PK:  return adsp_design_biquad_peaking(c, f, fs, q, g);
        case BAND_LSC: return adsp_design_biquad_lowshelf(c, f, fs, q, g);
        case BAND_HSC: return adsp_design_biquad_highshelf(c, f, fs, q, g);
        case BAND_LP:  return adsp_design_biquad_lowpass(c, f, fs, q);
        case BAND_HP:  return adsp_design_biquad_highpass(c, f, fs, q);
        default:       return adsp_design_biquad_bypass(c);
    }
}

/* libbs2b, cut-off 700 Hz, feed level 4.5 dB */
static void design_bs2b(dsp_bank_t *k, float fs)
{
    const float fc_lo = 700.0f, level = 4.5f;
    float gb_lo = level * -5.0f / 6.0f - 3.0f;
    float gb_hi = level / 6.0f - 3.0f;
    float g_lo = powf(10.0f, gb_lo / 20.0f);
    float g_hi = 1.0f - powf(10.0f, gb_hi / 20.0f);
    float fc_hi = fc_lo * powf(2.0f, (gb_lo - 20.0f * log10f(g_hi)) / 12.0f);
    float x;

    x = expf(-2.0f * (float)M_PI * fc_lo / fs);
    k->lo_b1 = q30(x);
    k->lo_a0 = q30(g_lo * (1.0f - x));
    x = expf(-2.0f * (float)M_PI * fc_hi / fs);
    k->hi_b1 = q30(x);
    k->hi_a0 = q30(1.0f - g_hi * (1.0f - x));
    k->hi_a1 = q30(-x);
    k->xgain = q30(1.0f / (1.0f - g_hi + g_lo));
}

/* Brown & Duda (1998) head-shadow filter H(s) = (1 + a s / 2w0) / (1 + s / 2w0), w0 = c / r,
 * by the bilinear transform. Returns b0, b1 and the recursive coefficient (sign for "+"). */
static void shadow(float alpha, float fs, int32_t *b0, int32_t *b1, int32_t *a1x)
{
    const float w0 = 343.0f / 0.0875f;
    float tk = 2.0f * fs / (2.0f * w0);         /* tau * K */
    float d = 1.0f + tk;
    *b0 = q30((1.0f + alpha * tk) / d);
    *b1 = q30((1.0f - alpha * tk) / d);
    *a1x = q30(-(1.0f - tk) / d);
}

static void design_head(dsp_bank_t *k, float fs)
{
    /* speakers at +-30 deg: 60 deg from the near ear, 120 deg from the far ear */
    const float th_min = 150.0f, a_min = 0.1f;
    float a_ipsi = (1.0f + a_min / 2.0f) + (1.0f - a_min / 2.0f) * cosf(60.0f / th_min * (float)M_PI);
    float a_contra = (1.0f + a_min / 2.0f) + (1.0f - a_min / 2.0f) * cosf(120.0f / th_min * (float)M_PI);
    /* interaural delay: (r / c) * (1 - cos 60) to the near ear, (r / c) * (theta - pi / 2 + 1) far */
    float t_ipsi = 0.0875f / 343.0f * (1.0f - cosf(60.0f * (float)M_PI / 180.0f));
    float t_contra = 0.0875f / 343.0f * (120.0f * (float)M_PI / 180.0f - (float)M_PI / 2.0f + 1.0f);
    float d = (t_contra - t_ipsi) * fs;
    float gc = powf(10.0f, -3.0f / 20.0f);

    shadow(a_ipsi, fs, &k->hi_b0, &k->hi_b1x, &k->hi_a1x);
    shadow(a_contra, fs, &k->hc_b0, &k->hc_b1, &k->hc_a1);
    if (d > (float)(HEAD_DELAY_LEN - 2)) d = (float)(HEAD_DELAY_LEN - 2);
    k->h_dint = (unsigned) d;
    k->h_dfrac = q30(d - (float) k->h_dint);
    k->h_gc = q30(gc);
    k->h_norm = q30(1.0f / (1.0f + gc));
}

/* ---------------------------------------------------------------- the bank */
int dsp_design_bank(dsp_bank_t *k, const dsp_cfg_t *c)
{
    float fs = (float) c->fs;
    float pre = (c->pre_db > 0.0f) ? 0.0f : c->pre_db;

    memset(k, 0, sizeof *k);
    k->fs = c->fs;
    k->pre_cdb = (int)(pre * 100.0f - 0.5f);
    k->giveback_cdb = (int)(c->giveback_db * 100.0f + 0.5f);
    k->pre = (pre >= 0.0f) ? INT32_MAX : (int32_t)(powf(10.0f, pre / 20.0f) * 2147483520.0f);

    k->nb = (c->nb > DSP_MAX_BANDS) ? DSP_MAX_BANDS : c->nb;
    for (int i = 0; i < 8; i++)
    {
        if (i < k->nb)
            k->lsh[i] = design_band(&k->coeffs[5 * i], &c->band[i], fs);
        else
            k->lsh[i] = adsp_design_biquad_bypass(&k->coeffs[5 * i]);
    }
    k->loud = c->loud;
    k->mono = c->mono;
    k->xfeed = c->xfeed;
    if (k->xfeed == 1)
        design_bs2b(k, fs);
    else if (k->xfeed == 2)
        design_head(k, fs);
    k->comp = c->comp;
    if (k->comp)
        k->comp_init = adsp_compressor_rms_stereo_init(fs, -30.0f, 0.010f, 0.300f, 3.0f);
    k->agc = c->agc;
    if (k->agc)
        k->agc_init = adsp_limiter_rms_init(fs, 0.0f, 1.0f, 5.0f);
    k->lim = c->lim;
    if (k->lim)
        k->lim_init = adsp_limiter_peak_init(fs, 0.0f, 0.0005f, 0.150f);
    k->gen = c->gen;
    return 1;
}

/* Loudness: a low shelf at 100 Hz raised by low_db with the whole filter lowered by the same
 * amount (so its gain is <= 0 dB and the DAC gives the level back), and a high shelf at 10 kHz
 * raised by high_db (<= low_db). Both <= 12 dB. */
void dsp_design_loudness(unsigned fs, float low_db, float high_db,
                         q2_30 lo[8], left_shift_t *lo_sh, q2_30 hi[8], left_shift_t *hi_sh)
{
    float f = (float) fs;
    if (low_db < 0.0f) low_db = 0.0f;
    if (low_db > 12.0f) low_db = 12.0f;
    if (high_db < 0.0f) high_db = 0.0f;
    if (high_db > low_db) high_db = low_db;
    memset(lo, 0, 8 * sizeof(q2_30));
    memset(hi, 0, 8 * sizeof(q2_30));
    *lo_sh = adsp_design_biquad_lowshelf(lo, 100.0f, f, 0.707f, low_db);
    *lo_sh = adsp_apply_biquad_gain(lo, *lo_sh, -low_db);
    *hi_sh = adsp_design_biquad_highshelf(hi, clamp_fc(10000.0f, f), f, 0.707f, high_db);
}

/* ---------------------------------------------------------------- analyser filters (float) */
typedef struct { float re, im; } cpx_t;

static cpx_t biquad_resp(const float c[5], float w)
{
    /* H = (b0 + b1 z^-1 + b2 z^-2) / (1 + a1 z^-1 + a2 z^-2) at z = e^jw */
    float c1 = cosf(w), s1 = -sinf(w), c2 = cosf(2.0f * w), s2 = -sinf(2.0f * w);
    float nr = c[0] + c[1] * c1 + c[2] * c2, ni = c[1] * s1 + c[2] * s2;
    float dr = 1.0f + c[3] * c1 + c[4] * c2, di = c[3] * s1 + c[4] * s2;
    float m = dr * dr + di * di;
    cpx_t h;
    h.re = (nr * dr + ni * di) / m;
    h.im = (ni * dr - nr * di) / m;
    return h;
}

/* IEC 61672 A-weighting: poles at 20.6, 107.7, 737.9 and 12194 Hz, by the bilinear transform
 * with pre-warped poles, normalised to 0 dB at 1 kHz. Three sections, y = b.x - a1 y1 - a2 y2. */
void dsp_design_aweight(float fs, float coef[3][5])
{
    const float fp[4] = {20.598997f, 107.65265f, 737.86223f, 12194.217f};
    float K = 2.0f * fs, w[4], g = 1.0f;
    cpx_t h;
    for (int i = 0; i < 4; i++)
    {
        float wa = 2.0f * (float)M_PI * fp[i];
        if (wa > 0.95f * (float)M_PI * fs) wa = 0.95f * (float)M_PI * fs;
        w[i] = K * tanf(wa / K);
    }
    /* s^2 / (s + w)^2 for w1 and w4 */
    for (int s = 0; s < 2; s++)
    {
        float wp = (s == 0) ? w[0] : w[3];
        float n = K / (K + wp), p = (wp - K) / (K + wp);
        coef[s][0] = n * n;
        coef[s][1] = -2.0f * n * n;
        coef[s][2] = n * n;
        coef[s][3] = 2.0f * p;
        coef[s][4] = p * p;
    }
    /* 1 / ((s + w2)(s + w3)) */
    {
        float d0 = (K + w[1]) * (K + w[2]);
        coef[2][0] = 1.0f / d0;
        coef[2][1] = 2.0f / d0;
        coef[2][2] = 1.0f / d0;
        coef[2][3] = ((K + w[1]) * (w[2] - K) + (w[1] - K) * (K + w[2])) / d0;
        coef[2][4] = ((w[1] - K) * (w[2] - K)) / d0;
    }
    for (int s = 0; s < 3; s++)
    {
        h = biquad_resp(coef[s], 2.0f * (float)M_PI * 1000.0f / fs);
        g *= sqrtf(h.re * h.re + h.im * h.im);
    }
    for (int i = 0; i < 3; i++)
        coef[2][i] /= g;
}

/* RBJ band-pass, constant 0 dB peak, one octave wide */
void dsp_design_octave(float fs, float fc, float coef[5])
{
    float w0 = 2.0f * (float)M_PI * fc / fs;
    float sw = sinf(w0);
    float alpha = sw * sinhf(0.34657359f * w0 / sw);    /* ln(2) / 2 * BW(=1) */
    float a0 = 1.0f + alpha;
    coef[0] = alpha / a0;
    coef[1] = 0.0f;
    coef[2] = -alpha / a0;
    coef[3] = -2.0f * cosf(w0) / a0;
    coef[4] = (1.0f - alpha) / a0;
}
