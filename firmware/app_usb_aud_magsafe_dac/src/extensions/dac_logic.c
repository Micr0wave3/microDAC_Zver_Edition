// MagSafe hi-fi DAC, firmware 3.4: the DAC controller's decisions (tile 1). See dac_logic.h.
//
// Gain staging. The phone's volume is applied by the CS43131 (0.5 dB steps, after the DSP), so
// the USB stream reaches the DAC untouched at any volume: DoP works at any volume, and the DSP
// never loses resolution to the volume control. The DAC volume register gets
//
//     phone attenuation + trim + balance - giveback
//
// where giveback is the headroom the DSP took (EQ pre-gain, loudness, compressor make-up),
// handed back as long as there is attenuation to take it from. During a bank change the DAC uses
// the smaller giveback of the old and the new bank, so a change can dip the level for a moment
// but never makes it jump up.
//
// Level estimate. SPL of a digital full-scale sine at the DAC's 0 dB = headphone sensitivity
// (dB SPL per Vrms, set per headphone or assumed from the measured load) + the full-scale output
// voltage (1, 1.41 or 1.73 Vrms). Everything here that talks about dB SPL is that estimate.
//
// Hearing safety. The peak limiter's digital threshold is the set limit minus the SPL the
// current DAC gain would give at full scale; when even full scale stays under the limit the
// limiter is left out of the chain (bit-exact), with hysteresis so the path doesn't flap. The
// optional average limiter works the same way on the RMS level. The analyser core integrates
// the A-weighted exposure against the WHO weekly allowance (80 dB(A) for 40 hours).
//
// Loudness. With loudness on, bass is raised by 0.4 dB for every dB the estimated music level
// (-18 dBFS RMS) sits below 83 dB SPL, up to 12 dB, and treble by a third of that.
//
// Personal EQ. The hearing test's per-ear gains (0 ... +12 dB) take their largest boost off as
// pre-gain, which the DAC gives back like the EQ's; the ear balance turns one ear down digitally.
//
// Upsampling. The setting, DoP (always at the stream rate), the self-measurement and the
// upsampler's own load guard decide the ratio; dsp_ups.c restarts the hub's I2S side on a change.
//
// Firmware 3.4. Character (tape / tube / vinyl) joins the bank up to CHAR_MAX_FS. The convolution
// engine joins it once it's built for the stream rate: a room IR takes the crossfeed's place,
// and the engine's level against the IR's own is given back like the EQ's pre-gain (a negative
// giveback, when the engine had to raise a quiet IR, turns the DAC down by as much). Tile 0 owns
// the IR in flash and sends it again when the rate changes (EV_CONV_RELOAD). Conversation
// awareness, the call sidetone and the game sounds are runtime settings of the stereo core.
#include <string.h>
#include <math.h>
#include "board.h"
#include "profile.h"
#include "dsp.h"
#include "dsp_ups.h"
#include "meas.h"
#include "conv.h"
#include "dac_logic.h"

#define REG_MAX                 (0xFE)      /* -127 dB */
#define LIM_ON_BELOW_DB         (0.0f)      /* add the limiter when full scale would exceed the limit */
#define LIM_OFF_ABOVE_DB        (3.0f)      /* ... and drop it once there are 3 dB to spare */
#define LIM_OFF_HOLD_MS         (10000)
#define OVERLOAD_TICKS          (2)
#define DOSE_EVENT_MS           (60000)
#define LOUD_REF_DB_SPL         (83.0f)
#define LOUD_SLOPE              (0.4f)
#define LOUD_MAX_DB             (12.0f)
#define COMP_MAKEUP_DB          (6.0f)

static profile_t    P;
static custom_eq_t  CEQ;
static unsigned     s_fs = 0;
static unsigned     s_host[2] = {0, 0}, s_host_mute = 0;
static int          s_ohm = -1;
static unsigned     s_range = 0;
static unsigned     s_gen_mode = GEN_OFF, s_gen_freq = 1000, s_gen_ch = 3;
static int          s_gen_level = -20;
static int          s_spectrum = 0;
static int          s_display = 0;     /* rev 2.5 spectrum display: fast bands wanted */
static unsigned     s_opt_idle = IDLE_TIMEOUT_S, s_opt_pause = PAUSE_ON_UNPLUG, s_opt_auto = AUTO_GAIN;
static unsigned     s_hpf = DAC_HPF_ENABLE;
static int          s_dsp_off = 0;

/* derived */
static unsigned     s_regs[DL_NREGS];
static float        s_loud_db = 0.0f, s_loud_sent = -1.0f;
static unsigned     s_loud_fs = 0;
static int          s_lim_needed = 0;
static unsigned     s_lim_clear_ms = 0;
static float        s_lim_thr = 30.0f, s_agc_thr = 30.0f;
static unsigned     s_overload_fs = 0, s_overload_count = 0, s_over_ticks = 0;
static int          s_dsp_pending = 1;
static dsp_cfg_t    s_cfg;
static dsp_stats_t  s_st;
static unsigned     s_uptime_ms = 0;
static float        s_dose_base = 0.0f, s_dose_zero = 0.0f;
static unsigned     s_play_base = 0, s_play_zero = 0;
static unsigned     s_dose_ms = 0, s_dose_due = 0;
static float        s_dose_last_sent = -1.0f;
static int          s_lost_cdb = 0;
static unsigned     s_ticks_seen[4] = {0, 0, 0, 0};
static pers_eq_t    PE;
static int          s_mic_hpf = MIC_HPF_DEFAULT, s_mic_gate = MIC_GATE_DEFAULT, s_mic_agc = MIC_AGC_DEFAULT;
static int          s_mic_target = -20;
static int          s_mic_line = 0;
static unsigned     s_dop_clear_ms = 0;
static int          s_curve_due = 0;
static int          s_meas_run = 0, s_meas_mic = -1, s_meas_gen = 0;
static meas_out_t   s_mo;
static unsigned     s_clips_last = 0, s_clip_ms = 0;
/* firmware 3.4 */
static int          s_chr = CHAR_OFF, s_chr_drive = CHAR_DRIVE_DEFAULT, s_chr_noise = CHAR_NOISE_DEFAULT;
static int          s_chr_wow = CHAR_WOW_DEFAULT;
static int          s_conv_pend = 0, s_conv_reload = 0, s_conv_ready = 0;
static int          s_aware = AWARE_DEFAULT, s_duck_db = DUCK_DB_DEFAULT, s_talk_db = TALK_DB_DEFAULT;
static int          s_sidetone = SIDETONE_DEFAULT, s_call = 0, s_ns_route = 0;
static int          s_sfx_db = SFX_DB_DEFAULT, s_game_on = 0;

/* ---------------------------------------------------------------- helpers */
static unsigned sens_dbv(void)
{
    if (P.sens)
        return P.sens;
    if (s_ohm > 0 && s_ohm <= 50)
        return SENS_IEM_DBV;
    if (s_ohm > 50 && s_ohm <= 120)
        return SENS_MID_DBV;
    return SENS_HIGH_DBV;
}

/* SPL of a digital full-scale sine with the DAC at 0 dB */
static float spl_fs_db(void)
{
    static const float vfs_db[3] = {0.0f, 3.0103f, 4.7712f};    /* 1, 1.41, 1.73 Vrms */
    return (float) sens_dbv() + vfs_db[s_range > 2 ? 2 : s_range];
}

static unsigned clampu(int v, int lo, int hi)
{
    return (unsigned)((v < lo) ? lo : (v > hi) ? hi : v);
}

/* the static EQ for the current preset */
static void eq_bands(dsp_cfg_t *c)
{
    if (P.eq == DSP_EQ_CUSTOM && CEQ.count)
    {
        int n = 0;
        for (int i = 0; i < CEQ.count && i < CUSTOM_BANDS; i++)
        {
            const custom_band_t *b = &CEQ.band[i];
            if (b->type == BAND_OFF)
                continue;
            c->band[n].type = b->type;
            c->band[n].freq = (float) b->freq;
            c->band[n].gain_db = (float) b->gain_ddb / 10.0f;
            c->band[n].q = (float) b->q20 / 20.0f;
            n++;
        }
        c->nb = n;
        c->pre_db = (float) CEQ.preamp_ddb / 10.0f;
        if (c->pre_db > 0.0f) c->pre_db = 0.0f;
    }
    else
        dsp_preset(P.eq == DSP_EQ_CUSTOM ? 0 : P.eq, c->band, &c->nb, &c->pre_db);
}

/* user attenuation per channel, 0.5 dB: phone + trim + balance */
static void user_atten(unsigned u[2])
{
    int bal = s_meas_run ? 0 : P.balance;       /* the measurement shows the hardware's balance */
    unsigned bl = (bal > 0) ? (unsigned) bal : 0;
    unsigned br = (bal < 0) ? (unsigned)(-bal) : 0;
    u[0] = s_host[0] + P.trim + bl;
    u[1] = s_host[1] + P.trim + br;
}

/* giveback in 0.5 dB for one bank */
static int giveback_half(int giveback_cdb, int loud)
{
    float db = (float) giveback_cdb / 100.0f + (loud ? s_loud_db : 0.0f);
    /* negative only when the convolution engine raised a quiet IR: the DAC turns down instead */
    return (int) floorf(db * 2.0f + 0.5f);
}

static void compute_regs(void)
{
    unsigned u[2];
    int gb, lost = 0;
    int gb_act = giveback_half(dsp_active_giveback_cdb(), dsp_active_loud());
    int gb_req = giveback_half(dsp_requested_giveback_cdb(), dsp_requested_loud());

    gb = dsp_busy() ? ((gb_act < gb_req) ? gb_act : gb_req) : gb_act;
    user_atten(u);
    for (int c = 0; c < 2; c++)
    {
        int v = (int) u[c] - gb;
        if (v < 0 && -v > lost) lost = -v;
        s_regs[DL_VOL_A + c] = clampu(v, 0, REG_MAX);
    }
    s_lost_cdb = lost * 50;
    /* DSD path: no DSP, so no giveback */
    s_regs[DL_DSD_A] = clampu((int) u[0], 0, REG_MAX);
    s_regs[DL_DSD_B] = clampu((int) u[1], 0, REG_MAX);
    s_regs[DL_MUTE] = (s_host_mute || (s_host[0] >= REG_MAX && s_host[1] >= REG_MAX)) ? 1 : 0;
    {
        static const unsigned filt[5] = {0x40, 0xC0, 0x00, 0x80, 0x20};
        s_regs[DL_FILT] = filt[P.filter > 4 ? 2 : P.filter] | (s_hpf ? 0x02 : 0x00);
    }
    s_regs[DL_PATH2] = s_meas_run ? 0 : ((P.flags & PF_INV_L) ? 0x08 : 0) | ((P.flags & PF_INV_R) ? 0x04 : 0)
                     | ((P.flags & PF_SWAP) ? 0x02 : 0);
}

/* DAC gain (dB, <= 0) of the louder channel from the registers */
static float dac_gain_db(void)
{
    unsigned a = s_regs[DL_VOL_A], b = s_regs[DL_VOL_B];
    return -0.5f * (float)((a < b) ? a : b);
}

/* ---------------------------------------------------------------- the DSP request */
static int pers_in(void)
{
    return PE.on && !pers_flat(&PE);
}

static void build_cfg(dsp_cfg_t *c, int with_lim)
{
    memset(c, 0, sizeof *c);
    c->fs = s_fs;
    if (s_meas_run)
    {
        /* self-measurement: nothing but the generator, at full scale ahead of the DAC */
        c->gen = GEN_SINE;
        return;
    }
    eq_bands(c);
    if (pers_in())
    {
        float peak = 0.0f;
        c->pers = 1;
        for (int ch = 0; ch < 2; ch++)
            for (int i = 0; i < PERS_BANDS; i++)
            {
                c->pers_db[ch][i] = 0.5f * (float) PE.gain[ch][i];
                if (c->pers_db[ch][i] > peak)
                    peak = c->pers_db[ch][i];
            }
        c->pers_bal_db = 0.5f * (float) PE.bal;
        c->pre_db -= peak;
    }
    c->loud = P.loud ? 1 : 0;
    c->mono = (P.flags & PF_MONO) ? 1 : 0;
    c->xfeed = (int) P.xfeed;
    c->comp = (P.flags & PF_COMP) ? 1 : 0;
    c->agc = (P.flags & PF_AGC) ? 1 : 0;
    c->lim = with_lim;
    c->gen = (int) s_gen_mode;
    if (s_chr != CHAR_OFF && s_fs <= CHAR_MAX_FS)
    {
        c->chr = s_chr;
        c->chr_drive = s_chr_drive;
        c->chr_noise = s_chr_noise;
        c->chr_wow = s_chr_wow;
    }
    /* the mix stage: awareness with a headset mic, the sidetone on a call, a game's sounds */
    c->mix = (s_mic_line && (s_aware || (s_call && s_sidetone < 0))) || s_game_on;
    if (conv_ready_for(s_fs))
    {
        c->conv = 1;
        if (conv_kind() != CONV_KIND_EQ2)
            c->xfeed = 0;                       /* a measured room instead of the simulated one */
    }
    c->giveback_db = -c->pre_db + (c->comp ? COMP_MAKEUP_DB : 0.0f)
                   + ((c->xfeed == 3 && s_fs <= BINAURAL_MAX_FS) ? 3.0f : 0.0f)
                   - (c->conv ? (float) conv_norm_cdb() / 100.0f : 0.0f);
    c->bypass = s_dsp_off || (s_overload_fs != 0 && s_overload_fs == s_fs);
}

/* would the peak limiter have work to do at this volume, with this bank? */
static float lim_threshold_db(float giveback_db)
{
    unsigned u[2];
    int gb = (int)(giveback_db * 2.0f + 0.5f);
    float g;
    user_atten(u);
    {
        int v0 = (int) u[0] - gb, v1 = (int) u[1] - gb;
        int v = (v0 < v1) ? v0 : v1;
        if (v < 0) v = 0;
        if (v > REG_MAX) v = REG_MAX;
        g = -0.5f * (float) v;
    }
    return (float) P.lim_db - spl_fs_db() - g;
}

static void update_dsp(unsigned ms)
{
    dsp_cfg_t c;
    float thr;

    if (s_fs == 0)
        return;
    build_cfg(&c, 0);
    thr = lim_threshold_db(c.giveback_db + (c.loud ? s_loud_db : 0.0f));
    if (!(P.flags & PF_LIMIT) || s_regs[DL_MUTE] || s_meas_run)
        s_lim_needed = 0;
    else if (thr < LIM_ON_BELOW_DB || s_gen_mode != GEN_OFF)
    {
        s_lim_needed = 1;
        s_lim_clear_ms = 0;
    }
    else if (s_lim_needed && thr > LIM_OFF_ABOVE_DB)
    {
        s_lim_clear_ms += ms;
        if (s_lim_clear_ms >= LIM_OFF_HOLD_MS)
            s_lim_needed = 0;
    }
    else
        s_lim_clear_ms = 0;
    c.lim = s_lim_needed;
    s_cfg = c;
    if (dsp_apply(&c))
        s_dsp_pending = 0;
}

static void update_loudness(void)
{
    float b = 0.0f;
    if (P.loud)
    {
        /* the listener's level: phone volume and trim, not balance or giveback */
        unsigned hmin = (s_host[0] < s_host[1]) ? s_host[0] : s_host[1];
        float g_user = -0.5f * (float)(hmin + P.trim);
        float music = spl_fs_db() + g_user - 18.0f;
        b = LOUD_SLOPE * (LOUD_REF_DB_SPL - music);
        if (b < 0.0f) b = 0.0f;
        if (b > LOUD_MAX_DB) b = LOUD_MAX_DB;
    }
    s_loud_db = b;
    if (s_fs && (s_loud_fs != s_fs || fabsf(b - s_loud_sent) >= 0.25f))
    {
        float hi = b / 3.0f;
        dsp_set_loudness(s_fs, b, hi > 4.0f ? 4.0f : hi);
        s_loud_sent = b;
        s_loud_fs = s_fs;
    }
}

static void update_limits(void)
{
    float g = dac_gain_db();
    float fsdb = spl_fs_db();
    s_lim_thr = (float) P.lim_db - fsdb - g;
    s_agc_thr = (float) P.agc_db - fsdb - g - 3.0103f;
    dsp_set_limits(s_lim_thr, s_agc_thr);
    dsp_set_spl_offset(s_regs[DL_MUTE] ? -1000.0f : fsdb + g);
}

/* everything that follows from a settings or volume change */
static unsigned refresh(void)
{
    unsigned old[DL_NREGS];
    unsigned m = 0;
    memcpy(old, s_regs, sizeof old);
    update_loudness();
    compute_regs();
    update_limits();
    if (memcmp(old, s_regs, 5 * sizeof(unsigned)) != 0) m |= CH_VOL;
    if (old[DL_FILT] != s_regs[DL_FILT]) m |= CH_FILTER;
    if (old[DL_PATH2] != s_regs[DL_PATH2]) m |= CH_PATH;
    s_dsp_pending = 1;
    return m | CH_DSP;
}

static void aware_send(void)
{
    dsp_set_aware(s_aware, s_duck_db, s_talk_db, s_sidetone, s_call);
}

/* ---------------------------------------------------------------- inputs */
void dl_init(void)
{
    profile_default(&P);
    custom_eq_default(&CEQ);
    pers_default(&PE);
    meas_init();
    dsp_set_mic_opts(s_mic_hpf, s_mic_gate, s_mic_agc, s_mic_target);
    aware_send();
    dsp_set_sfx_level(s_sfx_db);
    memset(s_regs, 0, sizeof s_regs);
    s_regs[DL_VOL_A] = s_regs[DL_VOL_B] = s_regs[DL_DSD_A] = s_regs[DL_DSD_B] = P.trim;
    s_regs[DL_FILT] = 0xFF;                     /* force the first write */
    s_regs[DL_PATH2] = 0xFF;
    (void) refresh();
}

void dl_set_fs(unsigned fs)
{
    if (fs != s_fs)
    {
        s_fs = fs;
        s_overload_fs = 0;
        s_over_ticks = 0;
        s_dsp_pending = 1;
        /* the IR is built for one rate: a new one needs it from tile 0 again (not for a pause) */
        if (fs && (conv_rate(fs) || s_conv_pend))
        {
            s_conv_reload = 1;
            s_conv_pend = 0;
        }
    }
}

/* ---------------------------------------------------------------- firmware 3.4: the IR */
unsigned dl_conv_load(unsigned kind, unsigned paths, unsigned taps, unsigned fs_ir, int gain_cdb)
{
    if (s_fs == 0)
    {
        conv_unload();
        s_conv_pend = 1;                        /* built once a stream gives it a rate */
        return 0;
    }
    s_conv_pend = 0;
    return conv_load_begin(kind, paths, taps, fs_ir, s_fs, gain_cdb);
}

void dl_conv_data(unsigned w[], unsigned n)
{
    conv_load_data(w, n);
}

void dl_conv_done(void)
{
    conv_load_end();
}

void dl_conv_off(void)
{
    conv_unload();
    s_conv_pend = 0;
    s_conv_reload = 0;
}

int dl_take_conv_reload(void)
{
    int r = s_conv_reload;
    s_conv_reload = 0;
    return r;
}

unsigned dl_host_volume(unsigned l_half, unsigned r_half, unsigned mute)
{
    s_host[0] = (l_half > REG_MAX) ? REG_MAX : l_half;
    s_host[1] = (r_half > REG_MAX) ? REG_MAX : r_half;
    s_host_mute = mute ? 1 : 0;
    return refresh();
}

unsigned dl_load_result(int ohm)
{
    unsigned code;
    s_ohm = ohm;
    if (!s_opt_auto)
        code = 2;
    else if (ohm < 0 || ohm <= 50)
        code = 0;                               /* unknown: the safest setting for IEMs */
    else if (ohm <= 120)
        code = 1;
    else
        code = 2;
    s_range = code;
    return refresh() | CH_GAIN;
}

unsigned dl_unplugged(void)
{
    s_ohm = -1;
    return 0;
}

unsigned dl_range_code(void)
{
    return s_range;
}

static unsigned eq_next(int dir)
{
    unsigned n = DSP_N_EQ, e = P.eq;
    for (unsigned i = 0; i < n; i++)
    {
        e = (e + (dir > 0 ? 1 : n - 1)) % n;
        if (e != DSP_EQ_CUSTOM || CEQ.count)
            break;
    }
    return e;
}

unsigned dl_cmd(unsigned cmd, unsigned fb[2])
{
    fb[0] = 0;
    fb[1] = 0;
    switch (cmd)
    {
        case CMD_TRIM_UP:
        case CMD_TRIM_DOWN:
        {
            int limit = 0;
            if (cmd == CMD_TRIM_UP)
            {
                if (P.trim >= TRIM_STEP_HALF_DB) P.trim -= TRIM_STEP_HALF_DB;
                else { limit = (P.trim == 0); P.trim = 0; }
            }
            else
            {
                if (P.trim + TRIM_STEP_HALF_DB <= TRIM_MAX_HALF_DB) P.trim += TRIM_STEP_HALF_DB;
                else { limit = 1; P.trim = TRIM_MAX_HALF_DB; }
            }
            fb[0] = FB_TRIM;
            fb[1] = limit;
            break;
        }
        case CMD_EQ_NEXT:
        case CMD_EQ_PREV:
            P.eq = eq_next(cmd == CMD_EQ_NEXT ? 1 : -1);
            fb[0] = FB_EQ;
            fb[1] = P.eq;
            s_curve_due = 1;
            break;
        case CMD_XFEED_CYCLE:
            P.xfeed = (P.xfeed + 1) % 4;
            fb[0] = FB_XFEED;
            fb[1] = P.xfeed;
            break;
        case CMD_LOUD_TOGGLE:
            P.loud = !P.loud;
            fb[0] = FB_LOUD;
            fb[1] = P.loud;
            break;
        case CMD_COMP_TOGGLE:
            P.flags ^= PF_COMP;
            fb[0] = FB_COMP;
            fb[1] = (P.flags & PF_COMP) ? 1 : 0;
            break;
        case CMD_DOSE_RESET:
            s_dose_base = 0.0f;
            s_dose_zero = s_st.dose_pa2s;
            s_play_base = 0;
            s_play_zero = s_st.play_s;
            s_dose_due = 1;
            fb[0] = FB_DOSE_RESET;
            return 0;
        case CMD_MEAS_START:
        case CMD_MEAS_FORCE:
            if (!s_meas_run)
            {
                meas_start(cmd == CMD_MEAS_FORCE ? MO_FORCE : 0);
                s_meas_run = 1;
                ups_hold(UPS_HOLD_MEAS, 1);
                dsp_meas_enable(1);
                fb[0] = FB_MEAS;
                fb[1] = 1;
            }
            return refresh() | CH_PATH;
        case CMD_MEAS_ABORT:
            meas_abort();
            return 0;
        default:
            return 0;
    }
    s_overload_fs = 0;                          /* a new setting gets a new try */
    return refresh() | CH_PROFILE;
}

unsigned dl_set_param(unsigned key, int v, unsigned fb[2])
{
    unsigned prof = CH_PROFILE;
    fb[0] = 0;
    fb[1] = 0;
    switch (key)
    {
        case P_TRIM:        P.trim = clampu(v, 0, TRIM_MAX_HALF_DB); break;
        case P_EQ:          P.eq = clampu(v, 0, DSP_N_EQ - 1); s_curve_due = 1; break;
        case P_XFEED:       P.xfeed = clampu(v, 0, 3); break;
        case P_LOUD:        P.loud = v ? 1 : 0; break;
        case P_BALANCE:     P.balance = (v > 40) ? 40 : (v < -40) ? -40 : v; break;
        case P_MONO:        P.flags = v ? (P.flags | PF_MONO) : (P.flags & ~PF_MONO); break;
        case P_SWAP:        P.flags = v ? (P.flags | PF_SWAP) : (P.flags & ~PF_SWAP); break;
        case P_INV_L:       P.flags = v ? (P.flags | PF_INV_L) : (P.flags & ~PF_INV_L); break;
        case P_INV_R:       P.flags = v ? (P.flags | PF_INV_R) : (P.flags & ~PF_INV_R); break;
        case P_FILTER:      P.filter = clampu(v, 0, 4); break;
        case P_SENS:        P.sens = (v == 0) ? 0 : clampu(v, 70, 140); break;
        case P_LIMIT:       P.flags = v ? (P.flags | PF_LIMIT) : (P.flags & ~PF_LIMIT); break;
        case P_LIMIT_DB:    P.lim_db = clampu(v, 70, 130); break;
        case P_AGC:         P.flags = v ? (P.flags | PF_AGC) : (P.flags & ~PF_AGC); break;
        case P_AGC_DB:      P.agc_db = clampu(v, 60, 110); break;
        case P_COMP:        P.flags = v ? (P.flags | PF_COMP) : (P.flags & ~PF_COMP); break;

        case P_CUSTOM_PREAMP:   CEQ.preamp_ddb = (int16_t)((v > 0) ? 0 : (v < -300) ? -300 : v); prof = 0; break;
        case P_CUSTOM_COUNT:    CEQ.count = (uint8_t) clampu(v, 0, CUSTOM_BANDS); prof = 0; break;
        case P_GEN_MODE:        s_gen_mode = clampu(v, GEN_OFF, GEN_BURST); prof = 0; break;
        case P_GEN_FREQ:        s_gen_freq = clampu(v, 1, 40000); prof = 0; break;
        case P_GEN_LEVEL:       s_gen_level = (v > 0) ? 0 : (v < -120) ? -120 : v; prof = 0; break;
        case P_GEN_CH:          s_gen_ch = clampu(v, 0, 3); prof = 0; break;
        case P_SPECTRUM:        s_spectrum = v ? 1 : 0; dsp_set_spectrum(s_spectrum); return 0;
        case P_DISPLAY:         s_display = v ? 1 : 0; dsp_set_display(s_display); return 0;
        case P_DOSE_BASE:       s_dose_base = (float)(unsigned) v / 1000.0f; s_dose_zero = s_st.dose_pa2s; return 0;
        case P_PLAY_BASE:       s_play_base = (unsigned) v; s_play_zero = s_st.play_s; return 0;
        case P_IDLE_S:          s_opt_idle = clampu(v, 5, 3600); return 0;
        case P_PAUSE_UNPLUG:    s_opt_pause = v ? 1 : 0; return 0;
        case P_AUTO_GAIN:       s_opt_auto = v ? 1 : 0; return 0;
        case P_HPF:             s_hpf = v ? 1 : 0; prof = 0; break;
        case P_DSP_OFF:         s_dsp_off = v ? 1 : 0; prof = 0; break;
        case P_UPSAMPLE:        ups_set_enable(v); return 0;
        case P_DSD_PCM:         dsp_set_dsd_pcm(v); return 0;
        case P_MIC_HPF:         s_mic_hpf = v ? 1 : 0; dsp_set_mic_opts(s_mic_hpf, s_mic_gate, s_mic_agc, s_mic_target); return 0;
        case P_MIC_GATE:        s_mic_gate = v ? 1 : 0; dsp_set_mic_opts(s_mic_hpf, s_mic_gate, s_mic_agc, s_mic_target); return 0;
        case P_MIC_AGC:         s_mic_agc = v ? 1 : 0; dsp_set_mic_opts(s_mic_hpf, s_mic_gate, s_mic_agc, s_mic_target); return 0;
        case P_MIC_TARGET:      s_mic_target = (v > -10) ? -10 : (v < -30) ? -30 : v;
                                dsp_set_mic_opts(s_mic_hpf, s_mic_gate, s_mic_agc, s_mic_target); return 0;
        case P_PERS:            PE.on = v ? 1 : 0; prof = 0; break;
        case P_GEN_TRIGGER:     dsp_gen_trigger(); return 0;
        /* firmware 3.4: global (tile 0 keeps them) */
        case P_CHAR:            s_chr = clampu(v, CHAR_OFF, CHAR_VINYL); prof = 0; break;
        case P_CHAR_DRIVE:      s_chr_drive = clampu(v, 0, 100); prof = 0; break;
        case P_CHAR_NOISE:      s_chr_noise = clampu(v, 0, 100); prof = 0; break;
        case P_CHAR_WOW:        s_chr_wow = clampu(v, 0, 100); prof = 0; break;
        case P_AWARE:           s_aware = clampu(v, 0, 2); aware_send(); s_dsp_pending = 1; return 0;
        case P_DUCK_DB:         s_duck_db = clampu(v, 6, 30); aware_send(); return 0;
        case P_TALK_DB:         s_talk_db = (v > 12) ? 12 : (v < -20) ? -20 : v; aware_send(); return 0;
        case P_SIDETONE:        s_sidetone = (v >= 0) ? 0 : (v < -40) ? -40 : (v > -6) ? -6 : v; aware_send();
                                s_dsp_pending = 1; return 0;
        case P_CALL:            s_call = v ? 1 : 0; aware_send(); s_dsp_pending = 1; return 0;
        case P_NS_ROUTE:        s_ns_route = v ? 1 : 0; dsp_set_ns_route(s_ns_route); return 0;
        case P_SFX_DB:          s_sfx_db = (v > -6) ? -6 : (v < -40) ? -40 : v; dsp_set_sfx_level(s_sfx_db); return 0;
        case P_SFX:             dsp_sfx((unsigned) v); return 0;
        case P_GAME_ON:         s_game_on = v ? 1 : 0; dsp_set_beat(s_game_on); s_dsp_pending = 1; return 0;
        default:
            return 0;
    }
    profile_clamp(&P);
    if (key == P_GEN_MODE || key == P_GEN_FREQ || key == P_GEN_LEVEL || key == P_GEN_CH)
        dsp_set_generator((float) s_gen_freq, (float) s_gen_level, s_gen_ch);
    s_overload_fs = 0;
    return refresh() | prof;
}

unsigned dl_set_band(unsigned idx, unsigned type, unsigned freq_hz, int gain_ddb, unsigned q_milli)
{
    custom_band_t *b;
    if (idx >= CUSTOM_BANDS)
        return 0;
    b = &CEQ.band[idx];
    b->type = (uint8_t)((type > BAND_HP) ? BAND_OFF : type);
    b->freq = (uint16_t) clampu((int) freq_hz, 10, 24000);
    b->gain_ddb = (int16_t)((gain_ddb > 120) ? 120 : (gain_ddb < -240) ? -240 : gain_ddb);
    b->q20 = (uint8_t) clampu((int)((q_milli * 20 + 500) / 1000), 1, 255);
    if (idx + 1 > CEQ.count)
        CEQ.count = (uint8_t)(idx + 1);
    return refresh();
}

unsigned dl_load_profile(const unsigned w[PROFILE_WORDS])
{
    profile_t p;
    unsigned keep_ohm = P.ohm;
    if (!profile_valid(w))
        return 0;
    profile_unpack(&p, w);
    P = p;
    if (P.ohm == 0)
        P.ohm = keep_ohm;
    return refresh();
}

void dl_get_profile(unsigned w[PROFILE_WORDS])
{
    profile_t p = P;
    p.ohm = (s_ohm > 0) ? (unsigned) s_ohm : 0;
    profile_pack(&p, w);
}

unsigned dl_set_pers(const unsigned w[PERS_WORDS])
{
    pers_eq_t e;
    if (!pers_unpack(&e, w))
        return 0;
    PE = e;
    return refresh();
}

void dl_set_headset(int mic_line)
{
    if ((mic_line ? 1 : 0) != s_mic_line)
        s_dsp_pending = 1;                      /* the mix stage may come or go */
    s_mic_line = mic_line ? 1 : 0;
}

int dl_take_eq_curve(unsigned d[3])
{
    dsp_cfg_t c;
    int h[DSP_N_OCTAVES];
    if (!s_curve_due)
        return 0;
    s_curve_due = 0;
    memset(&c, 0, sizeof c);
    c.fs = s_fs ? s_fs : 48000;
    eq_bands(&c);
    dsp_eq_curve(&c, h);
    d[0] = d[1] = d[2] = 0;
    for (int i = 0; i < DSP_N_OCTAVES; i++)
        d[i / 4] |= ((unsigned) h[i] & 0xFF) << (8 * (i % 4));
    return 1;
}

int dl_mic_gain_override(void)
{
    return s_meas_run ? s_meas_mic : -1;
}

int dl_generator_on(void)
{
    return s_gen_mode != GEN_OFF || s_meas_run || s_game_on;
}

unsigned dl_block(unsigned id, unsigned d[], unsigned n)
{
    if (id == BLK_MEAS)
        return meas_block(d, n);
    return 0;
}

/* the measurement's generator and mic gain; restores everything when it ends */
static unsigned meas_step(unsigned ms, unsigned fb[2])
{
    meas_out_t o;
    unsigned m = 0;
    int ready = (ups_ratio() == 1) && dsp_processing() && !dsp_busy();
    meas_tick(ms, s_fs, s_mic_line, ready, &o);
    if (o.finished || !meas_active())
    {
        s_meas_run = 0;
        s_meas_mic = -1;
        s_meas_gen = 0;
        ups_hold(UPS_HOLD_MEAS, 0);
        dsp_meas_enable(0);
        dsp_set_generator((float) s_gen_freq, (float) s_gen_level, s_gen_ch);
        fb[0] = FB_MEAS;
        fb[1] = ((meas_status_word() & 0xFF) == MS_DONE) ? 0 : 2;
        return refresh() | CH_MIC | CH_PATH;
    }
    if (o.gen_on != s_meas_gen || o.freq != s_mo.freq || o.level_dbfs != s_mo.level_dbfs || o.ch != s_mo.ch)
        dsp_set_generator(o.freq, o.level_dbfs, o.ch);
    s_meas_gen = o.gen_on;
    if (o.mic_gain_db != s_meas_mic)
    {
        s_meas_mic = o.mic_gain_db;
        m |= CH_MIC;
    }
    s_mo = o;
    return m;
}

/* ---------------------------------------------------------------- periodic */
unsigned dl_tick(unsigned ms, int playing, unsigned fb[2])
{
    unsigned m = 0, frame;
    fb[0] = 0;
    fb[1] = 0;
    s_uptime_ms += ms;

    /* upsampling: DoP always at the stream rate, back to upsampling 1 s after it stops */
    if (dsp_dop_seen() && ups_ratio() > 1)
    {
        ups_hold(UPS_HOLD_DOP, 1);
        s_dop_clear_ms = 0;
    }
    else if ((ups_hold_bits() & UPS_HOLD_DOP) && !dsp_dop_seen())
    {
        s_dop_clear_ms += ms;
        if (s_dop_clear_ms >= 1000)
            ups_hold(UPS_HOLD_DOP, 0);
    }
    else
        s_dop_clear_ms = 0;
    ups_tick(s_fs);

    dsp_read_stats(&s_st);
    for (int i = 0; i < 4; i++)
        s_ticks_seen[i] = s_st.ticks[i];

    /* clip indicator: a full-scale sample in the last second */
    if (s_st.clips != s_clips_last)
    {
        s_clips_last = s_st.clips;
        s_clip_ms = 1000;
    }
    else if (s_clip_ms > ms)
        s_clip_ms -= ms;
    else
        s_clip_ms = 0;

    if (s_meas_run)
    {
        m |= meas_step(ms, fb);
        if (fb[0])
            return m;
    }

    /* overload: a DSP core needed more than its share of a frame, twice running */
    frame = s_fs ? 100000000u / s_fs : 0;
    if (frame && dsp_processing())
    {
        unsigned worst = 0;
        for (int i = 0; i < 3; i++)
            if (s_st.ticks[i] > worst) worst = s_st.ticks[i];
        if (worst * 100 > frame * DSP_LOAD_LIMIT_PCT)
        {
            if (++s_over_ticks >= OVERLOAD_TICKS && s_overload_fs != s_fs)
            {
                s_overload_fs = s_fs;
                s_overload_count++;
                fb[0] = FB_OVERLOAD;
                s_dsp_pending = 1;
            }
        }
        else
            s_over_ticks = 0;
    }

    /* keep the DAC volume in step with the bank that is actually playing */
    {
        unsigned old[DL_NREGS];
        memcpy(old, s_regs, sizeof old);
        compute_regs();
        update_limits();
        if (memcmp(old, s_regs, 5 * sizeof(unsigned)) != 0)
            m |= CH_VOL;
    }

    /* the convolution engine came ready (or dropped out: overload, a new load) */
    if (conv_ready_for(s_fs) != s_conv_ready)
    {
        s_conv_ready = conv_ready_for(s_fs);
        s_dsp_pending = 1;
    }

    if (s_dsp_pending || dsp_needs_design() || !dsp_busy())
        update_dsp(ms);

    /* listening dose */
    s_dose_ms += ms;
    if (s_dose_ms >= DOSE_EVENT_MS)
    {
        float d = s_dose_base + s_st.dose_pa2s - s_dose_zero;
        s_dose_ms = 0;
        if (d != s_dose_last_sent)
            s_dose_due = 1;
    }
    (void) playing;
    return m;
}

/* ---------------------------------------------------------------- outputs */
void dl_dac_regs(unsigned r[DL_NREGS])
{
    for (int i = 0; i < DL_NREGS; i++)
        r[i] = s_regs[i];
}

static float dose_total(void)
{
    return s_dose_base + s_st.dose_pa2s - s_dose_zero;
}

unsigned dl_status_flags(void)
{
    unsigned st = 0;
    int wants;
    if (P.xfeed) st |= ST_XFEED;
    if (P.loud) st |= ST_LOUD;
    if (P.flags & PF_COMP) st |= ST_COMP;
    if (s_st.gr_lim_cdb < -100) st |= ST_LIMITING;
    if (dose_total() >= DOSE_WEEKLY_PA2S) st |= ST_DOSE_HIGH;
    if (s_overload_fs && s_overload_fs == s_fs) st |= ST_OVERLOAD;
    if (s_gen_mode) st |= ST_GEN;
    if (s_display) st |= ST_DISPLAY;
    if (s_regs[DL_MUTE]) st |= ST_MUTED;
    if (dsp_processing()) st |= ST_PROCESSING;
    if (ups_ratio() > 1) st |= ST_UPSAMPLING;
    if (dsp_speakers_active() && dsp_processing()) st |= ST_SPEAKERS;
    if (s_cfg.pers && dsp_processing()) st |= ST_PERS_EQ;
    if (s_meas_run) st |= ST_MEASURING;
    if (s_clip_ms) st |= ST_CLIPPED;
    if (s_cfg.conv && dsp_processing()) st |= ST_CONV;
    if (s_cfg.chr && dsp_processing()) st |= ST_CHAR;
    if (dsp_aware_word() & AW_DUCKED) st |= ST_DUCKED;
    if (s_ns_route) st |= ST_NS;
    if (dsp_dsd_pcm()) st |= ST_DSD_PCM;
    wants = s_cfg.nb || s_cfg.pre_db < -0.005f || s_cfg.pers || s_cfg.loud || s_cfg.mono || s_cfg.xfeed || s_cfg.comp
         || s_cfg.agc || s_cfg.lim || s_cfg.gen || s_chr || conv_state() == CONV_ST_READY;
    if (wants && (s_cfg.bypass || s_fs > DSP_MAX_FS) && !dsp_dop_active())
        st |= ST_DSP_BYPASS;
    return st;
}

int dl_take_dose_event(unsigned d[2])
{
    float t;
    if (!s_dose_due)
        return 0;
    s_dose_due = 0;
    t = dose_total();
    if (t < 0.0f) t = 0.0f;
    s_dose_last_sent = t;
    d[0] = (unsigned)(t * 1000.0f);
    d[1] = s_play_base + s_st.play_s - s_play_zero;
    return 1;
}

int dl_option(unsigned opt)
{
    switch (opt)
    {
        case OPT_IDLE_S:        return (int) s_opt_idle;
        case OPT_PAUSE_UNPLUG:  return (int) s_opt_pause;
        case OPT_AUTO_GAIN:     return (int) s_opt_auto;
        default:                return 0;
    }
}

static unsigned cdb_u(int v)
{
    return (unsigned) v;
}

void dl_telemetry(unsigned t[T_WORDS])
{
    unsigned w[PROFILE_WORDS];
    float d = dose_total();
    memset(t, 0, T_WORDS * sizeof(unsigned));
    t[T_FS] = s_fs;
    t[T_STATUS] = dl_status_flags();
    t[T_LOAD_OHM] = (unsigned) s_ohm;
    t[T_RANGE] = s_range;
    t[T_HOSTVOL] = s_host[0] | (s_host[1] << 8) | (s_host_mute << 16);
    t[T_DACVOL] = s_regs[DL_VOL_A] | (s_regs[DL_VOL_B] << 8) | (s_regs[DL_DSD_A] << 16) | (s_regs[DL_MUTE] << 24);
    dl_get_profile(w);
    for (int i = 0; i < PROFILE_WORDS; i++)
        t[T_PROFILE0 + i] = w[i];
    t[T_PREGAIN_CDB] = cdb_u((int)(s_cfg.pre_db * 100.0f));
    t[T_LOUD_CDB] = cdb_u((int)(s_loud_db * 100.0f));
    t[T_LIMIT_THR_CDB] = cdb_u((int)(s_lim_thr * 100.0f));
    t[T_LIMIT_GR_CDB] = cdb_u(s_st.gr_lim_cdb);
    t[T_AGC_GR_CDB] = cdb_u(s_st.gr_agc_cdb);
    t[T_COMP_GR_CDB] = cdb_u(s_st.gr_comp_cdb);
    t[T_TICKS_EQ] = (s_ticks_seen[0] & 0xFFFF) | (s_ticks_seen[1] << 16);
    t[T_TICKS_ST] = (s_ticks_seen[2] & 0xFFFF) | (s_st.analyser_pct << 16);
    t[T_FRAME_TICKS] = s_fs ? 100000000u / s_fs : 0;
    t[T_OVERLOADS] = s_overload_count | ((s_overload_fs ? 1u : 0u) << 16);
    t[T_PEAK_L_CDB] = cdb_u(s_st.peak_cdb[0]);
    t[T_PEAK_R_CDB] = cdb_u(s_st.peak_cdb[1]);
    t[T_CLIPS] = s_st.clips;
    t[T_BITS] = s_st.bits | ((unsigned) dsp_dop_active() << 8) | ((unsigned) dsp_dsd_pcm() << 9)
              | ((unsigned) dsp_dsd_pcm_setting() << 10);
    t[T_PPM_C] = cdb_u(s_st.ppm_c);
    t[T_SPL_CDB] = cdb_u(s_st.spl_cdb);
    t[T_DOSE_MPA2S] = (unsigned)((d > 0.0f ? d : 0.0f) * 1000.0f);
    t[T_DOSE_PERMIL] = (unsigned)((d > 0.0f ? d : 0.0f) / DOSE_WEEKLY_PA2S * 1000.0f);
    t[T_GEN] = s_gen_mode | (s_gen_ch << 8) | ((s_gen_freq & 0xFFFF) << 16);
    t[T_UPTIME_S] = s_uptime_ms / 1000;
    t[T_PLAY_S] = s_play_base + s_st.play_s - s_play_zero;
    for (int b = 0; b < DSP_N_OCTAVES; b++)
        t[T_SPECTRUM0 + b] = cdb_u(s_st.spectrum_cdb[b]);
    t[T_LOST_CDB] = (unsigned) s_lost_cdb;
    t[T_VERSION] = FW_VERSION_WORD;
    t[T_UPS] = (unsigned) ups_enabled() | (ups_ratio() << 4) | ((ups_hold_bits() & 0xFF) << 8)
             | ((s_st.ups_miss & 0xFFFF) << 16);
    t[T_I2S_FS] = ups_i2s_fs();
    t[T_TICKS_UPS] = s_ticks_seen[3];
    t[T_MIC_PROC] = ((unsigned) dsp_mic_gain_ddb() & 0xFFFF) | ((unsigned) dsp_mic_gate_closed() << 16)
                  | ((unsigned) s_mic_hpf << 17) | ((unsigned) s_mic_gate << 18) | ((unsigned) s_mic_agc << 19)
                  | ((unsigned)(-s_mic_target) << 24);
    t[T_MEAS] = meas_status_word();
    {
        unsigned a = (s_st.rms_ddb[0] <= -1000) ? 0xFFFF : (unsigned)(-s_st.rms_ddb[0]);
        unsigned b = (s_st.rms_ddb[1] <= -1000) ? 0xFFFF : (unsigned)(-s_st.rms_ddb[1]);
        t[T_LEVELS] = (a & 0xFFFF) | ((b & 0xFFFF) << 16);
    }
    t[T_CHAR] = (unsigned) s_chr | ((unsigned) s_chr_drive << 8) | ((unsigned) s_chr_noise << 16)
              | ((unsigned) s_chr_wow << 24);
    t[T_CONV] = conv_status_word();
    t[T_CONV_INFO] = conv_info_word();
    t[T_CONV_NORM] = (unsigned) conv_norm_cdb();
    t[T_AWARE] = (unsigned) s_aware | (dsp_aware_word() & (AW_VOICE | AW_DUCKED)) | ((unsigned) s_call << 6)
               | ((unsigned) s_ns_route << 7) | ((unsigned) s_duck_db << 8) | ((unsigned)(s_talk_db + 64) << 16)
               | (((unsigned) s_sidetone & 0xFF) << 24);
    t[T_BEAT] = dsp_beat_word();
}
