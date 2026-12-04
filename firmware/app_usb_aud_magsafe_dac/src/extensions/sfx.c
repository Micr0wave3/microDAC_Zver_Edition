// MagSafe hi-fi DAC, firmware 3.4: game sounds (see sfx.h).
#include <math.h>
#include <string.h>
#include "board.h"
#include "sfx.h"

#define W_SINE      (0)
#define W_SQUARE    (1)

typedef struct { uint16_t f0, f1, ms; uint8_t wave; } note_t;
#define NOTES       (4)

static const note_t s_tab[SFX_COUNT][NOTES] = {
    [SFX_TICK]    = {{2000, 2000, 14, W_SINE}},
    [SFX_TURN]    = {{1200, 1400, 26, W_SINE}},
    [SFX_EAT]     = {{600, 1250, 70, W_SQUARE}},
    [SFX_LINE]    = {{660, 660, 55, W_SQUARE}, {880, 880, 55, W_SQUARE}, {1320, 1320, 110, W_SQUARE}},
    [SFX_DROP]    = {{420, 180, 45, W_SINE}},
    [SFX_BOUNCE]  = {{900, 900, 22, W_SQUARE}},
    [SFX_POINT]   = {{1000, 1000, 60, W_SQUARE}, {1500, 1500, 120, W_SQUARE}},
    [SFX_PERFECT] = {{1320, 1320, 40, W_SINE}, {1760, 1760, 90, W_SINE}},
    [SFX_GOOD]    = {{990, 990, 60, W_SINE}},
    [SFX_MISS]    = {{196, 160, 140, W_SQUARE}},
    [SFX_OVER]    = {{660, 660, 120, W_SQUARE}, {523, 523, 120, W_SQUARE}, {392, 392, 120, W_SQUARE},
                     {262, 240, 400, W_SQUARE}},
    [SFX_START]   = {{523, 523, 80, W_SQUARE}, {659, 659, 80, W_SQUARE}, {784, 784, 80, W_SQUARE},
                     {1047, 1047, 160, W_SQUARE}},
};

/* cheap sine (two parabolas, about 0.1 % off) and soft clip (Pade tanh), for the stereo core */
static inline float fsin(float p)
{
    float x = ((p < 0.5f) ? p : p - 1.0f) * 6.2831853f, y;
    y = 1.2732395f * x - 0.4052847f * x * fabsf(x);
    return 0.225f * (y * fabsf(y) - y) + y;
}

static inline float soft(float u)
{
    if (u > 3.0f) return 1.0f;
    if (u < -3.0f) return -1.0f;
    return u * (27.0f + u * u) / (27.0f + 9.0f * u * u);
}

void sfx_init(sfx_t *s, float fs)
{
    float lvl = s->level;
    memset(s, 0, sizeof *s);
    s->fs = (fs > 0.0f) ? fs : 48000.0f;
    s->level = (lvl > 0.0f) ? lvl : powf(10.0f, (float) SFX_DB_DEFAULT / 20.0f);
    s->id = SFX_NONE;
}

void sfx_set_level(sfx_t *s, float dbfs)
{
    s->level = powf(10.0f, dbfs / 20.0f);
}

static void note_on(sfx_t *s)
{
    const note_t *t = &s_tab[s->id][s->note];
    float f0 = (float) t->f0, f1 = (float) t->f1;
    s->len = (unsigned)((float) t->ms * 0.001f * s->fs);
    if (s->len == 0)
        s->len = 1;
    s->n = 0;
    s->inc = f0 / s->fs;
    s->dinc = (f1 - f0) / s->fs / (float) s->len;
    s->wave = t->wave;
    s->env = 0.0f;
    s->att = 1.0f / (0.002f * s->fs);
    s->dec = expf(-4.6f / (float) s->len);          /* -40 dB by the end of the note */
}

void sfx_start(sfx_t *s, int id)
{
    if (id <= SFX_NONE || id >= SFX_COUNT || s_tab[id][0].ms == 0)
    {
        s->id = SFX_NONE;
        return;
    }
    s->id = id;
    s->note = 0;
    s->ph = 0.0f;
    note_on(s);
}

int sfx_active(const sfx_t *s)
{
    return s->id != SFX_NONE;
}

float sfx_next(sfx_t *s)
{
    float v, a;
    if (s->id == SFX_NONE)
        return 0.0f;
    /* envelope: linear 2 ms attack into the decay */
    if (s->n * s->att < 1.0f)
        a = (float) s->n * s->att;
    else
    {
        s->env = (s->env == 0.0f) ? 1.0f : s->env * s->dec;
        a = s->env;
    }
    v = fsin(s->ph);
    if (s->wave == W_SQUARE)
        v = soft(3.0f * v) * 0.8f;
    s->ph += s->inc;
    if (s->ph >= 1.0f)
        s->ph -= 1.0f;
    s->inc += s->dinc;
    if (++s->n >= s->len)
    {
        if (++s->note < NOTES && s_tab[s->id][s->note].ms)
            note_on(s);
        else
            s->id = SFX_NONE;
    }
    return v * a * s->level;
}
