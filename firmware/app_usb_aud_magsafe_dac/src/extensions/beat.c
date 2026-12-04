// MagSafe hi-fi DAC, firmware 3.4: the beat tracker (see beat.h).
#include <math.h>
#include <string.h>
#include "beat.h"

#define UPDATE_HOPS     (32)                /* tempo and phase every 0.34 s */
#define PLL_GAIN        (0.25f)

static void bq_lp(float c[5], float fs, float f)
{
    float w = 6.2831853f * f / fs, cw = cosf(w), al = sinf(w) / (2.0f * 0.7071f), a0 = 1.0f + al;
    c[0] = (1.0f - cw) * 0.5f / a0;
    c[1] = (1.0f - cw) / a0;
    c[2] = c[0];
    c[3] = -2.0f * cw / a0;
    c[4] = (1.0f - al) / a0;
}

static void bq_hp(float c[5], float fs, float f)
{
    float w = 6.2831853f * f / fs, cw = cosf(w), al = sinf(w) / (2.0f * 0.7071f), a0 = 1.0f + al;
    c[0] = (1.0f + cw) * 0.5f / a0;
    c[1] = -(1.0f + cw) / a0;
    c[2] = c[0];
    c[3] = -2.0f * cw / a0;
    c[4] = (1.0f - al) / a0;
}

/* transposed direct form II */
static inline float bq(const float c[5], float s[2], float x)
{
    float y = c[0] * x + s[0];
    s[0] = c[1] * x - c[3] * y + s[1];
    s[1] = c[2] * x - c[4] * y;
    return y;
}

void beat_init(beat_t *b, float fs)
{
    memset(b, 0, sizeof *b);
    b->fs = (fs > 0.0f) ? fs : 48000.0f;
    b->hop = (unsigned)(b->fs / 93.75f + 0.5f);       /* 512 at 48 kHz */
    b->hop_s = (float) b->hop / b->fs;
    bq_lp(b->lpc, b->fs, 150.0f);
    bq_hp(b->hpc, b->fs, 3000.0f);
    b->ll = b->lh = -10.0f;
}

static inline float onset_at(const beat_t *b, unsigned hops_ago)
{
    return b->on[(b->w - 1 - hops_ago) % BEAT_HIST];
}

/* tempo by autocorrelation, phase by a comb; pulls the predictor into step */
static void update(beat_t *b)
{
    float ac[BEAT_LAG_MAX + 2], mean = 0.0f, e0 = 0.0f, best = 0.0f, lag;
    unsigned n = (b->w < BEAT_HIST) ? b->w : BEAT_HIST, bl = 0;
    float x[BEAT_HIST];

    if (n < 3 * BEAT_LAG_MAX)
        return;
    for (unsigned i = 0; i < n; i++)
    {
        /* smoothed over three hops, so a beat that falls between hops still lines up */
        float c = onset_at(b, n - 1 - i);
        float p = (i > 0) ? onset_at(b, n - i) : c, q = (i + 1 < n) ? onset_at(b, n - 2 - i) : c;
        x[i] = 0.5f * c + 0.25f * (p + q);
        mean += x[i];
    }
    mean /= (float) n;
    for (unsigned i = 0; i < n; i++)
    {
        x[i] -= mean;
        e0 += x[i] * x[i];
    }
    if (e0 < 1e-6f)
    {
        b->conf = 0;
        return;
    }
    for (unsigned l = BEAT_LAG_MIN - 1; l <= BEAT_LAG_MAX + 1; l++)
    {
        float a = 0.0f;
        for (unsigned i = l; i < n; i++)
            a += x[i] * x[i - l];
        ac[l] = a / (float)(n - l) * (float) n;
    }
    for (unsigned l = BEAT_LAG_MIN; l <= BEAT_LAG_MAX; l++)
    {
        /* prior: log-normal around 120 BPM (47 hops), an octave wide */
        float bpm = 60.0f / ((float) l * b->hop_s), r = log2f(bpm / 120.0f);
        float wgt = expf(-0.5f * r * r / (0.9f * 0.9f));
        float v = ac[l] * wgt;
        if (v > best)
        {
            best = v;
            bl = l;
        }
    }
    if (bl == 0 || ac[bl] <= 0.0f)
    {
        b->conf = 0;
        return;
    }
    {
        float y0 = ac[bl - 1], y1 = ac[bl], y2 = ac[bl + 1], d = y0 - 2.0f * y1 + y2;
        lag = (float) bl + ((d < 0.0f) ? 0.5f * (y0 - y2) / d : 0.0f);
    }
    b->conf = (unsigned)(100.0f * ac[bl] / e0 + 0.5f);
    if (b->conf > 100)
        b->conf = 100;
    /* follow tempo changes gently once it has one */
    b->period = (b->period > 0.0f && fabsf(lag - b->period) < 0.08f * b->period)
              ? 0.8f * b->period + 0.2f * lag : lag;

    /* phase: where a four-beat comb lines up best with the latest onsets */
    {
        unsigned P = (unsigned)(b->period + 0.5f), bp = 0;
        float bs = -1.0f, now = (float) b->w, ph, err;
        for (unsigned p = 0; p < P; p++)
        {
            float sc = 0.0f;
            for (unsigned k = 0; k < 4; k++)
            {
                unsigned a = p + (unsigned)((float) k * b->period + 0.5f);
                if (a + 1 < n)
                    sc += x[n - 1 - a] + 0.5f * (x[n - 1 - a - 1] + ((a > 0) ? x[n - a] : 0.0f));
            }
            if (sc > bs)
            {
                bs = sc;
                bp = p;
            }
        }
        ph = now - 0.5f - (float) bp;           /* the latest beat the comb sees, in hops (mid-hop) */
        if (b->next <= 0.0f)
            b->next = ph + b->period;
        else
        {
            /* the comb's beat nearest the prediction, and a step of the way towards it */
            float pr = b->next;
            while (ph + b->period * 0.5f < pr) ph += b->period;
            while (ph - b->period * 0.5f > pr) ph -= b->period;
            err = ph - pr;
            b->next = pr + PLL_GAIN * err;
        }
    }
}

int beat_push(beat_t *b, float x)
{
    float lo = bq(b->lpc, b->lp[0], bq(b->lpc, b->lp[1], x));
    float hi = bq(b->hpc, b->hp[0], x);
    int beat = 0;
    b->el += lo * lo;
    b->eh += hi * hi;
    b->n++;
    if (++b->hn >= b->hop)
    {
        float l1 = log10f(b->el + 1e-9f), l2 = log10f(b->eh + 1e-9f), o;
        o = ((l1 > b->ll) ? l1 - b->ll : 0.0f) + 0.6f * ((l2 > b->lh) ? l2 - b->lh : 0.0f);
        b->ll = l1;
        b->lh = l2;
        b->el = b->eh = 0.0f;
        b->hn = 0;
        b->on[b->w % BEAT_HIST] = o;
        b->w++;
        if (++b->upd >= UPDATE_HOPS)
        {
            b->upd = 0;
            update(b);
        }
    }
    if (b->period > 0.0f && b->next > 0.0f)
    {
        float now = (float) b->w + (float) b->hn / (float) b->hop;
        if (now >= b->next)
        {
            beat = (b->conf >= 10);
            b->next += b->period;
            if (b->next < now)
                b->next = now + b->period;      /* lost: start counting again */
        }
    }
    return beat;
}

unsigned beat_period_ms(const beat_t *b)
{
    return (b->period > 0.0f && b->conf >= 10) ? (unsigned)(b->period * b->hop_s * 1000.0f + 0.5f) : 0;
}

unsigned beat_conf(const beat_t *b)
{
    return b->conf;
}
