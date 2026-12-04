// MagSafe hi-fi DAC, firmware 3.4: the audio threads on tile 1 (see dsp.h for the picture).
//
// lib_xua calls UserBufferManagement() once per stream frame from the audio hub (I2S) thread.
// The hub does only cheap things itself: silence and DoP detection, the bit-depth and oscillator
// meters, the headset remote's level, and a few words in / out to each DSP core (and the
// upsampler). The cores are pipelined: each one hands on the result of the previous frame before
// it computes the new one, so the hub never waits for arithmetic, only for the channel hops. The
// processed path runs two frames behind.
//
// Samples are 32-bit (Q31) from USB. The DSP cores work in lib_audio_dsp's Q27 format (4 bits of
// headroom) and the stereo core converts back to Q31 with saturation. The mic clean-up and the
// room simulation are float (the XU316 has a single-precision FPU).
//
// Bank changes: the controller designs a new bank into the one not in use and asks for it. The
// hub fades out over 256 frames, switches the cores to the new bank (they clear their filter
// state when they see the change), outputs silence for 4 frames while the pipeline flushes, and
// fades back in. With DoP and DSD conversion off the hub passes the raw samples, untouched (and
// while upsampling is still on, silence until the hub has restarted at the stream rate). With DSD
// conversion on (firmware 3.5, dsd2pcm.h) each EQ core turns its DoP words into PCM first, and
// DSD then takes the same path as PCM: the DAC stays in PCM mode.
#include <string.h>
#include <math.h>
#include "board.h"
#include "profile.h"
#include "dsp_internal.h"
#include "dsp_ups.h"
#include "conv.h"
#include "aware.h"
#include "sfx.h"
#include "beat.h"
#include "dsd2pcm.h"

#if XSCOPE_PROBES && defined(__xcore__)
#include <xscope.h>
#endif

#define Q30_ONE             (1 << 30)
#define Q27F                (1.0f / 134217728.0f)
#define Q31F                (1.0f / 2147483648.0f)
#define FADE_FRAMES         (256)
#define FLUSH_FRAMES        (4)
#define LVL_BLOCKS          (16)            /* display meter blocks of about 5 ms */
#define MEAS_MAX_N          (8192)

/* ---------------------------------------------------------------- shared state */
dsp_bank_t              g_dsp_bank[2];
volatile int            g_dsp_req = -1;
volatile int            g_dsp_cur = -1;
volatile int            g_dsp_bank_sel = -1;
volatile unsigned       g_dsp_fs = 0;
volatile unsigned       g_dsp_designed_fs = 0;

volatile unsigned       g_loud_seq = 0;
q2_30                   g_loud_coeffs[2][8] DSP_ALIGN8;
volatile left_shift_t   g_loud_lsh[2];
volatile int32_t        g_lim_thr = INT32_MAX;
volatile int32_t        g_agc_thr = INT32_MAX;
volatile uint32_t       g_gen_inc = 0;
volatile int32_t        g_gen_amp = 0;
volatile unsigned       g_gen_ch = 3;
volatile unsigned       g_gen_fs = 48000;
volatile unsigned       g_gen_trig = 0;

volatile int32_t        g_ring[RING_LEN];
volatile unsigned       g_ring_w = 0;
volatile float          g_spl_offset_db = -1000.0f;
volatile int            g_spectrum_on = 0;
volatile int            g_display_on = 0;

/* hub -> controller */
static volatile unsigned s_silent = 0;
static volatile int      s_dop = 0;             /* DoP markers in the stream */
static volatile int      s_dsd_conv = 0;        /* firmware 3.5: the EQ cores turn the DoP into PCM */
static volatile int      g_dsd_pcm = DSD_PCM_DEFAULT;   /* the setting */

/* DoP the DAC must decode itself (conversion off) */
static inline int dop_raw(void) { return s_dop && !s_dsd_conv; }
static volatile unsigned s_bits = 0;
static volatile int      s_ppm_c = 0;
static volatile int      s_fade = 0;

/* stages -> controller */
static volatile unsigned s_ticks[3];
static volatile uint32_t s_peak[2];
static volatile unsigned s_clips = 0;
static volatile int32_t  s_gain_lim = INT32_MAX, s_gain_agc = INT32_MAX, s_gain_comp = INT32_MAX;
static volatile int      s_rms_ddb[2] = {-1000, -1000};
static volatile int      s_bin_on = 0;

/* stereo core -> display meters */
typedef struct {
    uint64_t sq[2];
    uint32_t pk[2];
    uint32_t n;
} lvl_blk_t;
static volatile lvl_blk_t s_lvl[LVL_BLOCKS];
static volatile unsigned  s_lvl_w = 0;

/* analyser -> controller */
static volatile int      s_spl_cdb = -100000;
static volatile float    s_dose = 0.0f;
static volatile unsigned s_play_s = 0;
static volatile unsigned s_ana_pct = 0;
static volatile int      s_spec[DSP_N_OCTAVES];
static volatile int      s_disp[DSP_N_OCTAVES] = {-100000, -100000, -100000, -100000, -100000,
                                                 -100000, -100000, -100000, -100000, -100000};
static volatile unsigned s_disp_seq = 0;

/* self-measurement: hub -> analyser (raw mic), controller <-> analyser (captures) */
static volatile int      g_meas_on = 0;
static volatile int32_t  g_mic_ring[MIC_RING_LEN];
static volatile unsigned g_mic_w = 0;
static volatile unsigned s_meas_req = 0, s_meas_n = 0, s_meas_done = 0;
static dsp_meas_t        s_meas_res;

/* the dsp_cfg_t the current request was designed from */
static dsp_cfg_t        s_last_cfg;
static int              s_have_cfg = 0;

/* ---------------------------------------------------------------- small fixed-point helpers */
static inline int32_t sat32(int64_t v)
{
    if (v > INT32_MAX) return INT32_MAX;
    if (v < INT32_MIN) return INT32_MIN;
    return (int32_t) v;
}

static inline int32_t mulq30(int32_t a, int32_t b)
{
    return sat32(((int64_t) a * b + (1 << 29)) >> 30);
}

static inline int32_t mulq31(int32_t a, int32_t b)
{
    return sat32(((int64_t) a * b + (1 << 30)) >> 31);
}

static inline uint32_t uabs(int32_t v)
{
    return (v < 0) ? (uint32_t)(-(int64_t) v) : (uint32_t) v;
}

static inline int32_t f2q27(float v)
{
    float s = v * 134217728.0f;
    if (s >= 2147483520.0f) return INT32_MAX;
    if (s <= -2147483520.0f) return INT32_MIN + 1;
    return (int32_t) s;
}

static inline void note_ticks(unsigned idx, uint32_t t0)
{
    unsigned d = get_reference_time() - t0;
    if (d > s_ticks[idx])
        s_ticks[idx] = d;
}

/* ---------------------------------------------------------------- headset mic clean-up
 * 100 Hz high-pass (else just the DC block the bias needs), a gentle expander-style noise gate
 * on the noise floor (the lowest 10 ms energy of the last 1.5 s: it follows a new room within
 * 1.5 s and drops at once; the gate opens 8 dB above it, is 15 dB down when closed, 200 ms hold), and
 * an automatic level on the speech (measured while the gate is open: down fast, up slowly,
 * -6 ... +15 dB). The control part runs every 32 samples. Above 192 kHz only the DC block. */
#define MIC_CTL             (32)
#define GATE_FLOOR          (0.178f)        /* -15 dB */
#define GATE_OPEN_RATIO     (6.31f)         /* 8 dB above the floor (energy) */
#define AGC_MIN             (0.5f)
#define AGC_MAX             (5.62f)         /* +15 dB */
#define NF_BLOCKS           (6)             /* noise floor: minima of six 0.25 s blocks */

static volatile int      s_mic_want = 0;
static volatile unsigned s_mic_peak = 0;
static volatile int      g_mic_hpf = MIC_HPF_DEFAULT, g_mic_gate = MIC_GATE_DEFAULT, g_mic_agc = MIC_AGC_DEFAULT;
static volatile float    g_mic_target_e = 0.005f;        /* -20 dBFS (sine-referenced) as energy */
static volatile int      s_mic_gain_ddb = 0, s_mic_gate_closed = 0;

/* firmware 3.4: the mic through tile 0's noise suppressor, conversation awareness, the call
 * sidetone (all from the left EQ core's high-passed mic), game sounds, the beat tracker */
static chanend_t         s_c_ns;
static volatile int      s_ns_reg = 0, g_ns_route = 0;
static volatile int      g_aw_mode = AWARE_DEFAULT, g_aw_call = 0;
static volatile float    g_aw_duck = 0.178f, g_aw_talk = 1.0f, g_aw_side = 0.063f;
static volatile int      s_aw_voice = 0, s_aw_ducked = 0;
static volatile float    g_music_e = 0.0f;
static volatile unsigned g_sfx_req = 0, g_sfx_lvl_seq = 0;
static volatile int      g_sfx_id = 0;
static volatile float    g_sfx_db = (float) SFX_DB_DEFAULT;
static volatile int      g_beat_on = 0;
static volatile unsigned s_beat_period = 0, s_beat_conf = 0, s_beat_seen = 0;
static volatile uint32_t s_beat_t = 0;

typedef struct {
    unsigned fs;
    float    hb[5], h1, h2, dc;
    float    a_env, p, nf, blk_min, mins[NF_BLOCKS];
    unsigned blk_n, blk_len, blk_i;
    float    g_gate, g_gate_t, a_open, a_close;
    unsigned hold, hold_n;
    float    s, a_speech;
    float    g_agc, a_agc_dn, a_agc_up;
    float    g_mute;
    unsigned k, k2;
} mic_t;

static void mic_init(mic_t *m, unsigned fs)
{
    float f = (float)(fs ? fs : 48000);
    memset(m, 0, sizeof *m);
    m->fs = fs;
    dsp_design_mic_hpf(f, m->hb);
    m->a_env = 1.0f - expf(-1.0f / (0.010f * f));
    m->nf = m->blk_min = 1e-7f;                             /* -70 dB until it has listened */
    for (int i = 0; i < NF_BLOCKS; i++)
        m->mins[i] = 1e-7f;
    m->blk_len = (unsigned)(0.25f * f / (float) MIC_CTL);
    m->g_gate = m->g_gate_t = 1.0f;
    m->a_open = 1.0f - expf(-1.0f / (0.003f * f));
    m->a_close = 1.0f - expf(-1.0f / (0.150f * f));
    m->hold_n = (unsigned)(0.2f * f);
    m->s = g_mic_target_e;
    m->a_speech = 1.0f - expf(-(float) MIC_CTL / (0.4f * f));
    m->g_agc = 1.0f;
    m->a_agc_dn = 1.0f - expf(-(float) MIC_CTL / (0.15f * f));
    m->a_agc_up = 1.0f - expf(-(float) MIC_CTL / (2.0f * f));
}

/* ns: swap the high-passed sample for tile 0's cleaned one (ns.h); mon: the high-passed sample
 * for the awareness detector and the sidetone */
static uint32_t mic_process(mic_t *m, int32_t raw, int ns, float *mon)
{
    float x = (float) raw * Q31F, y, o, a;
    if (m->fs > 192000 || !g_mic_hpf)
    {
        m->dc += (x - m->dc) * ((m->fs > 96000) ? 0.0001f : 0.0005f);   /* a few Hz */
        y = x - m->dc;
    }
    else
    {
        y = m->hb[0] * x + m->h1;
        m->h1 = m->hb[1] * x - m->hb[3] * y + m->h2;
        m->h2 = m->hb[2] * x - m->hb[4] * y;
    }
    if (mon)
        *mon = y;
    if (ns)
    {
        float c = (y > 0.99999f) ? 0.99999f : (y < -0.99999f) ? -0.99999f : y;
        s_chan_out_word(s_c_ns, (uint32_t)(int32_t)(c * 2147483648.0f));
        y = (float)(int32_t) s_chan_in_word(s_c_ns) * Q31F;
    }
    if (m->fs <= 192000)
    {
        m->p += m->a_env * (y * y - m->p);
        if (++m->k >= MIC_CTL)
        {
            int open;
            m->k = 0;
            if (m->p < m->blk_min)
                m->blk_min = m->p;
            if (++m->blk_n >= m->blk_len)
            {
                m->mins[m->blk_i] = m->blk_min;
                m->blk_i = (m->blk_i + 1) % NF_BLOCKS;
                m->blk_min = 1.0f;
                m->blk_n = 0;
            }
            m->nf = m->blk_min;
            for (int i = 0; i < NF_BLOCKS; i++)
                if (m->mins[i] < m->nf)
                    m->nf = m->mins[i];
            if (m->nf < 1e-12f)
                m->nf = 1e-12f;
            open = m->p > m->nf * GATE_OPEN_RATIO;
            if (open)
                m->hold = m->hold_n;
            else
                m->hold = (m->hold > MIC_CTL) ? m->hold - MIC_CTL : 0;
            m->g_gate_t = (!g_mic_gate || m->hold || ns) ? 1.0f : GATE_FLOOR;
            if (g_mic_agc)
            {
                float gd;
                if (open)
                    m->s += m->a_speech * (m->p - m->s);
                gd = sqrtf(g_mic_target_e / (m->s + 1e-12f));
                if (gd < AGC_MIN) gd = AGC_MIN;
                if (gd > AGC_MAX) gd = AGC_MAX;
                m->g_agc += ((gd < m->g_agc) ? m->a_agc_dn : m->a_agc_up) * (gd - m->g_agc);
            }
            else
                m->g_agc = 1.0f;
            if (++m->k2 >= 8)
            {
                float g = m->g_gate * m->g_agc;
                m->k2 = 0;
                s_mic_gain_ddb = (g > 1e-6f) ? (int)(200.0f * log10f(g)) : -1200;
                s_mic_gate_closed = (m->g_gate_t < 0.5f);
            }
        }
        m->g_gate += ((m->g_gate_t > m->g_gate) ? m->a_open : m->a_close) * (m->g_gate_t - m->g_gate);
        y *= m->g_gate * m->g_agc;
    }
    /* the headset logic's gate (keys, mic option): a 256-frame ramp */
    if (s_mic_want)
        m->g_mute = (m->g_mute + 1.0f / 256.0f > 1.0f) ? 1.0f : m->g_mute + 1.0f / 256.0f;
    else
        m->g_mute = (m->g_mute - 1.0f / 256.0f < 0.0f) ? 0.0f : m->g_mute - 1.0f / 256.0f;
    o = y * m->g_mute;
    if (o > 0.99999f) o = 0.99999f;
    if (o < -0.99999f) o = -0.99999f;
    a = fabsf(o) * 1073741824.0f;
    if ((unsigned) a > s_mic_peak)
        s_mic_peak = (unsigned) a;
    return (uint32_t)(int32_t)(o * 2147483648.0f);
}

void dsp_set_mic_opts(int hpf, int gate, int agc, int target_dbfs)
{
    if (target_dbfs > -10) target_dbfs = -10;
    if (target_dbfs < -30) target_dbfs = -30;
    g_mic_hpf = hpf ? 1 : 0;
    g_mic_gate = gate ? 1 : 0;
    g_mic_agc = agc ? 1 : 0;
    g_mic_target_e = 0.5f * powf(10.0f, (float) target_dbfs / 10.0f);
}

int dsp_mic_gain_ddb(void)      { return s_mic_gain_ddb; }
int dsp_mic_gate_closed(void)   { return s_mic_gate_closed; }

/* ---------------------------------------------------------------- firmware 3.4 settings */
static float db_lin(float db) { return powf(10.0f, db / 20.0f); }

void dsp_ns_register(chanend_t to_ns)
{
    s_c_ns = to_ns;
    s_ns_reg = 1;
}

void dsp_set_ns_route(int on)
{
    g_ns_route = on ? 1 : 0;
}

void dsp_set_aware(int mode, int duck_db, int talk_db, int sidetone_db, int call)
{
    g_aw_duck = db_lin(-(float) duck_db);
    g_aw_talk = db_lin((float) talk_db);
    g_aw_side = (sidetone_db < 0) ? db_lin((float) sidetone_db) : 0.0f;
    g_aw_call = call ? 1 : 0;
    g_aw_mode = mode;
}

void dsp_set_sfx_level(int dbfs)
{
    g_sfx_db = (float) dbfs;
    g_sfx_lvl_seq = g_sfx_lvl_seq + 1;
}

void dsp_sfx(unsigned id)
{
    g_sfx_id = (int) id;
    g_sfx_req = g_sfx_req + 1;
}

void dsp_set_beat(int on)
{
    g_beat_on = on ? 1 : 0;
}

unsigned dsp_aware_word(void)
{
    return (s_aw_voice ? AW_VOICE : 0u) | (s_aw_ducked ? AW_DUCKED : 0u);
}

unsigned dsp_beat_word(void)
{
    unsigned p = s_beat_period;
    unsigned bpm10 = p ? (600000u + p / 2) / p : 0;
    return (bpm10 & 0xFFFF) | ((s_beat_conf & 0xFF) << 16);
}

void dsp_beat_now(unsigned b[2])
{
    uint32_t ago = (get_reference_time() - s_beat_t) / 100000u;
    b[0] = (s_beat_period & 0xFFFF) | ((s_beat_conf & 0xFF) << 16);
    b[1] = (s_beat_period && s_beat_seen) ? ((ago > 0xFFFF) ? 0xFFFF : ago) : 0xFFFF;
}

/* ---------------------------------------------------------------- hub (audio thread) */
static chanend_t s_c_l, s_c_r, s_c_ret;
static volatile int s_registered = 0;

void dsp_hub_register(chanend_t to_eq_l, chanend_t to_eq_r, chanend_t from_st)
{
    s_c_l = to_eq_l;
    s_c_r = to_eq_r;
    s_c_ret = from_st;
    s_registered = 1;
}

/* rev 3.0 headset: ADC slot 0 (left) = mic, slot 1 (right) = remote sense; the USB input is
 * channel 0 only (NUM_USB_CHAN_IN 1). The ADC's own high-pass is all-pass, so the remote's DC
 * reaches channel 1 (averaged here); the mic goes to the left EQ core for its clean-up. */
#define REM_AVG_LOG2        (8)
static volatile int      s_rem_avg = 0;
static volatile unsigned s_rem_seq = 0;
static int64_t  h_rem_acc = 0;
static unsigned h_rem_n = 0;
static mic_t    h_mic;                      /* used only while no DSP cores are registered */

static inline void remote_frame(unsigned io[])
{
    h_rem_acc += ((int32_t) io[1]) >> 8;
    if (++h_rem_n >= (1u << REM_AVG_LOG2))
    {
        s_rem_avg = (int) (h_rem_acc >> REM_AVG_LOG2);
        s_rem_seq = s_rem_seq + 1;
        h_rem_acc = 0;
        h_rem_n = 0;
    }
}

unsigned dsp_remote_level(int lvl[1])
{
    unsigned q;
    int v;
    do {                                    /* the hub may update between the two reads */
        q = s_rem_seq;
        v = s_rem_avg;
    } while (q != s_rem_seq);
    lvl[0] = v;
    return q;
}

void dsp_set_mic(int live)
{
    s_mic_want = live ? 1 : 0;
}

unsigned dsp_mic_peak(void)
{
    unsigned p = s_mic_peak;
    s_mic_peak = 0;
    return p;
}

static int32_t  h_gain = Q30_ONE;
static unsigned h_flush = 0;
static unsigned h_dop_good = 0, h_dop_bad = 0, h_last_marker = 0;
static uint32_t h_bits_acc = 0;
static unsigned h_frames = 0;
static uint32_t h_t_last = 0;
static int      h_t_valid = 0;

void UserBufferManagementInit(unsigned sampFreq)
{
    g_dsp_cur = -1;                 /* bit-exact until the controller designs for the new rate */
    g_dsp_req = -1;                 /* drop any request made for the old rate */
    g_dsp_bank_sel = -1;
    s_fade = 0;
    h_gain = Q30_ONE;
    h_flush = 0;
    h_dop_good = h_dop_bad = 0;
    s_dop = 0;
    s_dsd_conv = 0;
    h_bits_acc = 0;
    h_frames = 0;
    h_t_valid = 0;
    g_dsp_fs = sampFreq;
    g_gen_fs = sampFreq;
    if (h_mic.fs != sampFreq)
        mic_init(&h_mic, sampFreq);
    ups_hub_init(sampFreq);
}

static void detect_dop(unsigned l, unsigned r)
{
    unsigned m = l >> 24;
    if (m == (r >> 24) && (m == 0x05 || m == 0xFA) && m != h_last_marker)
    {
        h_dop_bad = 0;
        if (h_dop_good < 32 && ++h_dop_good == 32)
            s_dop = 1;
    }
    else
    {
        h_dop_good = 0;
        if (h_dop_bad < 32 && ++h_dop_bad == 32)
            s_dop = 0;
    }
    h_last_marker = m;
}

/* once a second of frames: effective bit depth and the oscillator against the reference clock */
static void meters(unsigned l, unsigned r)
{
    h_bits_acc |= l | r;
    if (++h_frames >= g_dsp_fs && g_dsp_fs)
    {
        uint32_t t = get_reference_time();
        if (h_t_valid)
            s_ppm_c = (int)(100000000 - (int)(t - h_t_last));   /* 1 tick in 1e8 = 0.01 ppm */
        h_t_last = t;
        h_t_valid = 1;
        s_bits = h_bits_acc ? 32 - (unsigned) __builtin_ctz(h_bits_acc) : 0;
        h_bits_acc = 0;
        h_frames = 0;
    }
}

void UserBufferManagement(unsigned sampsFromUsbToAudio[], unsigned sampsFromAudioToUsb[])
{
    unsigned l = sampsFromUsbToAudio[0], r = sampsFromUsbToAudio[1];
    int32_t pl = 0, pr = 0, ol, or_;
    int cur, ups = ups_hub_active();
#if MIC_IN
    uint32_t mic = sampsFromAudioToUsb[0], pm = 0;
    remote_frame(sampsFromAudioToUsb);
    if (g_meas_on)
    {
        unsigned w = g_mic_w;
        g_mic_ring[w & MIC_RING_MASK] = (int32_t) mic;
        g_mic_w = w + 1;
    }
#endif

    if ((l | r) == 0)
    {
        if (s_silent != 0xFFFFFFFFu) s_silent++;
    }
    else
        s_silent = 0;
    detect_dop(l, r);
    meters(l, r);
    {
        /* DSD to PCM: silence while the cores' filters fill (and the DAC leaves DSD mode), then
         * the usual fade in */
        int conv = s_dop && g_dsd_pcm && g_dsp_fs <= DSD_PCM_MAX_FS;
        if (conv != s_dsd_conv)
        {
            s_dsd_conv = conv;
            h_gain = 0;
            h_flush = DSD_FLUSH_FRAMES;
            s_fade = 2;
        }
    }

    if (s_registered)
    {
        s_chan_out_word(s_c_l, l);
#if MIC_IN
        s_chan_out_word(s_c_l, mic);
#endif
        s_chan_out_word(s_c_r, r);
        pl = (int32_t) s_chan_in_word(s_c_ret);
        pr = (int32_t) s_chan_in_word(s_c_ret);
#if MIC_IN
        pm = s_chan_in_word(s_c_ret);
#endif
    }
#if MIC_IN
    else
        pm = mic_process(&h_mic, (int32_t) mic, 0, 0);
#endif

    /* bank changes: fade out, switch, flush, fade in */
    if (g_dsp_req != g_dsp_cur && (s_fade == 0 || s_fade == 3))
        s_fade = 1;
    switch (s_fade)
    {
        case 1:
            h_gain -= Q30_ONE / FADE_FRAMES;
            if (h_gain <= 0)
            {
                int req = g_dsp_req;
                h_gain = 0;
                cur = (req >= 0 && s_registered && g_dsp_bank[req].fs == g_dsp_fs) ? req : -1;
                if (cur != req)
                    g_dsp_req = cur;            /* stale request: settle on bit-exact */
                g_dsp_cur = cur;
                g_dsp_bank_sel = cur;
                h_flush = FLUSH_FRAMES;
                s_fade = 2;
            }
            break;
        case 2:
            if (h_flush == 0 || --h_flush == 0)
                s_fade = 3;
            break;
        case 3:
            h_gain += Q30_ONE / FADE_FRAMES;
            if (h_gain >= Q30_ONE)
            {
                h_gain = Q30_ONE;
                s_fade = 0;
            }
            break;
        default:
            break;
    }

    cur = g_dsp_cur;
    if (dop_raw())
    {
        ol = ups ? 0 : (int32_t) l;             /* DoP: never touch a bit (or silence until the */
        or_ = ups ? 0 : (int32_t) r;            /* hub runs at the stream rate again) */
    }
    else
    {
        ol = (cur >= 0 || s_dsd_conv) ? pl : (int32_t) l;
        or_ = (cur >= 0 || s_dsd_conv) ? pr : (int32_t) r;
        if (s_fade)
        {
            ol = mulq30(ol, h_gain);
            or_ = mulq30(or_, h_gain);
        }
    }
    if (ups)
        ups_hub_frame(ol, or_, sampsFromUsbToAudio);
    else
    {
        sampsFromUsbToAudio[0] = (unsigned) ol;
        sampsFromUsbToAudio[1] = (unsigned) or_;
    }
#if LOOPBACK_IN
    sampsFromAudioToUsb[0] = (unsigned) ol;
    sampsFromAudioToUsb[1] = (unsigned) or_;
#elif MIC_IN
    sampsFromAudioToUsb[0] = pm;
#else
    (void) sampsFromAudioToUsb;
#endif
}

/* ---------------------------------------------------------------- EQ core (one per channel) */
static int loud_fetch(q2_30 lo[8], left_shift_t *lo_sh, q2_30 hi[8], left_shift_t *hi_sh, unsigned *seen)
{
    unsigned s1 = g_loud_seq, s2;
    if ((s1 & 1) || s1 == *seen)
        return 0;
    for (int i = 0; i < 8; i++)
    {
        lo[i] = g_loud_coeffs[0][i];
        hi[i] = g_loud_coeffs[1][i];
    }
    *lo_sh = g_loud_lsh[0];
    *hi_sh = g_loud_lsh[1];
    s2 = g_loud_seq;
    if (s1 != s2)
        return 0;
    *seen = s1;
    return 1;
}

static char_state_t s_chr_st[2];            /* tape / tube / vinyl, one per EQ core */

void dsp_eq_task(chanend_t c_in, chanend_t c_out, unsigned ch)
{
    int32_t y = 0;
    int my = -2;
    int32_t st[DSP_N_CASC][64] DSP_ALIGN8;
    int32_t ls[2][8] DSP_ALIGN8;
    q2_30 t_lo[8] DSP_ALIGN8, t_hi[8] DSP_ALIGN8;
    left_shift_t t_lo_sh = 0, t_hi_sh = 0;
    biquad_slew_t sl[2];
    unsigned seen = 0xFFFFFFFFu, div = 0;
    int32_t *p0[1], *p1[1];
    dsd2pcm_t dsd;
    int dsd_on = 0;
#if MIC_IN
    static mic_t mic;
    static aware_t aw;
    uint32_t mo = 0, mq = 0;
#endif

    p0[0] = ls[0];
    p1[0] = ls[1];
    ch = ch ? 1 : 0;
    dsd2pcm_init();
    dsd2pcm_reset(&dsd);
    memset(st, 0, sizeof st);
    memset(ls, 0, sizeof ls);
    adsp_design_biquad_bypass(t_lo);
    adsp_design_biquad_bypass(t_hi);
    sl[0] = adsp_biquad_slew_init(t_lo, 0, 3);
    sl[1] = adsp_biquad_slew_init(t_hi, 0, 3);
#if MIC_IN
    if (ch == 0)
        mic_init(&mic, 0);
#endif

    while (1)
    {
        int32_t x = (int32_t) s_chan_in_word(c_in);
        uint32_t t0;
        int b;
        const dsp_bank_t *k;
        int32_t v;
#if MIC_IN
        uint32_t m = 0;
        if (ch == 0)
            m = s_chan_in_word(c_in);
#endif

        s_chan_out_word(c_out, (uint32_t) y);
#if MIC_IN
        if (ch == 0)
        {
            s_chan_out_word(c_out, mo);
            s_chan_out_word(c_out, mq);         /* the high-passed mic, for the stereo core's mix */
        }
#endif
        t0 = get_reference_time();
#if MIC_IN
        if (ch == 0)
        {
            float mon = 0.0f;
            unsigned fs = g_dsp_fs;
            int ns = g_ns_route && s_ns_reg && (fs == 44100 || fs == 48000);
            if (mic.fs != fs)
            {
                mic_init(&mic, fs);
                aware_init(&aw, (float) fs);
            }
            mo = mic_process(&mic, (int32_t) m, ns, &mon);
            if (g_aw_mode && fs <= 96000)
                s_aw_voice = aware_push(&aw, mon, g_music_e);
            else
                s_aw_voice = 0;
            {
                float c = (mon > 0.99999f) ? 0.99999f : (mon < -0.99999f) ? -0.99999f : mon;
                mq = (uint32_t)(int32_t)(c * 2147483648.0f);
            }
        }
#endif
        if (s_dsd_conv)
        {
            if (!dsd_on)
                dsd2pcm_reset(&dsd);
            dsd_on = 1;
            x = dsd2pcm_word(&dsd, (uint32_t) x);  /* DoP word -> PCM, Q31 */
        }
        else
            dsd_on = 0;
        b = g_dsp_bank_sel;
        if (b != my)
        {
            my = b;
            memset(st, 0, sizeof st);
            memset(ls, 0, sizeof ls);
            char_reset(&s_chr_st[ch], ch);
            seen = 0xFFFFFFFFu;
            if (b >= 0 && loud_fetch(t_lo, &t_lo_sh, t_hi, &t_hi_sh, &seen))
            {
                sl[0] = adsp_biquad_slew_init(t_lo, t_lo_sh, 3);
                sl[1] = adsp_biquad_slew_init(t_hi, t_hi_sh, 3);
            }
        }
        if (b < 0)
        {
            y = x;                              /* pass through, Q31 */
            if (dsd_on)
                note_ticks(ch, t0);
            continue;
        }
        k = &g_dsp_bank[b];
        v = x >> 4;                             /* Q31 -> Q27 */
        if (k->pre[ch] != INT32_MAX)
            v = mulq31(v, k->pre[ch]);
        for (int c = 0; c < k->ncasc; c++)
            v = adsp_cascaded_biquads_8b(v, (q2_30 *) k->coeffs[ch][c], st[c], (left_shift_t *) k->lsh[ch][c]);
        if (k->loud)
        {
            if ((++div & 7) == 0)
            {
                if (loud_fetch(t_lo, &t_lo_sh, t_hi, &t_hi_sh, &seen))
                {
                    adsp_biquad_slew_update_coeffs(&sl[0], p0, 1, t_lo, t_lo_sh);
                    adsp_biquad_slew_update_coeffs(&sl[1], p1, 1, t_hi, t_hi_sh);
                }
                adsp_biquad_slew_coeffs(&sl[0], p0, 1);
                adsp_biquad_slew_coeffs(&sl[1], p1, 1);
            }
            v = adsp_biquad(v, sl[0].active_coeffs, ls[0], sl[0].lsh);
            v = adsp_biquad(v, sl[1].active_coeffs, ls[1], sl[1].lsh);
        }
        if (k->chr.mode)
            v = f2q27(char_process(&s_chr_st[ch], &k->chr, (float) v * Q27F, ch));
        y = v;
        note_ticks(ch, t0);
    }
}

/* ---------------------------------------------------------------- stereo core */
#define SIN_BITS        (10)
static int32_t s_sin[(1 << SIN_BITS) + 1];  /* Q30_ONE */

static int32_t sin_q30(uint32_t ph)
{
    unsigned i = ph >> (32 - SIN_BITS);
    int32_t a = s_sin[i], b = s_sin[i + 1];
    int32_t f = (int32_t)((ph >> (32 - SIN_BITS - 16)) & 0xFFFF);
    return a + (int32_t)(((int64_t)(b - a) * f) >> 16);
}

typedef struct {
    uint32_t ph;
    uint32_t rng;
    float    p0, p1, p2;
    unsigned t;
    unsigned trig;
    float    sweep_hz;
} gen_t;

static uint32_t xorshift(uint32_t *s)
{
    uint32_t x = *s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *s = x;
    return x;
}

/* raised-cosine ramp, k of n: sin^2 (pi/2 k/n), Q30 */
static int32_t ramp_q30(unsigned k, unsigned n)
{
    int32_t s = sin_q30((uint32_t)(((uint64_t) k << 30) / (n ? n : 1)));
    return mulq30(s, s);
}

/* one generator frame, Q27; replaces the music */
static void gen_frame(gen_t *g, int mode, int32_t *l, int32_t *r)
{
    int32_t amp = g_gen_amp, s = 0;
    unsigned ch = g_gen_ch, fs = g_gen_fs ? g_gen_fs : 48000;

    switch (mode)
    {
        case GEN_SINE:
            g->ph += g_gen_inc;
            s = mulq30(amp, sin_q30(g->ph));
            break;
        case GEN_WHITE:
            s = mulq31(amp, (int32_t) xorshift(&g->rng));
            break;
        case GEN_PINK:
        {
            /* Paul Kellet's economy pink filter */
            float w = (float)(int32_t) xorshift(&g->rng) * (1.0f / 2147483648.0f);
            float p;
            g->p0 = 0.99765f * g->p0 + w * 0.0990460f;
            g->p1 = 0.96300f * g->p1 + w * 0.2965164f;
            g->p2 = 0.57000f * g->p2 + w * 1.0526913f;
            p = (g->p0 + g->p1 + g->p2 + w * 0.1848f) * 0.2f;
            if (p > 1.0f) p = 1.0f;
            if (p < -1.0f) p = -1.0f;
            s = mulq31(amp, (int32_t)(p * 2147483520.0f));
            break;
        }
        case GEN_LR_ID:
        {
            /* 1 kHz: left 0-1 s, right 1.5-2.5 s, 3 s cycle */
            unsigned per = 3 * fs;
            g->ph += (uint32_t)(((uint64_t) 1000 << 32) / fs);
            s = mulq30(amp, sin_q30(g->ph));
            if (++g->t >= per) g->t = 0;
            ch = (g->t < fs) ? 1 : (g->t >= fs + fs / 2 && g->t < 2 * fs + fs / 2) ? 2 : 0;
            break;
        }
        case GEN_POLARITY:
        {
            /* a 1 ms raised-cosine positive pulse every 0.5 s */
            unsigned w = fs / 1000;
            if (++g->t >= fs / 2) g->t = 0;
            if (g->t < w)
            {
                uint32_t ph = (uint32_t)(((uint64_t) g->t << 32) / w);
                s = mulq30(amp, (Q30_ONE - sin_q30(ph + 0x40000000u)) >> 1);
            }
            break;
        }
        case GEN_SWEEP:
        {
            /* 20 Hz to 20 kHz, logarithmic, 10 s */
            float k = powf(1000.0f, 1.0f / (10.0f * (float) fs));
            if (g->sweep_hz < 20.0f || g->sweep_hz > 20000.0f) g->sweep_hz = 20.0f;
            g->ph += (uint32_t)(g->sweep_hz / (float) fs * 4294967296.0f);
            g->sweep_hz *= k;
            s = mulq30(amp, sin_q30(g->ph));
            break;
        }
        case GEN_BURST:
        {
            /* hearing test: three 200 ms beeps 200 ms apart (20 ms ramps), then quiet until the
             * next trigger */
            unsigned on = fs / 5, per = 2 * on, ramp = fs / 50, t, kk;
            unsigned trig = g_gen_trig;
            if (trig != g->trig)
            {
                g->trig = trig;
                g->t = 0;
            }
            t = g->t;
            g->ph += g_gen_inc;
            if (t < 3 * per)
            {
                kk = t % per;
                if (kk < on)
                {
                    int32_t e = Q30_ONE;
                    if (kk < ramp)
                        e = ramp_q30(kk, ramp);
                    else if (kk >= on - ramp)
                        e = ramp_q30(on - 1 - kk, ramp);
                    s = mulq30(mulq30(amp, sin_q30(g->ph)), e);
                }
                g->t = t + 1;
            }
            break;
        }
        default:
            break;
    }
    *l = (ch & 1) ? s : 0;
    *r = (ch & 2) ? s : 0;
}

static inline int32_t out_q31(int32_t q27, unsigned *clips)
{
    if (q27 >= (1 << 27)) { (*clips)++; return INT32_MAX; }
    if (q27 < -(1 << 27)) { (*clips)++; return INT32_MIN; }
    return q27 << 4;
}

static inline void ring_put(int32_t l, int32_t r)
{
    unsigned w = g_ring_w;
    g_ring[w & RING_MASK] = (l >> 1) + (r >> 1);
    g_ring_w = w + 1;
}

/* the display / telemetry meters: blocks of about 5 ms, and a once-a-second RMS */
typedef struct {
    uint64_t sq[2], sec_sq[2];
    uint32_t pk[2];
    unsigned n, len, blocks, sec_n;
    unsigned fs;
} meter_t;

static inline void meter_put(meter_t *m, int32_t yl, int32_t yr)
{
    int32_t a = yl >> 12, b = yr >> 12;
    uint32_t pa = uabs(yl), pb = uabs(yr);
    m->sq[0] += (uint64_t)((int64_t) a * a);
    m->sq[1] += (uint64_t)((int64_t) b * b);
    if (pa > m->pk[0]) m->pk[0] = pa;
    if (pb > m->pk[1]) m->pk[1] = pb;
    if (++m->n >= m->len)
    {
        unsigned w = s_lvl_w;
        volatile lvl_blk_t *e = &s_lvl[w % LVL_BLOCKS];
        e->sq[0] = m->sq[0]; e->sq[1] = m->sq[1];
        e->pk[0] = m->pk[0]; e->pk[1] = m->pk[1];
        e->n = m->n;
        s_lvl_w = w + 1;
        for (int c = 0; c < 2; c++)
        {
            m->sec_sq[c] += m->sq[c];
            m->sq[c] = 0;
            m->pk[c] = 0;
        }
        m->sec_n += m->n;
        m->n = 0;
        if (++m->blocks >= 200)
        {
            for (int c = 0; c < 2; c++)
            {
                double ms = (double) m->sec_sq[c] / (double) m->sec_n / 274877906944.0;  /* 2^38 */
                s_rms_ddb[c] = (ms > 1e-14) ? (int)(100.0 * log10(ms) + 30.1) : -1000;
                m->sec_sq[c] = 0;
            }
            m->sec_n = 0;
            m->blocks = 0;
        }
    }
}

/* room simulation state (float) */
typedef struct {
    float    er[2][BIN_ER_LEN];
    float    fdn[BIN_FDN_BUF];
    unsigned epos;
    unsigned fbase[BIN_FDN_LINES], fpos[BIN_FDN_LINES];
    float    fz[BIN_FDN_LINES];
    float    shx[2], shy[2], lp[2], hp[2], rlp;
} room_t;

static room_t s_room;

static void room_reset(room_t *m, const dsp_bank_t *k)
{
    unsigned base = 0;
    memset(m, 0, sizeof *m);
    for (int i = 0; i < BIN_FDN_LINES; i++)
    {
        m->fbase[i] = base;
        base += k ? k->fdn_len[i] : 0;
    }
}

/* direct sound (Q27, from the head model) + reflections + reverb tail, both ears */
static void room_frame(room_t *m, const dsp_bank_t *k, int32_t in_l, int32_t in_r, int32_t *l, int32_t *r)
{
    float x0 = (float) in_l * Q27F, x1 = (float) in_r * Q27F;
    float acc[4] = {0.0f, 0.0f, 0.0f, 0.0f}, e[2], o[BIN_FDN_LINES], rin, revl, revr;
    unsigned p = m->epos;

    m->er[0][p] = x0;
    m->er[1][p] = x1;
    for (unsigned t = 0; t < k->n_tap; t++)
        acc[k->tap_grp[t]] += k->tap_g[t] * m->er[k->tap_src[t]][(p - k->tap_d[t]) & BIN_ER_MASK];
    for (int ear = 0; ear < 2; ear++)
    {
        float xc = acc[2 * ear + 1];
        float yc = k->sh_b0 * xc + k->sh_b1 * m->shx[ear] + k->sh_a1 * m->shy[ear];
        float s;
        m->shx[ear] = xc;
        m->shy[ear] = yc;
        s = acc[2 * ear] + yc;
        m->lp[ear] += k->er_lp * (s - m->lp[ear]);
        m->hp[ear] += k->er_hp * (m->lp[ear] - m->hp[ear]);
        e[ear] = m->lp[ear] - m->hp[ear];
    }
    /* reverb: four delay lines, damped in the loop, mixed by a 4 x 4 Hadamard matrix */
    rin = 0.5f * (m->er[0][(p - k->fdn_pre) & BIN_ER_MASK] + m->er[1][(p - k->fdn_pre) & BIN_ER_MASK]);
    m->rlp += k->er_hp * (rin - m->rlp);
    rin -= m->rlp;
    for (int i = 0; i < BIN_FDN_LINES; i++)
    {
        float yv = m->fdn[m->fbase[i] + m->fpos[i]];
        m->fz[i] += k->fdn_damp * (yv - m->fz[i]);
        o[i] = m->fz[i] * k->fdn_g[i];
    }
    {
        float h0 = 0.5f * (o[0] + o[1] + o[2] + o[3]);
        float h1 = 0.5f * (o[0] - o[1] + o[2] - o[3]);
        float h2 = 0.5f * (o[0] + o[1] - o[2] - o[3]);
        float h3 = 0.5f * (o[0] - o[1] - o[2] + o[3]);
        m->fdn[m->fbase[0] + m->fpos[0]] = h0 + 0.5f * rin;
        m->fdn[m->fbase[1] + m->fpos[1]] = h1 - 0.5f * rin;
        m->fdn[m->fbase[2] + m->fpos[2]] = h2 + 0.5f * rin;
        m->fdn[m->fbase[3] + m->fpos[3]] = h3 - 0.5f * rin;
    }
    for (int i = 0; i < BIN_FDN_LINES; i++)
        if (++m->fpos[i] >= k->fdn_len[i])
            m->fpos[i] = 0;
    revl = k->fdn_wet * (m->fz[0] - m->fz[2]);
    revr = k->fdn_wet * (m->fz[1] - m->fz[3]);
    *l = f2q27(((float) *l * Q27F + e[0] + revl) * k->bin_gain);
    *r = f2q27(((float) *r * Q27F + e[1] + revr) * k->bin_gain);
    m->epos = (p + 1) & BIN_ER_MASK;
}

void dsp_stereo_task(chanend_t c_l, chanend_t c_r, chanend_t c_out)
{
    int32_t yl = 0, yr = 0;
    int my = -2;
    int32_t bs_lo[2] = {0, 0}, bs_hi[2] = {0, 0}, bs_xp[2] = {0, 0};
    int32_t hx_i[2] = {0, 0}, hy_i[2] = {0, 0}, hx_c[2] = {0, 0}, hy_c[2] = {0, 0};
    static int32_t dl[2][HEAD_DELAY_LEN];
    unsigned dpos = 0, clips = 0, div = 0;
    compressor_stereo_t comp;
    limiter_t agc, lim;
    gen_t gen;
    meter_t mt;
    char_stereo_t chs = {0};
    static sfx_t sfx;
    static aware_music_t amu;
    float gduck = 1.0f, a_dn = 0.0f, a_up = 0.0f;
    unsigned sfx_seen = 0, sfx_lvl_seen = 0xFFFFFFFFu, mix_div = 0;

    for (int i = 0; i <= (1 << SIN_BITS); i++)
        s_sin[i] = (int32_t)(sinf(6.2831853f * (float) i / (float)(1 << SIN_BITS)) * 1073741823.0f);
    memset(&gen, 0, sizeof gen);
    gen.rng = 0x12345678u;
    memset(&comp, 0, sizeof comp);
    memset(&agc, 0, sizeof agc);
    memset(&lim, 0, sizeof lim);
    memset(dl, 0, sizeof dl);
    memset(&mt, 0, sizeof mt);
    mt.len = 240;
    room_reset(&s_room, 0);

    while (1)
    {
        int32_t l = (int32_t) s_chan_in_word(c_l);
#if MIC_IN
        uint32_t mic = s_chan_in_word(c_l);
        int32_t mon = (int32_t) s_chan_in_word(c_l);
#else
        int32_t mon = 0;
#endif
        int32_t r = (int32_t) s_chan_in_word(c_r);
        uint32_t t0;
        int b;
        const dsp_bank_t *k;

        s_chan_out_word(c_out, (uint32_t) yl);
        s_chan_out_word(c_out, (uint32_t) yr);
#if MIC_IN
        s_chan_out_word(c_out, mic);
#endif
        t0 = get_reference_time();
        if (mt.fs != g_dsp_fs)
        {
            float f;
            mt.fs = g_dsp_fs;
            mt.len = mt.fs ? mt.fs / 200 : 240;
            if (mt.len < 1) mt.len = 1;
            f = (float)(mt.fs ? mt.fs : 48000);
            sfx_init(&sfx, f);
            sfx_lvl_seen = 0xFFFFFFFFu;
            aware_music_init(&amu, f);
            a_dn = 1.0f - expf(-1.0f / (0.030f * f));     /* ducking: down in 30 ms */
            a_up = 1.0f - expf(-1.0f / (0.600f * f));     /*          back in 600 ms */
            gduck = 1.0f;
        }
        b = g_dsp_bank_sel;
        if (b != my)
        {
            my = b;
            for (int c = 0; c < 2; c++)
                bs_lo[c] = bs_hi[c] = bs_xp[c] = hx_i[c] = hy_i[c] = hx_c[c] = hy_c[c] = 0;
            memset(dl, 0, sizeof dl);
            if (b >= 0)
            {
                comp = g_dsp_bank[b].comp_init;
                agc = g_dsp_bank[b].agc_init;
                lim = g_dsp_bank[b].lim_init;
                gen.t = 0;
                gen.trig = g_gen_trig;
                gen.sweep_hz = 20.0f;
                if (g_dsp_bank[b].bin)
                    room_reset(&s_room, &g_dsp_bank[b]);
                if (g_dsp_bank[b].conv)
                    conv_restart();
                chs.lp = 0;
            }
            s_bin_on = (b >= 0) && g_dsp_bank[b].bin;
            s_gain_lim = s_gain_agc = s_gain_comp = INT32_MAX;
        }
        if (b < 0)
        {
            yl = l;                             /* pass through, Q31 */
            yr = r;
            ring_put(yl, yr);
            meter_put(&mt, yl, yr);
            if (uabs(yl) >= 0x7FFF0000u || uabs(yr) >= 0x7FFF0000u)
                clips++;                        /* full scale in the source */
            if ((++div & 63) == 0)
                s_clips = clips;
            continue;
        }
        k = &g_dsp_bank[b];

        if (k->mono)
        {
            int32_t m = (int32_t)(((int64_t) l + r) >> 1);
            l = r = m;
        }
        if (k->chr.mode == CHAR_VINYL)
            char_stereo(&chs, &k->chr, &l, &r);     /* the cartridge: crosstalk, narrower bass */

        if (k->xfeed == 1)
        {
            int32_t lo[2], hi[2], x[2] = {l, r};
            for (int c = 0; c < 2; c++)
            {
                lo[c] = sat32(((int64_t) k->lo_a0 * x[c] + (int64_t) k->lo_b1 * bs_lo[c]) >> 30);
                hi[c] = sat32(((int64_t) k->hi_a0 * x[c] + (int64_t) k->hi_a1 * bs_xp[c]
                               + (int64_t) k->hi_b1 * bs_hi[c]) >> 30);
                bs_lo[c] = lo[c];
                bs_hi[c] = hi[c];
                bs_xp[c] = x[c];
            }
            l = sat32(((int64_t) k->xgain * ((int64_t) hi[0] + lo[1])) >> 30);
            r = sat32(((int64_t) k->xgain * ((int64_t) hi[1] + lo[0])) >> 30);
        }
        else if (k->xfeed >= 2)
        {
            int32_t x[2] = {l, r}, dly[2], yi, yc, o[2];
            unsigned i0 = (dpos - k->h_dint) & (HEAD_DELAY_LEN - 1);
            unsigned i1 = (i0 - 1) & (HEAD_DELAY_LEN - 1);
            dl[0][dpos] = l;
            dl[1][dpos] = r;
            for (int c = 0; c < 2; c++)
            {
                int32_t a = dl[c][i0], bb = dl[c][i1];
                dly[c] = a + (int32_t)(((int64_t)(bb - a) * k->h_dfrac) >> 30);
            }
            for (int c = 0; c < 2; c++)
            {
                int32_t xc = dly[1 - c];        /* the other channel, delayed */
                yi = sat32(((int64_t) k->hi_b0 * x[c] + (int64_t) k->hi_b1x * hx_i[c]
                            + (int64_t) k->hi_a1x * hy_i[c]) >> 30);
                yc = sat32(((int64_t) k->hc_b0 * xc + (int64_t) k->hc_b1 * hx_c[c]
                            + (int64_t) k->hc_a1 * hy_c[c]) >> 30);
                hx_i[c] = x[c]; hy_i[c] = yi;
                hx_c[c] = xc;  hy_c[c] = yc;
                o[c] = mulq30(yi + mulq30(yc, k->h_gc), k->h_norm);
            }
            l = o[0];
            r = o[1];
            dpos = (dpos + 1) & (HEAD_DELAY_LEN - 1);
            if (k->bin)
                room_frame(&s_room, k, x[0], x[1], &l, &r);
        }

        if (k->conv)
            conv_frame(&l, &r);                 /* headphone correction or measured room (conv.c) */

        if (k->mix)
        {
            /* the mix: music down while you talk (and the room in, mode 2), your voice on calls,
             * game sounds */
            float fl = (float) l * Q27F, fr = (float) r * Q27F, mv = (float) mon * Q31F;
            float tgt = (s_aw_voice && g_aw_mode) ? g_aw_duck : 1.0f, duck = g_aw_duck;
            gduck += ((tgt < gduck) ? a_dn : a_up) * (tgt - gduck);
            fl *= gduck;
            fr *= gduck;
            if (mt.fs <= 96000)
            {
                float e = aware_music_push(&amu, fl + fr);
                if ((++mix_div & 31) == 0)
                {
                    g_music_e = e;
                    s_aw_ducked = gduck < 0.9f;
                }
            }
            if (g_aw_mode == 2 && duck < 0.99f)
            {
                float tt = (1.0f - gduck) / (1.0f - duck) * g_aw_talk;
                fl += mv * tt;
                fr += mv * tt;
            }
            if (g_aw_call && g_aw_side > 0.0f)
            {
                fl += mv * g_aw_side;
                fr += mv * g_aw_side;
            }
            if (g_sfx_lvl_seq != sfx_lvl_seen)
            {
                sfx_lvl_seen = g_sfx_lvl_seq;
                sfx_set_level(&sfx, g_sfx_db);
            }
            if (g_sfx_req != sfx_seen)
            {
                sfx_seen = g_sfx_req;
                sfx_start(&sfx, g_sfx_id);
            }
            if (sfx_active(&sfx))
            {
                float v = sfx_next(&sfx);
                fl += v;
                fr += v;
            }
            l = f2q27(fl);
            r = f2q27(fr);
        }
        else if (s_aw_ducked)
            s_aw_ducked = 0;

        if (k->comp)
        {
            int32_t o[2];
            adsp_compressor_rms_sidechain_stereo(&comp, o, l, r, l, r);
            l = o[0];
            r = o[1];
        }

        if (k->gen)
            gen_frame(&gen, k->gen, &l, &r);

        {
            int32_t det = (int32_t)((uabs(l) > uabs(r)) ? uabs(l) : uabs(r));
            if (k->agc)
            {
                agc.threshold = g_agc_thr;
                (void) adsp_limiter_rms(&agc, det);
                l = mulq31(l, agc.gain);
                r = mulq31(r, agc.gain);
                det = mulq31(det, agc.gain);
            }
            if (k->lim)
            {
                int32_t t = g_lim_thr;
                lim.threshold = t;
                (void) adsp_limiter_peak(&lim, det);
                l = mulq31(l, lim.gain);
                r = mulq31(r, lim.gain);
                l = (l > t) ? t : (l < -t) ? -t : l;        /* catch the attack overshoot */
                r = (r > t) ? t : (r < -t) ? -t : r;
            }
        }

        yl = out_q31(l, &clips);
        yr = out_q31(r, &clips);
        ring_put(yl, yr);
        meter_put(&mt, yl, yr);
        if ((++div & 63) == 0)
        {
            uint32_t pa = uabs(yl), pb = uabs(yr);
            if (pa > s_peak[0]) s_peak[0] = pa;
            if (pb > s_peak[1]) s_peak[1] = pb;
            s_clips = clips;
            s_gain_lim = k->lim ? lim.gain : INT32_MAX;
            s_gain_agc = k->agc ? agc.gain : INT32_MAX;
            s_gain_comp = k->comp ? comp.gain : INT32_MAX;
#if XSCOPE_PROBES && defined(__xcore__)
            xscope_int(0, yl);
            xscope_int(1, yr);
            xscope_int(2, lim.gain);
#endif
        }
        note_ticks(2, t0);
    }
}

/* ---------------------------------------------------------------- analyser core */
static const float s_oct_fc[DSP_N_OCTAVES] = {
    31.5f, 63.0f, 125.0f, 250.0f, 500.0f, 1000.0f, 2000.0f, 4000.0f, 8000.0f, 16000.0f
};

static inline float bq_f(const float c[5], float s[4], float x)
{
    /* direct form I: s = x1 x2 y1 y2 */
    float y = c[0] * x + c[1] * s[0] + c[2] * s[1] - c[3] * s[2] - c[4] * s[3];
    s[1] = s[0]; s[0] = x;
    s[3] = s[2]; s[2] = y;
    return y;
}

static int cdb(float v)
{
    return (v > 1e-30f) ? (int)(1000.0f * log10f(v)) : -100000;     /* 10 log10, in 0.01 dB */
}

/* Self-measurement: a three-parameter sine fit (IEEE 1057) at the generator's frequency.
 * Pass 1 sums in 64-bit integers (24-bit samples, Q22 references), pass 2 the residual in float. */
static int32_t s_cap[MEAS_MAX_N];

static void meas_fit(const int32_t *x, unsigned n, uint32_t inc, dsp_meas_t *res)
{
    const float k2pi = 6.2831853071795865f / 4294967296.0f;
    int64_t sx = 0, sc = 0, ss = 0, scc = 0, sss = 0, scs = 0, sxc = 0, sxs = 0;
    double m[3][4], A, B, C;
    float e2 = 0.0f;
    uint32_t ph = 0;

    for (unsigned i = 0; i < n; i++, ph += inc)
    {
        float a = (float) ph * k2pi;
        int32_t c = (int32_t)(cosf(a) * 4194304.0f), s = (int32_t)(sinf(a) * 4194304.0f);
        int32_t v = x[i] >> 8;
        sx += v; sc += c; ss += s;
        scc += (int64_t) c * c; sss += (int64_t) s * s; scs += (int64_t) c * s;
        sxc += (int64_t) v * c; sxs += (int64_t) v * s;
    }
    m[0][0] = (double) scc; m[0][1] = (double) scs; m[0][2] = (double) sc; m[0][3] = (double) sxc;
    m[1][0] = (double) scs; m[1][1] = (double) sss; m[1][2] = (double) ss; m[1][3] = (double) sxs;
    m[2][0] = (double) sc;  m[2][1] = (double) ss;  m[2][2] = (double) n;  m[2][3] = (double) sx;
    /* Gauss-Jordan with partial pivoting */
    for (int c = 0; c < 3; c++)
    {
        int p = c;
        for (int rr = c + 1; rr < 3; rr++)
            if (fabs(m[rr][c]) > fabs(m[p][c])) p = rr;
        if (fabs(m[p][c]) < 1e-9)
        {
            res->amp = 0.0f;
            res->resid_rms = 0.0f;
            res->dc = 0.0f;
            res->n = n;
            return;
        }
        if (p != c)
            for (int j = 0; j < 4; j++) { double t = m[c][j]; m[c][j] = m[p][j]; m[p][j] = t; }
        for (int rr = 0; rr < 3; rr++)
            if (rr != c)
            {
                double f = m[rr][c] / m[c][c];
                for (int j = c; j < 4; j++)
                    m[rr][j] -= f * m[c][j];
            }
    }
    A = m[0][3] / m[0][0];
    B = m[1][3] / m[1][1];
    C = m[2][3] / m[2][2];
    ph = 0;
    for (unsigned i = 0; i < n; i++, ph += inc)
    {
        float a = (float) ph * k2pi;
        float c = cosf(a) * 4194304.0f, s = sinf(a) * 4194304.0f;
        float rr = (float)(x[i] >> 8) - ((float) A * c + (float) B * s + (float) C);
        e2 += rr * rr;
    }
    res->amp = (float)(sqrt(A * A + B * B) * 4194304.0 / 8388608.0);
    res->resid_rms = sqrtf(e2 / (float) n) / 8388608.0f;
    res->dc = (float)(C / 8388608.0);
    res->n = n;
}

void dsp_analysis_task(void)
{
    float aw[3][5], aws[3][4];
    float ob[DSP_N_OCTAVES][5], obs[DSP_N_OCTAVES][4];
    float acc = 0.0f, oacc[DSP_N_OCTAVES], dacc[DSP_N_OCTAVES], dsum = 0.0f, dgain = 1.0f;
    unsigned fs = 0, n = 0, rd = 0, busy = 0, nbands = 0;
    /* octave bands run on the stream averaged down to about 48 kHz (dec samples at a time):
     * on = samples into the 1 s spectrum, dn / dlen = into the 20 ms display frame */
    unsigned dec = 1, dk = 0, on = 0, dn = 0, dlen = 1;
    uint32_t t_disp = get_reference_time();
    uint32_t t_sec = get_reference_time();
    hwtimer_t tmr = hwtimer_alloc();
    float dose = 0.0f;
    unsigned play = 0;
    /* self-measurement capture */
    int cap_on = 0;
    unsigned cap_seq = 0, cap_rd = 0, cap_n = 0, cap_want = 0;
    /* firmware 3.4: the beat tracker, on the same averaged-down stream as the octave bands */
    static beat_t bt;
    int bt_was = 0;

    memset(aws, 0, sizeof aws);
    memset(obs, 0, sizeof obs);
    memset(oacc, 0, sizeof oacc);
    memset(dacc, 0, sizeof dacc);

    while (1)
    {
        unsigned w = g_ring_w, todo, t0;
        int disp = g_display_on;
        int spec = g_spectrum_on || disp;
        int beat = g_beat_on;

        /* self-measurement: copy fresh mic samples, then fit */
        if (s_meas_req != s_meas_done)
        {
            unsigned mw = g_mic_w;
            if (!cap_on || cap_seq != s_meas_req)
            {
                cap_on = 1;
                cap_seq = s_meas_req;
                cap_rd = mw;
                cap_n = 0;
                cap_want = (s_meas_n > MEAS_MAX_N) ? MEAS_MAX_N : (s_meas_n < 64 ? 64 : s_meas_n);
            }
            if (mw - cap_rd > MIC_RING_LEN)
            {
                cap_rd = mw;                    /* fell behind: start the capture again */
                cap_n = 0;
            }
            while (cap_rd != mw && cap_n < cap_want)
                s_cap[cap_n++] = g_mic_ring[cap_rd++ & MIC_RING_MASK];
            if (cap_n >= cap_want)
            {
                dsp_meas_t r;
                meas_fit(s_cap, cap_n, g_gen_inc, &r);
                r.seq = cap_seq;
                s_meas_res = r;
                s_meas_done = cap_seq;
                cap_on = 0;
            }
        }

        if (g_dsp_fs != fs)
        {
            fs = g_dsp_fs;
            if (fs)
            {
                unsigned fsd;
                dsp_design_aweight((float) fs, aw);
                dec = (fs + 24000) / 48000;
                if (dec < 1)
                    dec = 1;
                fsd = fs / dec;
                dgain = 1.0f / (float) dec;
                dlen = fsd / DSP_DISPLAY_HZ;
                nbands = 0;
                beat_init(&bt, (float) fsd);
                for (int i = 0; i < DSP_N_OCTAVES; i++)
                    if (s_oct_fc[i] < 0.4f * (float) fsd)    /* 16 kHz still fits at 44.1 kHz */
                    {
                        dsp_design_octave((float) fsd, s_oct_fc[i], ob[i]);
                        nbands = i + 1;
                    }
            }
            memset(aws, 0, sizeof aws);
            memset(obs, 0, sizeof obs);
            acc = dsum = 0.0f;
            memset(oacc, 0, sizeof oacc);
            memset(dacc, 0, sizeof dacc);
            n = dk = on = dn = 0;
            rd = w;
        }
        /* nothing new for 100 ms (no stream, or the hub stopped): the display goes dark */
        if (get_reference_time() - t_disp > 10000000u)
        {
            for (unsigned b = 0; b < DSP_N_OCTAVES; b++)
                s_disp[b] = -100000;
            s_disp_seq = s_disp_seq + 1;
            t_disp = get_reference_time();
        }
        if (fs == 0)
        {
            hwtimer_wait_until(tmr, hwtimer_get_time(tmr) + 100000);     /* 1 ms */
            continue;
        }
        if (w - rd > RING_LEN - 1024)
            rd = w - 1024;                      /* fell behind: skip ahead */
        todo = w - rd;
        if (todo > 2048)
            todo = 2048;
        if (beat && !bt_was)
        {
            beat_init(&bt, (float)(fs / dec));  /* a fresh start for each game */
            s_beat_period = s_beat_conf = 0;
            s_beat_seen = 0;
        }
        bt_was = beat;
        t0 = get_reference_time();
        for (unsigned i = 0; i < todo; i++)
        {
            float x = (float) g_ring[(rd + i) & RING_MASK] * (1.0f / 2147483648.0f);
            float y = bq_f(aw[2], aws[2], bq_f(aw[1], aws[1], bq_f(aw[0], aws[0], x)));
            acc += y * y;
            if (spec || beat)
            {
                dsum += x;
                if (++dk >= dec)
                {
                    float xd = dsum * dgain;
                    dsum = 0.0f;
                    dk = 0;
                    if (beat && beat_push(&bt, xd))
                    {
                        /* when it played: the batch ends about now */
                        s_beat_t = get_reference_time() - (todo - 1 - i) * (100000000u / fs);
                        s_beat_period = beat_period_ms(&bt);
                        s_beat_conf = beat_conf(&bt);
                        s_beat_seen = 1;
                    }
                    for (unsigned b = 0; spec && b < nbands; b++)
                    {
                        float z = bq_f(ob[b], obs[b], xd);
                        oacc[b] += z * z;
                        dacc[b] += z * z;
                    }
                    if (spec)
                        on++;
                    if (spec && ++dn >= dlen)
                    {
                        for (unsigned b = 0; b < DSP_N_OCTAVES; b++)
                        {
                            s_disp[b] = (disp && b < nbands && !dop_raw()) ? cdb(2.0f * dacc[b] / (float) dn) : -100000;
                            dacc[b] = 0.0f;
                        }
                        dn = 0;
                        s_disp_seq = s_disp_seq + 1;
                        t_disp = get_reference_time();
                    }
                }
            }
            if (++n >= fs)
            {
                float off = g_spl_offset_db;
                float ms = acc / (float) n;
                /* SPL = offset (full-scale sine) + 3 dB + 10 log10(mean square) */
                if (!dop_raw() && off > -500.0f && ms > 1e-14f)
                {
                    float spl = off + 3.0103f + 10.0f * log10f(ms);
                    float pa2 = 4e-10f * powf(10.0f, spl / 10.0f);
                    dose += pa2;                /* one second */
                    if (spl > 40.0f)
                        play++;
                    s_spl_cdb = (int)(spl * 100.0f);
                }
                else
                    s_spl_cdb = -100000;
                s_dose = dose;
                s_play_s = play;
                for (unsigned b = 0; b < DSP_N_OCTAVES; b++)
                {
                    s_spec[b] = (g_spectrum_on && b < nbands && on) ? cdb(2.0f * oacc[b] / (float) on) : -100000;
                    oacc[b] = 0.0f;
                }
                on = 0;
                acc = 0.0f;
                n = 0;
            }
        }
        rd += todo;
        busy += get_reference_time() - t0;
        if (get_reference_time() - t_sec >= 100000000u)
        {
            s_ana_pct = busy / 1000000u;
            busy = 0;
            t_sec = get_reference_time();
        }
        if (todo < 256)
            hwtimer_wait_until(tmr, hwtimer_get_time(tmr) + 100000);     /* 1 ms */
    }
}

/* ---------------------------------------------------------------- controller side */
static int needs_processing(const dsp_cfg_t *c)
{
    return c->pre_db < -0.005f || c->nb > 0 || c->pers || c->loud || c->mono || c->xfeed || c->comp
        || c->agc || c->lim || c->gen || c->chr || c->conv || c->mix;
}

int dsp_busy(void)
{
    return g_dsp_req != g_dsp_cur || s_fade != 0;
}

int dsp_apply(const dsp_cfg_t *c)
{
    unsigned fs = g_dsp_fs;
    int cur, target;

    if (dsp_busy())
        return 0;
    if (fs == 0 || c->fs != fs)
        return 1;                               /* nothing playing yet, or a stale rate */
    cur = g_dsp_cur;
    if (c->bypass || fs > DSP_MAX_FS || !needs_processing(c))
    {
        if (cur != -1)
            g_dsp_req = -1;
        g_dsp_designed_fs = fs;
        s_last_cfg = *c;
        s_have_cfg = 1;
        return 1;
    }
    if (s_have_cfg && cur >= 0 && g_dsp_bank[cur].fs == fs && memcmp(&s_last_cfg, c, sizeof *c) == 0)
    {
        g_dsp_designed_fs = fs;
        return 1;                               /* already playing exactly this */
    }
    target = (cur == 0) ? 1 : 0;
    dsp_design_bank(&g_dsp_bank[target], c);
    s_last_cfg = *c;
    s_have_cfg = 1;
    g_dsp_designed_fs = fs;
    g_dsp_req = target;
    return 1;
}

void dsp_set_loudness(unsigned fs, float low_db, float high_db)
{
    q2_30 lo[8], hi[8];
    left_shift_t lo_sh, hi_sh;
    if (fs == 0)
        return;
    dsp_design_loudness(fs, low_db, high_db, lo, &lo_sh, hi, &hi_sh);
    g_loud_seq = g_loud_seq + 1;                /* odd: writing */
    for (int i = 0; i < 8; i++)
    {
        g_loud_coeffs[0][i] = lo[i];
        g_loud_coeffs[1][i] = hi[i];
    }
    g_loud_lsh[0] = lo_sh;
    g_loud_lsh[1] = hi_sh;
    g_loud_seq = g_loud_seq + 1;                /* even: done */
}

void dsp_set_limits(float peak_thr_dbfs, float agc_thr_dbfs)
{
    g_lim_thr = dsp_db_to_q27(peak_thr_dbfs);
    g_agc_thr = dsp_db_to_q27_pow(agc_thr_dbfs);
}

void dsp_set_generator(float freq, float level_dbfs, unsigned ch_mask)
{
    unsigned fs = g_dsp_fs ? g_dsp_fs : 48000;
    if (freq < 1.0f) freq = 1.0f;
    if (freq > 0.45f * (float) fs) freq = 0.45f * (float) fs;
    if (level_dbfs > 0.0f) level_dbfs = 0.0f;
    g_gen_inc = (uint32_t)(freq / (float) fs * 4294967296.0f);
    g_gen_amp = dsp_db_to_q27(level_dbfs);
    g_gen_ch = ch_mask & 3;
}

void dsp_gen_trigger(void)
{
    g_gen_trig = g_gen_trig + 1;
}

uint32_t dsp_gen_inc(void)
{
    return g_gen_inc;
}

void dsp_set_spl_offset(float db)
{
    g_spl_offset_db = db;
}

void dsp_set_spectrum(int on)
{
    g_spectrum_on = on ? 1 : 0;
}

void dsp_set_display(int on)
{
    g_display_on = on ? 1 : 0;
}

unsigned dsp_read_bands(int b[DSP_N_OCTAVES])
{
    for (unsigned i = 0; i < DSP_N_OCTAVES; i++)
        b[i] = s_disp[i];
    return s_disp_seq;
}

unsigned dsp_read_levels(int lv[4])
{
    static unsigned rd = 0;
    unsigned w = s_lvl_w, cnt = 0;
    uint64_t sq[2] = {0, 0};
    uint32_t pk[2] = {0, 0};
    if (w - rd > LVL_BLOCKS - 1)
        rd = w - (LVL_BLOCKS - 1);
    for (; rd != w; rd++)
    {
        volatile lvl_blk_t *e = &s_lvl[rd % LVL_BLOCKS];
        for (int c = 0; c < 2; c++)
        {
            sq[c] += e->sq[c];
            if (e->pk[c] > pk[c]) pk[c] = e->pk[c];
        }
        cnt += e->n;
    }
    for (int c = 0; c < 2; c++)
    {
        double ms = cnt ? (double) sq[c] / (double) cnt / 274877906944.0 : 0.0;
        lv[c] = (ms > 1e-14) ? (int)(1000.0 * log10(ms) + 301.0) : -100000;
        lv[2 + c] = pk[c] ? (int)(2000.0 * log10((double) pk[c] / 2147483648.0)) : -100000;
    }
    return s_clips;
}

int dsp_speakers_active(void)
{
    return s_bin_on && !dop_raw();
}

static int gain_cdb(int32_t g)
{
    if (g >= INT32_MAX - 1)
        return 0;
    if (g <= 0)
        return -100000;
    return (int)(2000.0f * log10f((float) g / 2147483647.0f));
}

void dsp_read_stats(dsp_stats_t *s)
{
    for (int i = 0; i < 3; i++)
    {
        s->ticks[i] = s_ticks[i];
        s_ticks[i] = 0;
    }
    s->ticks[3] = ups_read_ticks();
    s->analyser_pct = s_ana_pct;
    for (int c = 0; c < 2; c++)
    {
        uint32_t p = s_peak[c];
        s_peak[c] = 0;
        s->peak_cdb[c] = p ? (int)(2000.0f * log10f((float) p / 2147483648.0f)) : -100000;
        s->rms_ddb[c] = s_rms_ddb[c];
    }
    s->clips = s_clips;
    s->gr_lim_cdb = gain_cdb(s_gain_lim);
    s->gr_agc_cdb = gain_cdb(s_gain_agc);
    s->gr_comp_cdb = gain_cdb(s_gain_comp);
    s->bits = s_bits;
    s->ppm_c = s_ppm_c;
    s->spl_cdb = s_spl_cdb;
    s->dose_pa2s = s_dose;
    s->play_s = s_play_s;
    for (int b = 0; b < DSP_N_OCTAVES; b++)
        s->spectrum_cdb[b] = s_spec[b];
    s->ups_miss = ups_misses();
}

/* ---------------------------------------------------------------- self-measurement */
void dsp_meas_enable(int on)
{
    g_meas_on = on ? 1 : 0;
}

unsigned dsp_meas_capture(unsigned n)
{
    s_meas_n = n;
    s_meas_req = s_meas_req + 1;
    return s_meas_req;
}

int dsp_meas_result(dsp_meas_t *r)
{
    if (s_meas_done != s_meas_req)
        return 0;
    *r = s_meas_res;
    return 1;
}

/* ---------------------------------------------------------------- status */
unsigned dsp_fs(void)                   { return g_dsp_fs; }
unsigned dsp_silent_frames(void)        { return s_silent; }
int      dsp_dop_seen(void)             { return dop_raw(); }
int      dsp_dop_active(void)           { return dop_raw() && ups_ratio() == 1; }
int      dsp_dsd_pcm(void)              { return s_dsd_conv; }
int      dsp_dsd_pcm_setting(void)      { return g_dsd_pcm; }
void     dsp_set_dsd_pcm(int on)        { g_dsd_pcm = on ? 1 : 0; }
int      dsp_needs_design(void)         { return g_dsp_fs != 0 && g_dsp_fs != g_dsp_designed_fs; }
int      dsp_processing(void)           { return g_dsp_cur >= 0 && !dop_raw(); }

int dsp_active_giveback_cdb(void)
{
    int c = g_dsp_cur;
    return (c >= 0 && !dop_raw()) ? g_dsp_bank[c].giveback_cdb : 0;
}

int dsp_requested_giveback_cdb(void)
{
    int c = g_dsp_req;
    return (c >= 0) ? g_dsp_bank[c].giveback_cdb : 0;
}

int dsp_active_loud(void)
{
    int c = g_dsp_cur;
    return (c >= 0 && !dop_raw()) ? g_dsp_bank[c].loud : 0;
}

int dsp_requested_loud(void)
{
    int c = g_dsp_req;
    return (c >= 0) ? g_dsp_bank[c].loud : 0;
}
