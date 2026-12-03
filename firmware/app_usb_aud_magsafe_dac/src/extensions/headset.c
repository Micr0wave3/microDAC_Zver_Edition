// MagSafe hi-fi DAC, firmware 3.0: headset remote decoder, 3-pole / 4-pole detection and the
// MICBIAS calibration sequence (see headset.h for the circuit).
//
// Keys are classified by the contact voltage with MICBIAS at 2.75 V and R45 = 2.2k:
//   below  85 mV  ( < 70 ohm)  PLAY   one click Play/Pause, two Next, three Previous,
//                                     held 0.7 s the voice assistant (as phones do it)
//    85 - 219 mV  ( < 190 ohm) ASSIST voice assistant
//   219 - 377 mV  ( < 350 ohm) VOL+   held as long as it is pressed
//   377 - 733 mV  ( < 800 ohm) VOL-
//   above 860 mV  (> 1k)       idle (an electret mic draws 0.3-0.8 mA: 1-2.2 V)
// A level has to be seen on two ticks in a row (40 ms) before it counts. The mic is gated while a
// key is down and for 150 ms after, so the clicks don't reach the call.
//
// The scale (ADC counts per mV and the offset) comes from two MICBIAS levels measured with the
// jack empty; until then the nominal scale from the data sheet is used.
#include <stdint.h>
#include <math.h>
#include "headset.h"
#include "hid_buttons.h"

#define T                       (HS_TICK_MS)
#define V_PLAY                  (85)
#define V_ASSIST                (219)
#define V_VOLUP                 (377)
#define V_VOLDN                 (733)
#define V_IDLE                  (860)
#define SETTLE_MS               (300)       /* MICBIAS and C80 settle after a plug goes in */
#define DECIDE_MS               (2000)
#define LOW_3POLE_MS            (600)
#define HIGH_MIC_MS             (100)
#define STUCK_MS                (5000)      /* contact grounded this long: a 3-pole plug after all */
#define CLICK_WINDOW_MS         (400)
#define ASSIST_HOLD_MS          (700)
#define GATE_MS                 (150)
#define CAL_WAIT_MS             (500)
#define CAL_SETTLE_MS           (100)
#define CAL_MEAS_MS             (200)
#define STALE_MS                (100)

/* nominal scale: CH1 at -6 dB, 20k input behind R46's 22k, 2^23 counts = 5.94 V at the contact;
 * the input's own common mode shows as about +1.51 V (TLV320ADC3120 data sheet, section 8.3) */
#define NOM_COUNTS_PER_MV       (1412.2f)
#define NOM_OFFSET_MV           (1512.0f)
#define FULL_SCALE              (8388608)
#define VX_MV                   (1375.0f)   /* the input's internal common mode, for the cal points */

enum { K_NONE = 0, K_UNK, K_PLAY, K_ASSIST, K_VOLUP, K_VOLDN };

static float s_a = NOM_COUNTS_PER_MV, s_c = NOM_COUNTS_PER_MV * NOM_OFFSET_MV;
static int s_cal_ok;
static int s_mic_opt = 1, s_remote_opt = 1;
static int s_state, s_ms, s_low_ms, s_high_ms, s_mv, s_stale_ms;
static int s_key, s_cand, s_cand_n, s_play_ms, s_assist_sent, s_clicks, s_click_win, s_gate_ms;
static unsigned s_held, s_presses;
static int s_cal_phase, s_cal_ms, s_cal_n;
static int64_t s_cal_acc;
static int s_cal_lo;

static void reset_keys(void)
{
    s_key = s_cand = K_NONE;
    s_cand_n = s_play_ms = s_assist_sent = s_clicks = s_click_win = s_gate_ms = 0;
    s_held = 0;
}

void hs_init(void)
{
    s_state = HS_NONE;
    s_ms = s_low_ms = s_high_ms = s_stale_ms = 0;
    s_mv = 0;
    s_cal_phase = s_cal_ms = s_cal_n = 0;
    s_cal_acc = 0;
    s_presses = 0;
    reset_keys();
}

void hs_set_option(int mic_on, int remote_on)
{
    s_mic_opt = mic_on ? 1 : 0;
    s_remote_opt = remote_on ? 1 : 0;
    if (!s_remote_opt)
        reset_keys();
}

int hs_level_mv(int lvl)
{
    return (int) (((float) lvl - s_c) / s_a);
}

/* contact voltage with the jack empty: MICBIAS through R45 into the 42k of R46 + the ADC input */
static float empty_mv(float bias_mv)
{
    return (bias_mv * 42000.0f + VX_MV * 2200.0f) / 44200.0f;
}

int hs_calibrate(int lvl_lo, int lvl_hi)
{
    float vlo = empty_mv(HS_CAL_LO_MV), vhi = empty_mv(HS_CAL_HI_MV);
    float a = (float) (lvl_hi - lvl_lo) / (vhi - vlo);
    float c = (float) lvl_lo - a * vlo;
    float aa = a < 0 ? -a : a;
    int clip = FULL_SCALE - FULL_SCALE / 50;
    if (lvl_lo > clip || lvl_lo < -clip || lvl_hi > clip || lvl_hi < -clip)
        return -1;
    if (aa < NOM_COUNTS_PER_MV / 4 || aa > NOM_COUNTS_PER_MV * 4)
        return -1;
    if (c > (float) FULL_SCALE * 4 || c < -(float) FULL_SCALE * 4)
        return -1;
    s_a = a;
    s_c = c;
    s_cal_ok = 1;
    return 0;
}

static int classify(int mv)
{
    if (mv < V_PLAY)   return K_PLAY;
    if (mv < V_ASSIST) return K_ASSIST;
    if (mv < V_VOLUP)  return K_VOLUP;
    if (mv < V_VOLDN)  return K_VOLDN;
    if (mv > V_IDLE)   return K_NONE;
    return K_UNK;
}

static unsigned key_bit(int k)
{
    switch (k)
    {
        case K_PLAY:   return 1u << HID_BIT_PLAY;
        case K_ASSIST: return 1u << HID_BIT_ASSIST;
        case K_VOLUP:  return 1u << HID_BIT_VOLUP;
        case K_VOLDN:  return 1u << HID_BIT_VOLDN;
        default:       return 0;
    }
}

/* the remote, in the MIC state: returns the taps of this tick, keeps s_held */
static unsigned keys(int mv)
{
    unsigned went = 0;
    int c = classify(mv);

    if (c == s_cand)
    {
        if (s_cand_n < 1000) s_cand_n++;
    }
    else
    {
        s_cand = c;
        s_cand_n = 1;
    }
    if (s_cand_n >= 2 && s_cand != K_UNK && s_cand != s_key)
    {
        /* release of the old key */
        if (s_key == K_PLAY && !s_assist_sent)
        {
            s_clicks++;
            s_click_win = CLICK_WINDOW_MS;
        }
        s_held = 0;
        /* press of the new one */
        s_key = s_cand;
        if (s_key != K_NONE)
        {
            s_presses++;
            if (s_key == K_PLAY)
            {
                s_play_ms = 0;
                s_assist_sent = 0;
            }
            else
            {
                if (s_clicks)                       /* another key ends a click run */
                {
                    went |= (s_clicks == 1) ? 1u << HID_BIT_PLAY : (s_clicks == 2) ? 1u << HID_BIT_NEXT : 1u << HID_BIT_PREV;
                    s_clicks = 0;
                    s_click_win = 0;
                }
                went |= key_bit(s_key);
                if (s_key == K_VOLUP || s_key == K_VOLDN)
                    s_held = key_bit(s_key);
            }
        }
    }
    if (s_key == K_PLAY)
    {
        s_play_ms += T;
        if (s_play_ms >= ASSIST_HOLD_MS && !s_assist_sent)
        {
            went |= 1u << HID_BIT_ASSIST;
            s_assist_sent = 1;
            s_clicks = 0;
            s_click_win = 0;
        }
    }
    else if (s_click_win)
    {
        s_click_win -= T;
        if (s_click_win <= 0)
        {
            s_click_win = 0;
            went |= (s_clicks == 1) ? 1u << HID_BIT_PLAY : (s_clicks == 2) ? 1u << HID_BIT_NEXT : 1u << HID_BIT_PREV;
            s_clicks = 0;
        }
    }
    if (s_key != K_NONE)
        s_gate_ms = GATE_MS;
    else if (s_gate_ms)
        s_gate_ms = (s_gate_ms > T) ? s_gate_ms - T : 0;
    return went;
}

static void calibrate_step(int lvl, int fresh, unsigned out[HS_OUT_N])
{
    if (!fresh)
    {
        s_stale_ms += T;
        if (s_stale_ms >= STALE_MS && s_cal_phase >= 1 && s_cal_phase <= 4)
            s_cal_phase = 0, s_cal_ms = 0;          /* the ADC stopped: start over */
    }
    else
        s_stale_ms = 0;
    switch (s_cal_phase)
    {
        case 0:
            if (fresh && (s_cal_ms += T) >= CAL_WAIT_MS)
                s_cal_phase = 1, s_cal_ms = 0;
            break;
        case 1:
        case 3:
            if ((s_cal_ms += T) >= CAL_SETTLE_MS)
            {
                s_cal_phase++;
                s_cal_ms = 0;
                s_cal_acc = 0;
                s_cal_n = 0;
            }
            break;
        case 2:
        case 4:
            if (fresh)
            {
                s_cal_acc += lvl;
                s_cal_n++;
            }
            if ((s_cal_ms += T) >= CAL_MEAS_MS && s_cal_n)
            {
                int mean = (int) (s_cal_acc / s_cal_n);
                if (s_cal_phase == 2)
                {
                    s_cal_lo = mean;
                    s_cal_phase = 3;
                }
                else
                {
                    (void) hs_calibrate(s_cal_lo, mean);
                    s_cal_phase = 5;
                }
                s_cal_ms = 0;
            }
            break;
        default:
            break;
    }
    out[HS_OUT_BIAS] = (s_cal_phase == 3 || s_cal_phase == 4) ? 1u : 0u;
}

int hs_tick(int plugged, int lvl, int fresh, unsigned out[HS_OUT_N])
{
    unsigned old_held = s_held;
    out[HS_OUT_HELD] = out[HS_OUT_WENT] = out[HS_OUT_BIAS] = 0;
    if (fresh)
        s_mv = hs_level_mv(lvl);

    if (!plugged)
    {
        if (s_state != HS_NONE)
        {
            s_state = HS_NONE;
            reset_keys();
            s_cal_phase = 0;
            s_cal_ms = 0;
        }
        calibrate_step(lvl, fresh, out);
        out[HS_OUT_HELD] = 0;
        return old_held != 0;
    }

    if (s_cal_phase >= 1 && s_cal_phase <= 4)
        s_cal_phase = 0;                            /* plugged mid-way: drop it, bias back to VREF */
    if (s_cal_phase != 5)
        s_cal_ms = 0;

    switch (s_state)
    {
        case HS_NONE:
            s_state = HS_SETTLE;
            s_ms = s_low_ms = s_high_ms = 0;
            reset_keys();
            break;
        case HS_SETTLE:
            s_ms += T;
            if (s_ms > SETTLE_MS && fresh)
            {
                if (s_mv < V_PLAY)       { s_low_ms += T; s_high_ms = 0; }
                else if (s_mv > V_IDLE)  { s_high_ms += T; s_low_ms = 0; }
                else                     { s_low_ms = s_high_ms = 0; }
            }
            if (s_high_ms >= HIGH_MIC_MS)
                s_state = HS_MIC;
            else if (s_low_ms >= LOW_3POLE_MS)
                s_state = HS_3POLE;
            else if (s_ms >= DECIDE_MS)
                s_state = (s_mv > V_VOLDN) ? HS_MIC : HS_3POLE;
            if (s_state == HS_MIC)
                reset_keys();
            break;
        case HS_3POLE:
            if (fresh && s_mv > V_IDLE)
            {
                if ((s_high_ms += T) >= 3 * HIGH_MIC_MS)
                {
                    s_state = HS_MIC;
                    reset_keys();
                }
            }
            else
                s_high_ms = 0;
            break;
        case HS_MIC:
            if (s_remote_opt && fresh)
                out[HS_OUT_WENT] = keys(s_mv);
            else if (s_gate_ms)
                s_gate_ms = (s_gate_ms > T) ? s_gate_ms - T : 0;
            if (s_key == K_PLAY && s_play_ms >= STUCK_MS)
            {
                s_state = HS_3POLE;                 /* grounded for good: no mic after all */
                s_high_ms = 0;
                reset_keys();
            }
            break;
        default:
            s_state = HS_NONE;
            break;
    }
    out[HS_OUT_HELD] = s_held;
    return (out[HS_OUT_WENT] != 0) || (s_held != old_held);
}

int hs_state(void)
{
    return s_state;
}

int hs_mic_live(void)
{
    return s_mic_opt && s_state == HS_MIC && s_key == K_NONE && s_gate_ms == 0;
}

int hs_last_mv(void)
{
    return s_mv;
}

int hs_calibrated(void)
{
    return s_cal_ok;
}

unsigned hs_presses(void)
{
    return s_presses;
}

unsigned hs_peak_ddb(unsigned peak)
{
    float d;
    if (peak == 0)
        return 0xFFFF;
    d = -200.0f * log10f((float) peak / 1073741824.0f);
    if (d < 0) d = 0;
    if (d > 65534.0f) d = 65534.0f;
    return (unsigned) d;
}
