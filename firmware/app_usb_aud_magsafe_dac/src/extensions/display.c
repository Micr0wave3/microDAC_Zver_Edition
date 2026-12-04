// MagSafe hi-fi DAC, firmware 3.2 (rev 3.2 board): display logic (see display.h).
//
// Spectrum: the analyser core on tile 1 publishes ten octave-band levels every 20 ms (dsp.c); the
// board controller fetches them every 25 ms. A band lights column l when its level reaches
// top - step * (7 - l) dBFS: with the defaults (-6 dBFS, 5 dB) that is -41 dBFS for the first
// green LED and -6 dBFS for the red one. Bars rise at once and fall one LED every 60 ms; a peak
// dot holds 0.7 s, then falls one LED every 100 ms.
// VU meter: left on rows 1-3, right on rows 6-8; 0 VU = -18 dBFS (sine-referenced RMS), columns
// at -20 -10 -7 -5 -3 -1 0 +3 VU, about 300 ms ballistics.
// Peak meter: same rows; columns at -40 -30 -20 -12 -6 -3 -1 -0.1 dBFS; instant attack, falls
// 20 dB in 1.5 s, a hold dot for 1.5 s.
// Spectrogram: one column every 100 ms, the newest at the red edge; a band is lit when it is
// within 12 dB of the loudest band of that slice (and above -60 dBFS).
// Beat: the bass bands' energy against its 1 s average; a beat triggers a ripple, a burst of bars
// or a scatter of sparks (the pattern changes every 16 beats).
// Life: Conway's rules on a 10 x 8 torus, a generation every 200 ms, reseeded when it dies,
// freezes, blinks in place or reaches 250 generations.
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "board.h"
#include "display.h"

#define DEF_BRIGHT          (5)
#define DEF_TOP_DB          (-6)
#define DEF_STEP_DB         (5)
#define FALL_MS             (60)            /* per LED */
#define PEAK_HOLD_MS        (700)
#define PEAK_FALL_MS        (100)
#define SWEEP_MS            (500)           /* power-up sweep */
#define PWM_FREQ_26K7       (2)             /* IS31FL3737B config D5:D3 = 010: 26.7 kHz, above audio */

#define IDLE_AFTER_MS       (10000)
#define IDLE_LIFE_MS        (300000)
#define OV_MODE_MS          (600)
#define OV_VOLUME_MS        (1500)
#define OV_EQ_MS            (2000)
#define OV_CHARGE_MS        (2400)
#define OV_CLIP_MS          (300)
#define SPECTRO_MS          (100)
#define LIFE_MS             (200)
#define LIFE_MAX_GEN        (250)

/* global current per brightness step; R_ISET = 33k gives 840 / 33k = 25 mA peak at 255, the
 * 12-line scan divides that by about 12.75: step 5 (64) is about 0.5 mA average per lit LED */
static const unsigned char s_gcc[9] = {0, 8, 16, 28, 44, 64, 96, 140, 200};
/* per-colour PWM: the yellow-green and yellow AlInGaP LEDs look brighter than the red one */
static const unsigned char s_pwm_level[DISP_LEVELS] = {150, 150, 150, 150, 150, 200, 200, 255};
/* meter scales, 0.01 dBFS per column */
static const int s_vu_cdb[DISP_LEVELS] = {-3800, -2800, -2500, -2300, -2100, -1900, -1800, -1500};
static const int s_pk_cdb[DISP_LEVELS] = {-4000, -3000, -2000, -1200, -600, -300, -100, -10};

static int      s_on, s_peaks = 1;
static unsigned s_bright = DEF_BRIGHT;
static int      s_top = DEF_TOP_DB, s_step = DEF_STEP_DB;
static unsigned s_mode = DM_SPECTRUM, s_idle_life = 1, s_ov = OV_ALL;
static float    s_bar[DISP_BANDS], s_peak[DISP_BANDS];
static unsigned s_hold[DISP_BANDS];
static unsigned s_sweep = 0, s_sweep_on = 0;
static unsigned char s_last[DISP_CTRL_BYTES];
static unsigned char s_rows[DISP_BANDS];    /* last frame, bit l = column l */
static uint32_t s_rng = 0x2545F491u;

/* meters */
static float    s_vu[2], s_ppm[2], s_ppm_hold[2];
static unsigned s_ppm_hold_ms[2];
/* spectrogram */
static unsigned char s_spg[DISP_BANDS];
static int      s_spg_max[DISP_BANDS];
static unsigned s_spg_ms;
/* beat */
static float    s_beat_avg;
static unsigned s_beat_since, s_beat_t, s_beat_n, s_beat_pat;
static unsigned char s_beat_len[DISP_BANDS], s_spark[DISP_BANDS];
/* life */
static unsigned char s_life[DISP_BANDS], s_life1[DISP_BANDS], s_life2[DISP_BANDS];
static unsigned s_life_ms, s_life_gen;
/* idle and overlays */
static unsigned s_quiet_ms, s_mode_ms, s_vol_ms, s_eq_ms, s_chg_ms, s_clip_ms;
static unsigned s_vol_n, s_vol_mute, s_charging;
static int      s_eq[DISP_BANDS];
static int      s_clips_seen = -1;

static uint32_t rnd(void)
{
    uint32_t x = s_rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s_rng = x;
    return x;
}

static void clear_state(void)
{
    memset(s_bar, 0, sizeof s_bar);
    memset(s_peak, 0, sizeof s_peak);
    memset(s_hold, 0, sizeof s_hold);
    memset(s_last, 0, sizeof s_last);
    memset(s_rows, 0, sizeof s_rows);
    memset(s_spg, 0, sizeof s_spg);
    memset(s_spark, 0, sizeof s_spark);
    memset(s_beat_len, 0, sizeof s_beat_len);
    memset(s_life, 0, sizeof s_life);
    s_vu[0] = s_vu[1] = s_ppm[0] = s_ppm[1] = s_ppm_hold[0] = s_ppm_hold[1] = -100.0f;
    s_ppm_hold_ms[0] = s_ppm_hold_ms[1] = 0;
    s_spg_ms = s_beat_since = s_beat_n = s_life_ms = s_life_gen = 0;
    s_beat_t = 100000;
    s_beat_avg = 0.0f;
    s_quiet_ms = 0;
    s_mode_ms = s_vol_ms = s_eq_ms = s_chg_ms = s_clip_ms = 0;
    for (int b = 0; b < DISP_BANDS; b++)
        s_spg_max[b] = DISP_NO_LEVEL;
    s_sweep_on = s_on;
    s_sweep = 0;
}

void disp_init(unsigned ui)
{
    unsigned b = (ui >> 8) & 0x0F, t = (ui >> 16) & 0xFF, st = (ui >> 24) & 0x0F;
    s_on = ui & 1;
    s_peaks = !((ui >> 1) & 1);
    s_bright = (b >= 1 && b <= 8) ? b : DEF_BRIGHT;
    s_top = (t >= 1 && t <= 31) ? -(int)(t - 1) : DEF_TOP_DB;
    s_step = (st >= 2 && st <= 10) ? (int) st : DEF_STEP_DB;
    clear_state();
}

void disp_init_opts(unsigned o)
{
    s_mode = (o & 7) < DM_COUNT ? (o & 7) : DM_SPECTRUM;
    s_idle_life = !((o >> 3) & 1);
    s_ov = OV_ALL & ~((o >> 4) & OV_ALL);
}

unsigned disp_ui(void)
{
    return (s_on ? 1u : 0u) | (s_peaks ? 0u : 2u) | (s_bright << 8) | ((unsigned)(1 - s_top) << 16)
         | ((unsigned) s_step << 24);
}

unsigned disp_opts(void)
{
    return (s_mode & 7) | (s_idle_life ? 0u : 8u) | (((~s_ov) & OV_ALL) << 4);
}

int disp_on(void)
{
    return s_on;
}

void disp_set(int on)
{
    s_on = on ? 1 : 0;
    clear_state();
}

unsigned disp_mode(void)
{
    return s_mode;
}

void disp_next_mode(void)
{
    s_mode = (s_mode + 1) % DM_COUNT;
    clear_state();
    s_sweep_on = 0;
    s_mode_ms = OV_MODE_MS;
}

void disp_seed(unsigned s)
{
    s_rng ^= s * 2654435761u;
    if (s_rng == 0)
        s_rng = 0x2545F491u;
}

int disp_param(unsigned key, int v)
{
    switch (key)
    {
        case P_DISP_BRIGHT: s_bright = (v < 1) ? 1 : (v > 8) ? 8 : (unsigned) v; return 1;
        case P_DISP_PEAK:   s_peaks = v ? 1 : 0; return 1;
        case P_DISP_TOP:    s_top = (v > 0) ? 0 : (v < -30) ? -30 : v; return 1;
        case P_DISP_STEP:   s_step = (v < 2) ? 2 : (v > 10) ? 10 : v; return 1;
        case P_DISP_MODE:
            s_mode = (v < 0 || v >= DM_COUNT) ? DM_SPECTRUM : (unsigned) v;
            clear_state();
            s_sweep_on = 0;
            return 1;
        case P_DISP_IDLE:   s_idle_life = v ? 1 : 0; return 1;
        case P_DISP_OVERLAY: s_ov = (unsigned) v & OV_ALL; return 1;
        default:            return 0;
    }
}

unsigned disp_gcc(void)
{
    return s_gcc[s_bright];
}

unsigned disp_config(int run)
{
    return (PWM_FREQ_26K7 << 3) | (run ? 1u : 0u);
}

void disp_led(unsigned band, unsigned level, unsigned *reg, unsigned *bit)
{
    unsigned cs = 10 - band, sw = 8 - level;        /* 1-based driver lines */
    *reg = 2 * (sw - 1) + (cs > 6 ? 1u : 0u);       /* CS1-CS6, then CS7-CS12, in bits 0-5 */
    *bit = (cs - 1) % 6;
}

unsigned disp_pwm_addr(unsigned band, unsigned level)
{
    unsigned cs = 10 - band, sw = 8 - level;
    return 16 * (sw - 1) + (cs - 1) + (cs > 6 ? 2u : 0u);   /* 0x06, 0x07 of each row are unused */
}

void disp_pwm(unsigned char pwm[DISP_PWM_BYTES])
{
    memset(pwm, 0, DISP_PWM_BYTES);
    for (unsigned b = 0; b < DISP_BANDS; b++)
        for (unsigned l = 0; l < DISP_LEVELS; l++)
            pwm[disp_pwm_addr(b, l)] = s_pwm_level[l];
}

unsigned disp_height(unsigned band)
{
    float h = (band < DISP_BANDS) ? s_bar[band] : 0.0f;
    return (unsigned)(h + 0.5f);
}

unsigned disp_row(unsigned band)
{
    return (band < DISP_BANDS) ? s_rows[band] : 0;
}

/* ---------------------------------------------------------------- overlays */
void disp_show_volume(unsigned atten_half, int mute)
{
    float frac = 1.0f - (float) atten_half / 120.0f;    /* 60 dB of range */
    if (frac < 0.0f) frac = 0.0f;
    s_vol_n = (unsigned)(frac * (float)(DISP_BANDS * DISP_LEVELS) + 0.5f);
    s_vol_mute = mute ? 1 : 0;
    if (s_ov & OV_VOLUME)
        s_vol_ms = OV_VOLUME_MS;
}

void disp_show_eq(const int half_db[DISP_BANDS])
{
    for (int b = 0; b < DISP_BANDS; b++)
        s_eq[b] = half_db[b];
    if (s_ov & OV_EQ)
        s_eq_ms = OV_EQ_MS;
}

void disp_charging(int on)
{
    if (on && !s_charging && (s_ov & OV_CHARGE))
        s_chg_ms = OV_CHARGE_MS;
    s_charging = on ? 1 : 0;
}

static unsigned dec(unsigned v, unsigned dt)
{
    return (v > dt) ? v - dt : 0;
}

/* ---------------------------------------------------------------- modes (into rows[]) */
static unsigned cols_from(int cdb, const int scale[DISP_LEVELS])
{
    unsigned n = 0;
    if (cdb > DISP_NO_LEVEL)
        for (int l = 0; l < DISP_LEVELS; l++)
            if (cdb >= scale[l])
                n = l + 1;
    return n;
}

static unsigned char bar(unsigned n)
{
    return (unsigned char)((n >= DISP_LEVELS) ? 0xFF : ((1u << n) - 1));
}

static void mode_spectrum(const int in[], unsigned dt, unsigned char rows[])
{
    if (s_sweep_on)
        s_sweep += dt;
    for (unsigned b = 0; b < DISP_BANDS; b++)
    {
        int h = 0, cdb = in[DI_BAND0 + b];
        if (cdb > DISP_NO_LEVEL)
            for (int l = 0; l < DISP_LEVELS; l++)
                if (cdb >= 100 * (s_top - s_step * (DISP_LEVELS - 1 - l)))
                    h = l + 1;
        if (s_sweep_on && s_sweep < SWEEP_MS)
        {
            /* a diagonal wipe, top band first: confirms the display is on even in silence */
            int t = (int) s_sweep - 25 * (int) b;
            int w = (t <= 0) ? 0 : (t >= 200) ? DISP_LEVELS : t * DISP_LEVELS / 200;
            if (w > h)
                h = w;
        }
        s_bar[b] -= (float) dt / (float) FALL_MS;
        if (s_bar[b] < (float) h)
            s_bar[b] = (float) h;
        if (s_bar[b] < 0.0f)
            s_bar[b] = 0.0f;
        if ((float) h >= s_peak[b])
        {
            s_peak[b] = (float) h;
            s_hold[b] = PEAK_HOLD_MS;
        }
        else if (s_hold[b] > dt)
            s_hold[b] -= dt;
        else
        {
            s_hold[b] = 0;
            s_peak[b] -= (float) dt / (float) PEAK_FALL_MS;
            if (s_peak[b] < s_bar[b])
                s_peak[b] = s_bar[b];
        }
        {
            unsigned n = (unsigned)(s_bar[b] + 0.5f), pk = (unsigned)(s_peak[b] + 0.5f);
            if (n > DISP_LEVELS) n = DISP_LEVELS;
            if (pk > DISP_LEVELS) pk = DISP_LEVELS;
            rows[b] = bar(n);
            if (s_peaks && pk > n)
                rows[b] |= (unsigned char)(1u << (pk - 1));
        }
    }
    if (s_sweep >= SWEEP_MS)
        s_sweep_on = 0;
}

static void meter_rows(unsigned char rows[], unsigned nl, unsigned nr, unsigned dl, unsigned dr)
{
    for (int b = 1; b <= 3; b++)
        rows[b] = bar(nl) | (unsigned char)(dl ? 1u << (dl - 1) : 0);
    for (int b = 6; b <= 8; b++)
        rows[b] = bar(nr) | (unsigned char)(dr ? 1u << (dr - 1) : 0);
}

static void mode_vu(const int in[], unsigned dt, unsigned char rows[])
{
    float a = 1.0f - expf(-(float) dt / 100.0f);       /* ~300 ms to settle */
    unsigned n[2];
    for (int c = 0; c < 2; c++)
    {
        float db = (in[DI_RMS_L + c] > DISP_NO_LEVEL) ? (float) in[DI_RMS_L + c] / 100.0f : -100.0f;
        float p = powf(10.0f, s_vu[c] / 10.0f), q = powf(10.0f, db / 10.0f);
        p += a * (q - p);
        s_vu[c] = (p > 1e-10f) ? 10.0f * log10f(p) : -100.0f;
        n[c] = cols_from((int)(s_vu[c] * 100.0f), s_vu_cdb);
    }
    meter_rows(rows, n[0], n[1], 0, 0);
}

static void mode_peak(const int in[], unsigned dt, unsigned char rows[])
{
    unsigned n[2], d[2];
    for (int c = 0; c < 2; c++)
    {
        float db = (in[DI_PK_L + c] > DISP_NO_LEVEL) ? (float) in[DI_PK_L + c] / 100.0f : -100.0f;
        s_ppm[c] -= 20.0f * (float) dt / 1500.0f;
        if (db > s_ppm[c])
            s_ppm[c] = db;
        if (s_ppm[c] >= s_ppm_hold[c])
        {
            s_ppm_hold[c] = s_ppm[c];
            s_ppm_hold_ms[c] = 1500;
        }
        else if ((s_ppm_hold_ms[c] = dec(s_ppm_hold_ms[c], dt)) == 0)
            s_ppm_hold[c] = s_ppm[c];
        n[c] = cols_from((int)(s_ppm[c] * 100.0f), s_pk_cdb);
        d[c] = s_peaks ? cols_from((int)(s_ppm_hold[c] * 100.0f), s_pk_cdb) : 0;
        if (d[c] <= n[c])
            d[c] = 0;
    }
    meter_rows(rows, n[0], n[1], d[0], d[1]);
}

static void mode_spectrogram(const int in[], unsigned dt, unsigned char rows[])
{
    for (int b = 0; b < DISP_BANDS; b++)
        if (in[DI_BAND0 + b] > s_spg_max[b])
            s_spg_max[b] = in[DI_BAND0 + b];
    s_spg_ms += dt;
    if (s_spg_ms >= SPECTRO_MS)
    {
        int top = DISP_NO_LEVEL;
        s_spg_ms = 0;
        for (int b = 0; b < DISP_BANDS; b++)
            if (s_spg_max[b] > top)
                top = s_spg_max[b];
        for (int b = 0; b < DISP_BANDS; b++)
        {
            int lit = s_spg_max[b] > -6000 && s_spg_max[b] >= top - 1200;
            s_spg[b] = (unsigned char)((s_spg[b] >> 1) | (lit ? 0x80 : 0));
            s_spg_max[b] = DISP_NO_LEVEL;
        }
    }
    for (int b = 0; b < DISP_BANDS; b++)
        rows[b] = s_spg[b];
}

static void mode_beat(const int in[], unsigned dt, unsigned char rows[])
{
    float e = 0.0f;
    for (int b = 0; b < 3; b++)
        if (in[DI_BAND0 + b] > DISP_NO_LEVEL)
            e += powf(10.0f, (float) in[DI_BAND0 + b] / 1000.0f);
    s_beat_avg += (e - s_beat_avg) * (float) dt / 1000.0f;
    s_beat_since += dt;
    s_beat_t += dt;
    if (e > 1.6f * s_beat_avg && e > 1e-6f && s_beat_since > 280)
    {
        s_beat_since = 0;
        s_beat_t = 0;
        if (++s_beat_n >= 16)
        {
            s_beat_n = 0;
            s_beat_pat = (s_beat_pat + 1) % 3;
        }
        if (s_beat_pat == 1)
            for (int b = 0; b < DISP_BANDS; b++)
                s_beat_len[b] = (unsigned char)(4 + rnd() % 5);
        else if (s_beat_pat == 2)
        {
            memset(s_spark, 0, sizeof s_spark);
            for (int k = 0; k < 14; k++)
                s_spark[rnd() % DISP_BANDS] |= (unsigned char)(1u << (rnd() % DISP_LEVELS));
        }
    }
    memset(rows, 0, DISP_BANDS);
    switch (s_beat_pat)
    {
        case 0:     /* a ripple from the middle */
            if (s_beat_t < 400)
            {
                float r = (float) s_beat_t / 400.0f * 6.5f;
                for (int b = 0; b < DISP_BANDS; b++)
                    for (int l = 0; l < DISP_LEVELS; l++)
                    {
                        float dy = (float) b - 4.5f, dx = ((float) l - 3.5f) * 1.25f;
                        float d = sqrtf(dx * dx + dy * dy);
                        if (fabsf(d - r) < 0.75f)
                            rows[b] |= (unsigned char)(1u << l);
                    }
            }
            break;
        case 1:     /* bars that fall back */
        {
            unsigned drop = s_beat_t / 50;
            for (int b = 0; b < DISP_BANDS; b++)
                rows[b] = bar(s_beat_len[b] > drop ? s_beat_len[b] - drop : 0);
            break;
        }
        default:    /* sparks */
            if (s_beat_t < 200)
                memcpy(rows, s_spark, DISP_BANDS);
            break;
    }
}

static void life_seed(void)
{
    for (int b = 0; b < DISP_BANDS; b++)
    {
        unsigned char v = 0;
        for (int l = 0; l < DISP_LEVELS; l++)
            if (rnd() % 100 < 35)
                v |= (unsigned char)(1u << l);
        s_life[b] = v;
    }
    memset(s_life1, 0xAA, sizeof s_life1);
    memset(s_life2, 0x55, sizeof s_life2);
    s_life_gen = 0;
}

static void life_step(void)
{
    unsigned char nx[DISP_BANDS];
    int alive = 0;
    for (int b = 0; b < DISP_BANDS; b++)
    {
        nx[b] = 0;
        for (int l = 0; l < DISP_LEVELS; l++)
        {
            int n = 0, me = (s_life[b] >> l) & 1;
            for (int db = -1; db <= 1; db++)
                for (int dl = -1; dl <= 1; dl++)
                    if (db || dl)
                    {
                        int bb = (b + db + DISP_BANDS) % DISP_BANDS, ll = (l + dl + DISP_LEVELS) % DISP_LEVELS;
                        n += (s_life[bb] >> ll) & 1;
                    }
            if (n == 3 || (me && n == 2))
            {
                nx[b] |= (unsigned char)(1u << l);
                alive++;
            }
        }
    }
    memcpy(s_life2, s_life1, DISP_BANDS);
    memcpy(s_life1, s_life, DISP_BANDS);
    memcpy(s_life, nx, DISP_BANDS);
    if (!alive || memcmp(s_life, s_life1, DISP_BANDS) == 0 || memcmp(s_life, s_life2, DISP_BANDS) == 0
        || ++s_life_gen >= LIFE_MAX_GEN)
        life_seed();
}

static void mode_life(unsigned dt, unsigned char rows[])
{
    int empty = 1;
    for (int b = 0; b < DISP_BANDS; b++)
        if (s_life[b]) empty = 0;
    if (empty)
        life_seed();
    s_life_ms += dt;
    if (s_life_ms >= LIFE_MS)
    {
        s_life_ms = 0;
        life_step();
    }
    memcpy(rows, s_life, DISP_BANDS);
}

/* ---------------------------------------------------------------- overlay pictures */
static void pic_volume(unsigned char rows[])
{
    memset(rows, 0, DISP_BANDS);
    if (s_vol_mute)
    {
        for (int b = 0; b < DISP_BANDS; b++)
        {
            int c = (b * 7 + 4) / 9;
            rows[b] = (unsigned char)((1u << c) | (1u << (7 - c)));
        }
        return;
    }
    for (unsigned i = 0; i < s_vol_n && i < DISP_BANDS * DISP_LEVELS; i++)
        rows[i / DISP_LEVELS] |= (unsigned char)(1u << (i % DISP_LEVELS));
}

static void pic_eq(unsigned char rows[])
{
    for (int b = 0; b < DISP_BANDS; b++)
    {
        int n = (s_eq[b] >= 0 ? s_eq[b] + 2 : s_eq[b] - 2) / 4;   /* 2 dB per LED */
        unsigned char v = 0x18;                                  /* the centre line */
        if (n > 3) n = 3;
        if (n < -3) n = -3;
        for (int k = 1; k <= n; k++) v |= (unsigned char)(1u << (4 + k));
        for (int k = 1; k <= -n; k++) v |= (unsigned char)(1u << (3 - k));
        rows[b] = v;
    }
}

static void pic_charge(unsigned char rows[])
{
    unsigned t = OV_CHARGE_MS - s_chg_ms, fill = t / 300;
    memset(rows, 0, DISP_BANDS);
    rows[2] = rows[7] = 0x7F;                   /* top and bottom of the battery */
    for (int b = 3; b <= 6; b++)
        rows[b] = 0x41;                         /* its sides */
    rows[4] |= 0x80;                            /* the terminal */
    rows[5] |= 0x80;
    if (fill > 5) fill = 5;
    for (int b = 3; b <= 6; b++)
        for (unsigned l = 1; l <= fill; l++)
            rows[b] |= (unsigned char)(1u << l);
    if (t >= 1800 && (t / 150) % 2)
        memset(rows, 0, DISP_BANDS);            /* full: blinks */
}

/* ---------------------------------------------------------------- frames */
static int render(const unsigned char rows[], unsigned char ctrl[DISP_CTRL_BYTES])
{
    memset(ctrl, 0, DISP_CTRL_BYTES);
    for (unsigned b = 0; b < DISP_BANDS; b++)
    {
        s_rows[b] = rows[b];
        for (unsigned l = 0; l < DISP_LEVELS; l++)
            if ((rows[b] >> l) & 1)
            {
                unsigned reg, bit;
                disp_led(b, l, &reg, &bit);
                ctrl[reg] |= (unsigned char)(1u << bit);
            }
    }
    if (memcmp(ctrl, s_last, DISP_CTRL_BYTES) == 0)
        return 0;
    memcpy(s_last, ctrl, DISP_CTRL_BYTES);
    return 1;
}

int disp_frame_in(const int in[DISP_IN_WORDS], unsigned dt, unsigned char ctrl[DISP_CTRL_BYTES])
{
    unsigned char rows[DISP_BANDS];
    unsigned playing = ((unsigned) in[DI_FLAGS] & ST_PLAYING) != 0;
    memset(rows, 0, sizeof rows);
    if (!s_on)
    {
        int changed;
        memset(ctrl, 0, DISP_CTRL_BYTES);
        changed = memcmp(ctrl, s_last, DISP_CTRL_BYTES) != 0;
        memset(s_last, 0, sizeof s_last);
        memset(s_rows, 0, sizeof s_rows);
        return changed;
    }
    /* clips: the red column for a moment */
    if (s_clips_seen >= 0 && in[DI_CLIPS] != s_clips_seen && (s_ov & OV_CLIP))
        s_clip_ms = OV_CLIP_MS;
    s_clips_seen = in[DI_CLIPS];
    s_quiet_ms = playing ? 0 : s_quiet_ms + dt;

    if (s_mode_ms)
    {
        s_mode_ms = dec(s_mode_ms, dt);
        for (int b = 0; b < DISP_BANDS; b++)
            rows[b] = (unsigned char)(1u << s_mode);   /* which mode: column 0 = spectrum ... */
    }
    else if (s_vol_ms)
    {
        s_vol_ms = dec(s_vol_ms, dt);
        pic_volume(rows);
    }
    else if (s_eq_ms)
    {
        s_eq_ms = dec(s_eq_ms, dt);
        pic_eq(rows);
    }
    else if (s_chg_ms)
    {
        s_chg_ms = dec(s_chg_ms, dt);
        pic_charge(rows);
    }
    else if (s_mode == DM_LIFE)
        mode_life(dt, rows);
    else if (s_quiet_ms >= IDLE_AFTER_MS && !s_sweep_on)
    {
        if (s_idle_life && s_quiet_ms < IDLE_AFTER_MS + IDLE_LIFE_MS)
            mode_life(dt, rows);
    }
    else
    {
        switch (s_mode)
        {
            case DM_VU:             mode_vu(in, dt, rows); break;
            case DM_PEAK:           mode_peak(in, dt, rows); break;
            case DM_SPECTROGRAM:    mode_spectrogram(in, dt, rows); break;
            case DM_BEAT:           mode_beat(in, dt, rows); break;
            default:                mode_spectrum(in, dt, rows); break;
        }
    }
    if (s_clip_ms)
    {
        s_clip_ms = dec(s_clip_ms, dt);
        for (int b = 0; b < DISP_BANDS; b++)
            rows[b] |= 0x80;
    }
    return render(rows, ctrl);
}

int disp_frame_rows(const unsigned char rows[DISP_BANDS], unsigned char ctrl[DISP_CTRL_BYTES])
{
    return render(rows, ctrl);
}

int disp_frame(const int cdb[DISP_BANDS], unsigned dt_ms, unsigned char ctrl[DISP_CTRL_BYTES])
{
    int in[DISP_IN_WORDS];
    for (int b = 0; b < DISP_BANDS; b++)
        in[DI_BAND0 + b] = cdb[b];
    in[DI_RMS_L] = in[DI_RMS_R] = in[DI_PK_L] = in[DI_PK_R] = DISP_NO_LEVEL;
    in[DI_CLIPS] = (s_clips_seen >= 0) ? s_clips_seen : 0;
    in[DI_FLAGS] = (int) ST_PLAYING;
    return disp_frame_in(in, dt_ms, ctrl);
}
