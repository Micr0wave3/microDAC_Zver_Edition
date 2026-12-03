// MagSafe hi-fi DAC, firmware 3.2: profile and personal-EQ packing (see profile.h).
#include <string.h>
#include "board.h"
#include "dsp.h"
#include "profile.h"

void profile_default(profile_t *p)
{
    memset(p, 0, sizeof *p);
    p->trim = TRIM_DEFAULT_HALF_DB;
    p->eq = EQ_DEFAULT_PRESET;
    p->xfeed = XFEED_DEFAULT;
    p->loud = LOUDNESS_DEFAULT;
    p->filter = DAC_FILTER_DEFAULT;
    p->flags = (SAFETY_LIMITER_DEFAULT ? PF_LIMIT : 0) | (SAFETY_AGC_DEFAULT ? PF_AGC : 0);
    p->lim_db = SAFETY_PEAK_DB_SPL;
    p->agc_db = SAFETY_AVG_DB_SPL;
}

void profile_clamp(profile_t *p)
{
    if (p->ohm > 0xFFFF) p->ohm = 0xFFFF;
    if (p->trim > TRIM_MAX_HALF_DB) p->trim = TRIM_MAX_HALF_DB;
    if (p->eq >= DSP_N_EQ) p->eq = 0;
    if (p->xfeed > 3) p->xfeed = 0;
    p->loud = p->loud ? 1 : 0;
    if (p->balance > 40) p->balance = 40;           /* +-20 dB */
    if (p->balance < -40) p->balance = -40;
    p->flags &= 0x7F;
    if (p->filter > 4) p->filter = DAC_FILTER_DEFAULT;
    if (p->sens != 0 && (p->sens < 70 || p->sens > 140)) p->sens = 0;
    if (p->lim_db < 70 || p->lim_db > 130) p->lim_db = SAFETY_PEAK_DB_SPL;
    if (p->agc_db < 60 || p->agc_db > 110) p->agc_db = SAFETY_AVG_DB_SPL;
    p->age &= 0xFFFF;
}

/* w0: ohm[15:0] trim[23:16] eq[27:24] xfeed[29:28] (3 = speakers, firmware 3.2) loud[30]
 * w1: balance[7:0] (signed) flags[15:8] filter[19:16] sens[31:24]
 * w2: lim_db[7:0] agc_db[15:8] age[31:16]
 * w3: magic[31:24] */
void profile_pack(const profile_t *p, unsigned w[PROFILE_WORDS])
{
    w[0] = (p->ohm & 0xFFFF) | ((p->trim & 0xFF) << 16) | ((p->eq & 0xF) << 24)
         | ((p->xfeed & 3) << 28) | ((p->loud & 1) << 30);
    w[1] = ((unsigned) p->balance & 0xFF) | ((p->flags & 0xFF) << 8) | ((p->filter & 0xF) << 16)
         | ((p->sens & 0xFF) << 24);
    w[2] = (p->lim_db & 0xFF) | ((p->agc_db & 0xFF) << 8) | ((p->age & 0xFFFF) << 16);
    w[3] = PROFILE_MAGIC << 24;
}

int profile_valid(const unsigned w[PROFILE_WORDS])
{
    return (w[3] >> 24) == PROFILE_MAGIC;
}

void profile_unpack(profile_t *p, const unsigned w[PROFILE_WORDS])
{
    p->ohm = w[0] & 0xFFFF;
    p->trim = (w[0] >> 16) & 0xFF;
    p->eq = (w[0] >> 24) & 0xF;
    p->xfeed = (w[0] >> 28) & 3;
    p->loud = (w[0] >> 30) & 1;
    p->balance = (int)(signed char)(w[1] & 0xFF);
    p->flags = (w[1] >> 8) & 0xFF;
    p->filter = (w[1] >> 16) & 0xF;
    p->sens = (w[1] >> 24) & 0xFF;
    p->lim_db = w[2] & 0xFF;
    p->agc_db = (w[2] >> 8) & 0xFF;
    p->age = (w[2] >> 16) & 0xFFFF;
    profile_clamp(p);
}

void profile_to_bytes(const profile_t *p, uint8_t b[PROFILE_BYTES])
{
    unsigned w[PROFILE_WORDS];
    profile_pack(p, w);
    for (int i = 0; i < PROFILE_WORDS; i++)
        for (int k = 0; k < 4; k++)
            b[4 * i + k] = (uint8_t)(w[i] >> (8 * k));
}

int profile_from_bytes(profile_t *p, const uint8_t b[PROFILE_BYTES])
{
    unsigned w[PROFILE_WORDS];
    for (int i = 0; i < PROFILE_WORDS; i++)
        w[i] = b[4 * i] | (b[4 * i + 1] << 8) | (b[4 * i + 2] << 16) | ((unsigned) b[4 * i + 3] << 24);
    if (!profile_valid(w))
        return 0;
    profile_unpack(p, w);
    return 1;
}

/* The CS43131 measures DC resistance in whole ohms. Two readings of the same pair can differ by
 * an ohm or so; allow 1 ohm or 4 %, whichever is larger. */
int profile_ohm_match(unsigned stored, unsigned measured)
{
    unsigned tol, d;
    if (stored == 0 || measured == 0)
        return 0;
    tol = stored / 25;
    if (tol < 1) tol = 1;
    d = (stored > measured) ? stored - measured : measured - stored;
    return d <= tol;
}

void custom_eq_default(custom_eq_t *c)
{
    memset(c, 0, sizeof *c);
}

/* ---------------------------------------------------------------- personal EQ */
const unsigned short pers_freq[PERS_BANDS] = {250, 500, 1000, 2000, 3000, 4000, 6000, 8000};

void pers_default(pers_eq_t *e)
{
    memset(e, 0, sizeof *e);
}

static int8_t clamp8(int v, int m)
{
    return (int8_t)((v > m) ? m : (v < -m) ? -m : v);
}

void pers_clamp(pers_eq_t *e)
{
    e->on = e->on ? 1 : 0;
    e->bal = clamp8(e->bal, PERS_BAL_MAX);
    for (int c = 0; c < 2; c++)
        for (int i = 0; i < PERS_BANDS; i++)
            e->gain[c][i] = clamp8(e->gain[c][i], PERS_GAIN_MAX);
}

/* w0: on[0] bal[15:8] magic[31:24]; w1-w2: left gains 0-3, 4-7 (byte 0 first); w3-w4: right */
void pers_pack(const pers_eq_t *e, unsigned w[PERS_WORDS])
{
    w[0] = (e->on & 1) | (((unsigned) e->bal & 0xFF) << 8) | (PERS_MAGIC << 24);
    for (int c = 0; c < 2; c++)
        for (int h = 0; h < 2; h++)
        {
            unsigned v = 0;
            for (int k = 0; k < 4; k++)
                v |= ((unsigned) e->gain[c][4 * h + k] & 0xFF) << (8 * k);
            w[1 + 2 * c + h] = v;
        }
}

int pers_unpack(pers_eq_t *e, const unsigned w[PERS_WORDS])
{
    if ((w[0] >> 24) != PERS_MAGIC)
        return 0;
    e->on = w[0] & 1;
    e->bal = (int8_t)((w[0] >> 8) & 0xFF);
    for (int c = 0; c < 2; c++)
        for (int i = 0; i < PERS_BANDS; i++)
            e->gain[c][i] = (int8_t)((w[1 + 2 * c + i / 4] >> (8 * (i % 4))) & 0xFF);
    pers_clamp(e);
    return 1;
}

void pers_to_bytes(const pers_eq_t *e, uint8_t b[PERS_BYTES])
{
    b[0] = e->on;
    b[1] = (uint8_t) e->bal;
    for (int c = 0; c < 2; c++)
        for (int i = 0; i < PERS_BANDS; i++)
            b[2 + PERS_BANDS * c + i] = (uint8_t) e->gain[c][i];
}

void pers_from_bytes(pers_eq_t *e, const uint8_t b[PERS_BYTES])
{
    e->on = b[0];
    e->bal = (int8_t) b[1];
    for (int c = 0; c < 2; c++)
        for (int i = 0; i < PERS_BANDS; i++)
            e->gain[c][i] = (int8_t) b[2 + PERS_BANDS * c + i];
    pers_clamp(e);
}

int pers_flat(const pers_eq_t *e)
{
    if (e->bal)
        return 0;
    for (int c = 0; c < 2; c++)
        for (int i = 0; i < PERS_BANDS; i++)
            if (e->gain[c][i])
                return 0;
    return 1;
}
