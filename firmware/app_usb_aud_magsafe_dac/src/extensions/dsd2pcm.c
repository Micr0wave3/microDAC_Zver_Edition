// MagSafe hi-fi DAC, firmware 3.5: DSD-to-PCM conversion (see dsd2pcm.h).
#include <string.h>
#include "dsd2pcm.h"
#include "dsd_fir.h"

#define NBYTES          (DSD_FIR_TAPS / 8)      /* 20: bytes of DSD per output sample */
#define NTAB            (NBYTES / 2)            /* 10 tables stored */

/* s_tab[j][b]: the filter's taps 8j ... 8j + 7 applied to byte b (bit 0 = the newest bit, a one
 * = +1, a zero = -1), Q30. Byte NBYTES - 1 - j uses s_tab[j][s_rev[b]] (the filter is symmetric). */
static int32_t s_tab[NTAB][256];
static uint8_t s_rev[256];

void dsd2pcm_init(void)
{
    for (unsigned b = 0; b < 256; b++)
    {
        unsigned r = 0;
        for (unsigned i = 0; i < 8; i++)
            if (b & (1u << i))
                r |= 0x80u >> i;
        s_rev[b] = (uint8_t) r;
    }
    for (unsigned j = 0; j < NTAB; j++)
        for (unsigned b = 0; b < 256; b++)
        {
            int64_t s = 0;
            for (unsigned i = 0; i < 8; i++)
            {
                int64_t h = dsd_fir_half[8 * j + i];
                s += (b & (1u << i)) ? h : -h;
            }
            s_tab[j][b] = (int32_t)((s + (s >= 0 ? 1 : -1)) / 2);     /* Q31 -> Q30, rounded */
        }
}

void dsd2pcm_reset(dsd2pcm_t *d)
{
    memset(d->h, DSD2PCM_SILENCE, sizeof d->h);
    d->p = 0;
}

int dsd2pcm_is_dop(uint32_t w)
{
    unsigned m = w >> 24;
    return m == 0x05 || m == 0xFA;
}

static inline void push(dsd2pcm_t *d, uint8_t b)
{
    unsigned p = (d->p - 1) & (DSD2PCM_HIST - 1);
    d->h[p] = b;
    d->h[p + DSD2PCM_HIST] = b;
    d->p = p;
}

int32_t dsd2pcm_word(dsd2pcm_t *d, uint32_t w)
{
    const uint8_t *x;
    int32_t acc = 0;

    if (dsd2pcm_is_dop(w))
    {
        push(d, (uint8_t)(w >> 16));            /* the older byte */
        push(d, (uint8_t)(w >> 8));
    }
    else
    {
        push(d, DSD2PCM_SILENCE);
        push(d, DSD2PCM_SILENCE);
    }
    x = &d->h[d->p];                            /* x[0] the newest byte ... x[19] the oldest */
    for (unsigned j = 0; j < NTAB; j++)
        acc += s_tab[j][x[j]] + s_tab[j][s_rev[x[NBYTES - 1 - j]]];
    /* |acc| <= the sum of |h| (1.3) in Q30: no overflow. Q30 -> Q31 with saturation. */
    if (acc >= (1 << 30))
        return INT32_MAX;
    if (acc < -(1 << 30))
        return INT32_MIN;
    return acc * 2;
}
