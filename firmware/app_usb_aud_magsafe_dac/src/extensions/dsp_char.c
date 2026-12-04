// MagSafe hi-fi DAC, firmware 3.4: tape, tube and vinyl character (see dsp_char.h).
#include <math.h>
#include <string.h>
#include "board.h"
#include "profile.h"
#include "dsp_char.h"

#define TWO_PI              (6.2831853071795865f)
#define HB_L                (2 * CHAR_HB_TAPS)          /* 24: interpolator / decimator history */

/* 47-tap halfband (Kaiser, beta 6): the odd taps either side of the 0.5 centre. Flat to 20 kHz
 * within 0.01 dB at 96 kHz, 62 dB down from 28 kHz. */
static const float s_hb[CHAR_HB_TAPS] = {
    3.1667966601e-01f, -1.0126177034e-01f, 5.5861472451e-02f, -3.5097157877e-02f,
    2.2902101058e-02f, -1.4925503616e-02f, 9.4845470447e-03f, -5.7581291769e-03f,
    3.2621983230e-03f, -1.6644172432e-03f, 7.1243965003e-04f, -2.0584901047e-04f
};

/* ---------------------------------------------------------------- helpers */
static void bq_rbj(char_bq_t *q, int type, float f, float g_db, float Q, float fs)
{
    float w0, cw, al, A, sa, b0, b1, b2, a0, a1, a2;
    if (f > 0.45f * fs) f = 0.45f * fs;
    if (f < 5.0f) f = 5.0f;
    w0 = TWO_PI * f / fs;
    cw = cosf(w0);
    al = sinf(w0) / (2.0f * Q);
    A = powf(10.0f, g_db / 40.0f);
    sa = 2.0f * sqrtf(A) * al;
    switch (type)
    {
        case BAND_PK:
            b0 = 1.0f + al * A; b1 = -2.0f * cw; b2 = 1.0f - al * A;
            a0 = 1.0f + al / A; a1 = -2.0f * cw; a2 = 1.0f - al / A;
            break;
        case BAND_LSC:
            b0 = A * ((A + 1.0f) - (A - 1.0f) * cw + sa);
            b1 = 2.0f * A * ((A - 1.0f) - (A + 1.0f) * cw);
            b2 = A * ((A + 1.0f) - (A - 1.0f) * cw - sa);
            a0 = (A + 1.0f) + (A - 1.0f) * cw + sa;
            a1 = -2.0f * ((A - 1.0f) + (A + 1.0f) * cw);
            a2 = (A + 1.0f) + (A - 1.0f) * cw - sa;
            break;
        case BAND_HSC:
            b0 = A * ((A + 1.0f) + (A - 1.0f) * cw + sa);
            b1 = -2.0f * A * ((A - 1.0f) + (A + 1.0f) * cw);
            b2 = A * ((A + 1.0f) + (A - 1.0f) * cw - sa);
            a0 = (A + 1.0f) - (A - 1.0f) * cw + sa;
            a1 = 2.0f * ((A - 1.0f) - (A + 1.0f) * cw);
            a2 = (A + 1.0f) - (A - 1.0f) * cw - sa;
            break;
        case BAND_LP:
        default:
            b0 = (1.0f - cw) / 2.0f; b1 = 1.0f - cw; b2 = b0;
            a0 = 1.0f + al; a1 = -2.0f * cw; a2 = 1.0f - al;
            break;
    }
    q->b[0] = b0 / a0; q->b[1] = b1 / a0; q->b[2] = b2 / a0; q->b[3] = a1 / a0; q->b[4] = a2 / a0;
}

static inline float bq_run(const char_bq_t *q, float z[2], float x)
{
    float y = q->b[0] * x + z[0];
    z[0] = q->b[1] * x - q->b[3] * y + z[1];
    z[1] = q->b[2] * x - q->b[4] * y;
    return y;
}

/* tanh, as the (3, 2) Pade approximant: within 2 %, flat from |u| = 3 */
static inline float tsat(float u)
{
    float u2;
    if (u >= 3.0f) return 1.0f;
    if (u <= -3.0f) return -1.0f;
    u2 = u * u;
    return u * (27.0f + u2) / (27.0f + 9.0f * u2);
}

static float tsat_slope(float u)
{
    float a = 9.0f - u * u, b = 27.0f + 9.0f * u * u;
    if (fabsf(u) >= 3.0f) return 0.0f;
    return 9.0f * a * a / (b * b);
}

static inline float sat(const char_design_t *d, float x)
{
    return (tsat(d->k * x + d->bias) - d->t_b) * d->norm;
}

static inline uint32_t hash32(uint32_t x)
{
    x ^= x >> 16; x *= 0x7FEB352Du;
    x ^= x >> 15; x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}

static inline float u01(uint32_t h)
{
    return (float)(h >> 8) * (1.0f / 16777216.0f);
}

static inline float white(uint32_t *s)
{
    uint32_t x = *s;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    *s = x;
    return (float)(int32_t) x * (1.0f / 2147483648.0f);
}

static float db_amp(float db)
{
    return powf(10.0f, db / 20.0f);
}

static int clamp100(int v)
{
    return (v < 0) ? 0 : (v > 100) ? 100 : v;
}

static int32_t q30f(float v)
{
    return (int32_t)(v * 1073741824.0f);
}

/* ---------------------------------------------------------------- design */
void char_design(char_design_t *d, int mode, int drive, int noise, int wow, float fs)
{
    float dr, nz, ww, kmax = 1.0f, bu = 0.0f;
    memset(d, 0, sizeof *d);
    if (mode < CHAR_TAPE || mode > CHAR_VINYL || fs <= 0.0f || fs > (float) CHAR_MAX_FS)
        return;
    dr = (float) clamp100(drive) / 100.0f;
    nz = (float) clamp100(noise) / 100.0f;
    ww = (float) clamp100(wow) / 100.0f;
    d->mode = mode;
    d->fs = fs;
    d->os = (fs <= 96000.0f);
    d->dc_a = 1.0f - TWO_PI * 5.0f / fs;

    switch (mode)
    {
        case CHAR_TAPE:
            kmax = 4.0f;
            bu = 0.05f;
            d->has_pre = 1;
            bq_rbj(&d->pre, BAND_HSC, 3000.0f, 3.0f + 5.0f * dr, 0.7f, fs);
            bq_rbj(&d->post[0], BAND_HSC, 3000.0f, -(3.0f + 5.0f * dr), 0.7f, fs);
            bq_rbj(&d->post[1], BAND_PK, 62.0f, 1.5f + 1.5f * dr, 1.4f, fs);
            bq_rbj(&d->post[2], BAND_LP, 19000.0f - 7000.0f * dr, 0.0f, 0.6f, fs);
            d->npost = 3;
            d->w_amp = 0.0012f * ww * fs / (TWO_PI * 0.9f);
            d->w_inc = 0.9f / fs;
            d->f_amp = 0.0005f * ww * fs / (TWO_PI * 6.3f);
            d->f_inc = 6.3f / fs;
            d->r_len = (unsigned)(0.25f * fs);
            d->r_amp = 0.0004f * ww * (float) d->r_len / 3.0f;     /* 0.04 % at the steepest */
            if (nz > 0.0f)
                d->hiss = db_amp(-80.0f + 25.0f * nz);
            d->hiss_a = expf(-TWO_PI * 1500.0f / fs);
            break;
        case CHAR_TUBE:
            kmax = 6.0f;
            bu = 0.35f;
            bq_rbj(&d->post[0], BAND_LSC, 150.0f, 1.0f, 0.7f, fs);
            bq_rbj(&d->post[1], BAND_LP, 18000.0f, 0.0f, 0.707f, fs);
            d->npost = 2;
            if (nz > 0.0f)
                d->hiss = db_amp(-96.0f + 20.0f * nz);
            d->hiss_a = expf(-TWO_PI * 1000.0f / fs);
            break;
        case CHAR_VINYL:
        default:
            kmax = 1.6f;
            bu = 0.15f;
            bq_rbj(&d->post[0], BAND_HSC, 10000.0f, -2.5f, 0.7f, fs);
            bq_rbj(&d->post[1], BAND_LP, 16500.0f, 0.0f, 0.707f, fs);
            bq_rbj(&d->post[2], BAND_LSC, 60.0f, 1.0f, 0.7f, fs);
            d->npost = 3;
            d->w_amp = 0.0015f * ww * fs / (TWO_PI * 0.555f);
            d->w_inc = 0.555f / fs;
            d->r_len = (unsigned)(0.6f * fs);                    /* a slightly warped record */
            d->r_amp = 0.0005f * ww * (float) d->r_len / 3.0f;
            if (nz > 0.0f)
            {
                d->surf = db_amp(-74.0f + 16.0f * nz);
                d->rumble = db_amp(-70.0f + 8.0f * nz);
                d->crk_p = (1.0f + 40.0f * nz) / fs;
                d->crk_amp = db_amp(-34.0f + 8.0f * nz);
            }
            d->surf_hp = expf(-TWO_PI * 300.0f / fs);
            d->surf_lp = 1.0f - expf(-TWO_PI * 5000.0f / fs);
            d->rumble_a = 1.0f - expf(-TWO_PI * 25.0f / fs);
            {
                float r = expf(-1.0f / (0.00018f * fs)), w = TWO_PI * 3200.0f / fs;
                if (w > 2.8f) w = 2.8f;
                d->crk_c1 = 2.0f * r * cosf(w);
                d->crk_c2 = r * r;
                r = expf(-1.0f / (0.0011f * fs));
                w = TWO_PI * 750.0f / fs;
                d->pop_c1 = 2.0f * r * cosf(w);
                d->pop_c2 = r * r;
            }
            d->xtalk_q30 = q30f(0.04f);                 /* -28 dB */
            d->monob_q30 = q30f(0.6f);                  /* bass below 150 Hz 60 % of the way to mono */
            d->monob_a_q30 = q30f(1.0f - expf(-TWO_PI * 150.0f / fs));
            break;
    }
    d->k = 0.3f + (kmax - 0.3f) * dr * sqrtf(dr);
    d->bias = bu;
    d->t_b = tsat(bu);
    d->norm = 1.0f / (d->k * tsat_slope(bu));
    if (d->r_len < 64) d->r_len = 64;
    d->wow = (d->w_amp + d->f_amp + d->r_amp) > 0.01f;
    if (d->wow)
    {
        float total = d->w_amp + 1.4f * d->f_amp + d->r_amp;
        float room = (float)(CHAR_DLY_LEN - 8);
        if (2.0f * total + 4.0f > room)
        {
            float s = (room - 4.0f) / (2.0f * total);
            d->w_amp *= s; d->f_amp *= s; d->r_amp *= s;
            total *= s;
        }
        d->d0 = ceilf(total) + 3.0f;
    }
}

void char_reset(char_state_t *s, unsigned ch)
{
    memset(s, 0, sizeof *s);
    s->rng = 0x2545F491u ^ (ch ? 0x9E3779B9u : 0x51ED270Bu);
}

/* the slow random drift: random points r_len apart joined smoothly (no steps in pitch), the
 * steepest slope 1.5 x 2 / r_len; the same in both cores */
static float drift(const char_design_t *d, uint32_t n)
{
    uint32_t blk = n / d->r_len;
    float a = u01(hash32(blk * 2654435761u + 17u)) * 2.0f - 1.0f;
    float b = u01(hash32((blk + 1) * 2654435761u + 17u)) * 2.0f - 1.0f;
    float t = (float)(n - blk * d->r_len) / (float) d->r_len;
    t = t * t * (3.0f - 2.0f * t);
    return a + (b - a) * t;
}

/* the modulated delay at control point n (every 32 samples; phases kept in the state, so both
 * cores compute exactly the same numbers) */
static float lfo_value(const char_design_t *d, const char_state_t *s, uint32_t n)
{
    float v = d->d0;
    if (d->w_amp > 0.0f) v += d->w_amp * sinf(TWO_PI * s->ph_w);
    if (d->f_amp > 0.0f) v += d->f_amp * (sinf(TWO_PI * s->ph_f) + 0.4f * sinf(TWO_PI * s->ph_q));
    if (d->r_amp > 0.0f) v += d->r_amp * drift(d, n);
    return v;
}

static void lfo_step(const char_design_t *d, char_state_t *s)
{
    s->ph_w += 32.0f * d->w_inc;
    s->ph_f += 32.0f * d->f_inc;
    s->ph_q += 32.0f * 1.73f * d->f_inc;
    if (s->ph_w >= 1.0f) s->ph_w -= 1.0f;
    if (s->ph_f >= 1.0f) s->ph_f -= 1.0f;
    if (s->ph_q >= 1.0f) s->ph_q -= 1.0f;
}

/* ---------------------------------------------------------------- per sample */
float char_process(char_state_t *s, const char_design_t *d, float x, unsigned ch)
{
    float y;
    uint32_t n = s->n++;

    if (d->has_pre)
        x = bq_run(&d->pre, s->pre, x);

    if (d->os)
    {
        /* 2x up: even = the input 12 samples back, odd = halfway to the next one. Doubled rings:
         * w[0] is the oldest of the last 24 inputs, w[23] the newest. */
        const float *w, *o, *e;
        float ev, od = 0.0f, a, b, z = 0.0f;
        unsigned p = s->px, q = s->pe;
        s->xh[p] = s->xh[p + HB_L] = x;
        w = &s->xh[p + 1];
        ev = w[CHAR_HB_TAPS - 1];
        for (int i = 0; i < CHAR_HB_TAPS; i++)
            od += s_hb[i] * (w[CHAR_HB_TAPS + i] + w[CHAR_HB_TAPS - 1 - i]);
        od *= 2.0f;
        a = sat(d, ev);
        b = sat(d, od);
        /* and down: 0.5 x the even sample 11 back + the halfband over the odd phase */
        s->vo[p] = s->vo[p + HB_L] = b;
        s->ve[q] = s->ve[q + CHAR_HB_TAPS] = a;
        o = &s->vo[p + 1];
        e = &s->ve[q + 1];
        for (int i = 0; i < CHAR_HB_TAPS; i++)
            z += s_hb[i] * (o[CHAR_HB_TAPS + i] + o[CHAR_HB_TAPS - 1 - i]);
        y = 0.5f * e[0] + z;
        s->px = (p + 1 == HB_L) ? 0 : p + 1;
        s->pe = (q + 1 == CHAR_HB_TAPS) ? 0 : q + 1;
    }
    else
        y = sat(d, x);

    /* DC blocker (the asymmetric curves make some) */
    {
        float v = y - s->dc_x + d->dc_a * s->dc_y;
        s->dc_x = y;
        s->dc_y = v;
        y = v;
    }

    for (int i = 0; i < d->npost; i++)
        y = bq_run(&d->post[i], s->post[i], y);

    if (d->wow)
    {
        unsigned wp = s->dpos;
        float pos, fr, y0, y1, y2, y3, c1, c2, c3;
        int ip;
        s->dly[wp & (CHAR_DLY_LEN - 1)] = y;
        if ((n & 31) == 0)
        {
            if (n == 0)
                s->dcur = lfo_value(d, s, 0);
            lfo_step(d, s);
            s->dstep = (lfo_value(d, s, n + 32) - s->dcur) / 32.0f;
        }
        s->dcur += s->dstep;
        pos = (float) wp - s->dcur;
        ip = (int) floorf(pos);
        fr = pos - (float) ip;
        y0 = s->dly[(unsigned)(ip - 1) & (CHAR_DLY_LEN - 1)];
        y1 = s->dly[(unsigned) ip & (CHAR_DLY_LEN - 1)];
        y2 = s->dly[(unsigned)(ip + 1) & (CHAR_DLY_LEN - 1)];
        y3 = s->dly[(unsigned)(ip + 2) & (CHAR_DLY_LEN - 1)];
        c1 = 0.5f * (y2 - y0);                      /* cubic Hermite */
        c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        y = ((c3 * fr + c2) * fr + c1) * fr + y1;
        s->dpos = wp + 1;
    }

    if (d->hiss > 0.0f)
    {
        float wn = white(&s->rng);
        s->hiss_z = d->hiss_a * (s->hiss_z + wn - s->hiss_w1);
        s->hiss_w1 = wn;
        y += d->hiss * s->hiss_z;
    }
    if (d->surf > 0.0f)
    {
        /* surface noise: white, high-passed at 300 Hz and low-passed at 5 kHz */
        float wn = white(&s->rng);
        s->surf_hp = d->surf_hp * (s->surf_hp + wn - s->surf_w1);
        s->surf_w1 = wn;
        s->surf_lp += d->surf_lp * (s->surf_hp - s->surf_lp);
        y += d->surf * s->surf_lp;
    }
    if (d->rumble > 0.0f)
    {
        /* rumble: the same in both channels (a hash of the sample count) */
        float sh = u01(hash32(n * 0x9E3779B1u + 3u)) * 2.0f - 1.0f;
        s->rum1 += d->rumble_a * (sh - s->rum1);
        s->rum2 += d->rumble_a * (s->rum1 - s->rum2);
        y += d->rumble * 4.0f * s->rum2;
    }
    if (d->crk_p > 0.0f)
    {
        /* crackle and pops: the same moments in both channels, a little different in level */
        uint32_t h = hash32(n ^ 0xA511E9B3u);
        float ex_c = 0.0f, ex_p = 0.0f, yc, yp;
        if (u01(h) < d->crk_p)
        {
            uint32_t h2 = hash32(h + 0x632BE5ABu);
            float a = d->crk_amp * (0.3f + 1.4f * u01(h2));
            a *= 0.75f + 0.5f * u01(hash32(h2 + 1u + ch));
            if (h2 & 1u)
                a = -a;
            if (u01(hash32(h2 + 7u)) < 0.06f)
                ex_p = 0.25f * a;                   /* a pop: lower, longer, louder overall */
            else
                ex_c = 0.6f * a;
        }
        yc = d->crk_c1 * s->crk1 - d->crk_c2 * s->crk2 + ex_c;
        s->crk2 = s->crk1;
        s->crk1 = yc;
        yp = d->pop_c1 * s->pop1 - d->pop_c2 * s->pop2 + ex_p;
        s->pop2 = s->pop1;
        s->pop1 = yp;
        y += yc + yp;
    }
    return y;
}

void char_stereo(char_stereo_t *s, const char_design_t *d, int32_t *l, int32_t *r)
{
    int32_t L, R, side, m, xl, xr;
    if (d->mode != CHAR_VINYL)
        return;
    L = *l;
    R = *r;
    side = (int32_t)(((int64_t) L - R) >> 1);
    s->lp += (int32_t)(((int64_t)(side - s->lp) * d->monob_a_q30) >> 30);
    m = (int32_t)(((int64_t) s->lp * d->monob_q30) >> 30);
    L -= m;
    R += m;
    xl = (int32_t)(((int64_t) R * d->xtalk_q30) >> 30);
    xr = (int32_t)(((int64_t) L * d->xtalk_q30) >> 30);
    *l = L + xl;
    *r = R + xr;
}
