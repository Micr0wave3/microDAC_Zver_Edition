// MagSafe hi-fi DAC, firmware 3.1 (rev 3.2 board): spectrum display logic (see display.h).
//
// The analyser core on tile 1 publishes ten octave-band levels every 20 ms (dsp.c); the board
// controller fetches them every 25 ms and hands them here. A band lights level l when its level
// reaches top - step * (7 - l) dBFS: with the defaults (-6 dBFS, 5 dB) that is -41 dBFS for the
// first green LED and -6 dBFS for the red one. Bars rise at once and fall one LED every 60 ms; a
// peak dot holds 0.7 s, then falls one LED every 100 ms.
#include <string.h>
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

/* global current per brightness step; R_ISET = 33k gives 840 / 33k = 25 mA peak at 255, the
 * 12-line scan divides that by about 12.75: step 5 (64) is about 0.5 mA average per lit LED */
static const unsigned char s_gcc[9] = {0, 8, 16, 28, 44, 64, 96, 140, 200};
/* per-colour PWM: the yellow-green and yellow AlInGaP LEDs look brighter than the red one */
static const unsigned char s_pwm_level[DISP_LEVELS] = {150, 150, 150, 150, 150, 200, 200, 255};

static int      s_on, s_peaks = 1;
static unsigned s_bright = DEF_BRIGHT;
static int      s_top = DEF_TOP_DB, s_step = DEF_STEP_DB;
static float    s_bar[DISP_BANDS], s_peak[DISP_BANDS];
static unsigned s_hold[DISP_BANDS];
static unsigned s_sweep = 0, s_sweep_on = 0;
static unsigned char s_last[DISP_CTRL_BYTES];

void disp_init(unsigned ui)
{
    unsigned b = (ui >> 8) & 0x0F, t = (ui >> 16) & 0xFF, st = (ui >> 24) & 0x0F;
    s_on = ui & 1;
    s_peaks = !((ui >> 1) & 1);
    s_bright = (b >= 1 && b <= 8) ? b : DEF_BRIGHT;
    s_top = (t >= 1 && t <= 31) ? -(int)(t - 1) : DEF_TOP_DB;
    s_step = (st >= 2 && st <= 10) ? (int) st : DEF_STEP_DB;
    memset(s_bar, 0, sizeof s_bar);
    memset(s_peak, 0, sizeof s_peak);
    memset(s_hold, 0, sizeof s_hold);
    memset(s_last, 0, sizeof s_last);
    s_sweep_on = s_on;
    s_sweep = 0;
}

unsigned disp_ui(void)
{
    return (s_on ? 1u : 0u) | (s_peaks ? 0u : 2u) | (s_bright << 8) | ((unsigned)(1 - s_top) << 16)
         | ((unsigned) s_step << 24);
}

int disp_on(void)
{
    return s_on;
}

void disp_set(int on)
{
    s_on = on ? 1 : 0;
    memset(s_bar, 0, sizeof s_bar);
    memset(s_peak, 0, sizeof s_peak);
    memset(s_hold, 0, sizeof s_hold);
    memset(s_last, 0, sizeof s_last);
    s_sweep_on = s_on;
    s_sweep = 0;
}

int disp_param(unsigned key, int v)
{
    switch (key)
    {
        case P_DISP_BRIGHT: s_bright = (v < 1) ? 1 : (v > 8) ? 8 : (unsigned) v; return 1;
        case P_DISP_PEAK:   s_peaks = v ? 1 : 0; return 1;
        case P_DISP_TOP:    s_top = (v > 0) ? 0 : (v < -30) ? -30 : v; return 1;
        case P_DISP_STEP:   s_step = (v < 2) ? 2 : (v > 10) ? 10 : v; return 1;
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

int disp_frame(const int cdb[DISP_BANDS], unsigned dt_ms, unsigned char ctrl[DISP_CTRL_BYTES])
{
    memset(ctrl, 0, DISP_CTRL_BYTES);
    if (!s_on)
    {
        int changed = memcmp(ctrl, s_last, DISP_CTRL_BYTES) != 0;
        memset(s_last, 0, sizeof s_last);
        return changed;
    }
    if (s_sweep_on)
        s_sweep += dt_ms;
    for (unsigned b = 0; b < DISP_BANDS; b++)
    {
        int h = 0;
        if (cdb[b] > DISP_NO_LEVEL)
            for (int l = 0; l < DISP_LEVELS; l++)
                if (cdb[b] >= 100 * (s_top - s_step * (DISP_LEVELS - 1 - l)))
                    h = l + 1;
        if (s_sweep_on && s_sweep < SWEEP_MS)
        {
            /* a diagonal wipe, top band first: confirms the display is on even in silence */
            int t = (int) s_sweep - 25 * (int) b;
            int w = (t <= 0) ? 0 : (t >= 200) ? DISP_LEVELS : t * DISP_LEVELS / 200;
            if (w > h)
                h = w;
        }
        s_bar[b] -= (float) dt_ms / (float) FALL_MS;
        if (s_bar[b] < (float) h)
            s_bar[b] = (float) h;
        if (s_bar[b] < 0.0f)
            s_bar[b] = 0.0f;
        if ((float) h >= s_peak[b])
        {
            s_peak[b] = (float) h;
            s_hold[b] = PEAK_HOLD_MS;
        }
        else if (s_hold[b] > dt_ms)
            s_hold[b] -= dt_ms;
        else
        {
            s_hold[b] = 0;
            s_peak[b] -= (float) dt_ms / (float) PEAK_FALL_MS;
            if (s_peak[b] < s_bar[b])
                s_peak[b] = s_bar[b];
        }
        {
            unsigned n = (unsigned)(s_bar[b] + 0.5f), pk = (unsigned)(s_peak[b] + 0.5f);
            unsigned reg, bit;
            if (n > DISP_LEVELS) n = DISP_LEVELS;
            if (pk > DISP_LEVELS) pk = DISP_LEVELS;
            for (unsigned l = 0; l < n; l++)
            {
                disp_led(b, l, &reg, &bit);
                ctrl[reg] |= (unsigned char)(1u << bit);
            }
            if (s_peaks && pk > n)
            {
                disp_led(b, pk - 1, &reg, &bit);
                ctrl[reg] |= (unsigned char)(1u << bit);
            }
        }
    }
    if (s_sweep >= SWEEP_MS)
        s_sweep_on = 0;
    if (memcmp(ctrl, s_last, DISP_CTRL_BYTES) == 0)
        return 0;
    memcpy(s_last, ctrl, DISP_CTRL_BYTES);
    return 1;
}
