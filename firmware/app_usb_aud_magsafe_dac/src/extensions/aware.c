// MagSafe hi-fi DAC, firmware 3.4: own-voice detection for conversation awareness (see aware.h).
#include <math.h>
#include <string.h>
#include "aware.h"

#define CTL             (32)                /* control step, samples */
#define E_ABS           (5e-6f)             /* -50 dBFS (sine-referenced) */
#define OVER_FLOOR      (16.0f)             /* 12 dB above the noise floor */
#define OVER_LEAK       (4.0f)              /*  6 dB above the music's leakage */

static void bq_design(float c[5], float fs, float f, int hp)
{
    float w = 6.2831853f * f / fs, cw = cosf(w), al = sinf(w) / (2.0f * 0.7071f), a0 = 1.0f + al;
    c[0] = (hp ? (1.0f + cw) : (1.0f - cw)) * 0.5f / a0;
    c[1] = (hp ? -(1.0f + cw) : (1.0f - cw)) / a0;
    c[2] = c[0];
    c[3] = -2.0f * cw / a0;
    c[4] = (1.0f - al) / a0;
}

static inline float bq(const float c[5], float s[2], float x)
{
    float y = c[0] * x + s[0];
    s[0] = c[1] * x - c[3] * y + s[1];
    s[1] = c[2] * x - c[4] * y;
    return y;
}

void aware_init(aware_t *a, float fs)
{
    memset(a, 0, sizeof *a);
    a->fs = (fs > 0.0f) ? fs : 48000.0f;
    bq_design(a->c1, a->fs, 300.0f, 1);
    bq_design(a->c2, a->fs, 3000.0f, 0);
    a->a_e = 1.0f - expf(-1.0f / (0.010f * a->fs));
    a->nf = a->blk_min = 1e-7f;
    for (int i = 0; i < AW_BLOCKS; i++)
        a->mins[i] = 1e-7f;
    a->blk_len = (unsigned)(0.25f * a->fs / (float) CTL);
    a->coup = 0.01f;
    a->run_n = (unsigned)(0.120f * a->fs / (float) CTL);
    a->hold_n = (unsigned)(1.2f * a->fs / (float) CTL);
}

int aware_push(aware_t *a, float mic, float music_e)
{
    float y = bq(a->c2, a->s2, bq(a->c1, a->s1, mic));
    a->e += a->a_e * (y * y - a->e);
    if (++a->k < CTL)
        return a->voice;
    a->k = 0;
    /* noise floor: the smallest 10 ms energy over the last six quarter-seconds */
    if (a->e < a->blk_min)
        a->blk_min = a->e;
    if (++a->blk_n >= a->blk_len)
    {
        a->mins[a->blk_i] = a->blk_min;
        a->blk_i = (a->blk_i + 1) % AW_BLOCKS;
        a->blk_min = 1.0f;
        a->blk_n = 0;
    }
    a->nf = a->blk_min;
    for (int i = 0; i < AW_BLOCKS; i++)
        if (a->mins[i] < a->nf)
            a->nf = a->mins[i];
    if (a->nf < 1e-12f)
        a->nf = 1e-12f;
    {
        float leak = a->coup * music_e;
        int speech = a->e > E_ABS && a->e > OVER_FLOOR * a->nf && a->e > OVER_LEAK * leak;
        if (!a->voice && music_e > 1e-9f)
        {
            float r = a->e / music_e;
            a->coup += ((r < a->coup) ? 0.05f : 0.0005f) * (r - a->coup);
        }
        if (speech)
        {
            if (a->run < a->run_n)
                a->run++;
            if (a->run >= a->run_n)
            {
                a->voice = 1;
                a->hold = a->hold_n;
            }
        }
        else
        {
            a->run = 0;
            if (a->hold)
                a->hold--;
            else
                a->voice = 0;
        }
    }
    return a->voice;
}

void aware_music_init(aware_music_t *m, float fs)
{
    memset(m, 0, sizeof *m);
    if (fs <= 0.0f)
        fs = 48000.0f;
    bq_design(m->c1, fs, 300.0f, 1);
    bq_design(m->c2, fs, 3000.0f, 0);
    m->a_e = 1.0f - expf(-1.0f / (0.010f * fs));
}

float aware_music_push(aware_music_t *m, float x)
{
    float y = bq(m->c2, m->s2, bq(m->c1, m->s1, x));
    m->e += m->a_e * (y * y - m->e);
    return m->e;
}
