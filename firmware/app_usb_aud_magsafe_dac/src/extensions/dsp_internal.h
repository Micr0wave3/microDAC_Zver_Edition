// MagSafe hi-fi DAC, firmware 3.2: state shared between dsp.c (the audio threads) and
// dsp_design.c (filter design, run by the DAC controller task). C only.
#ifndef DSP_INTERNAL_H_
#define DSP_INTERNAL_H_

#include <stdint.h>
#include "xcore_compat.h"
#include "dsp.h"
#include "dsp_char.h"

#define HEAD_DELAY_LEN          (256)       /* contralateral delay line, enough for 384 kHz */
#define RING_LEN                (8192)      /* stereo core -> analyser, mono samples */
#define RING_MASK               (RING_LEN - 1)
#define MIC_RING_LEN            (2048)      /* hub -> analyser, raw mic (self-measurement) */
#define MIC_RING_MASK           (MIC_RING_LEN - 1)

/* speakers in a room (xfeed 3), sized for BINAURAL_MAX_FS = 96 kHz */
#define BIN_TAPS                (24)        /* first-order reflections: 2 speakers x 6 walls x 2 ears */
#define BIN_ER_LEN              (2048)      /* reflection delay line per channel (21 ms at 96 kHz) */
#define BIN_ER_MASK             (BIN_ER_LEN - 1)
#define BIN_FDN_LINES           (4)
#define BIN_FDN_BUF             (5400)      /* the four reverb delay lines together (56 ms at 96 kHz) */

/* One complete filter bank. The controller fills the bank the audio threads are not using; the
 * hub switches banks while the output is faded to silence. */
typedef struct {
    unsigned        fs;
    int32_t         pre[2];                 /* pre-gain per channel, Q31 (INT32_MAX = none) */
    int             pre_cdb;
    int             giveback_cdb;
    int             ncasc;                  /* 8-biquad cascades in use (both channels) */
    q2_30           coeffs[2][DSP_N_CASC][48] DSP_ALIGN8;   /* 8 biquads x 5 (+ padding: the VPU loads 8 words) */
    left_shift_t    lsh[2][DSP_N_CASC][8];
    int             loud;
    int             mono;
    int             xfeed;
    /* bs2b (Q30) */
    int32_t         lo_a0, lo_b1, hi_a0, hi_a1, hi_b1, xgain;
    /* head model (Q30): ipsilateral and contralateral first-order shelves, delay, gains */
    int32_t         hi_b0, hi_b1x, hi_a1x, hc_b0, hc_b1, hc_a1;
    int32_t         h_gc, h_norm;
    unsigned        h_dint;
    int32_t         h_dfrac;                /* Q30 */
    /* speakers in a room: the head model for the direct sound, plus (float, full scale = 1) */
    int             bin;                    /* the room is in */
    unsigned        n_tap;
    uint16_t        tap_d[BIN_TAPS];        /* delay behind the direct sound, samples */
    uint8_t         tap_src[BIN_TAPS];      /* which speaker (input channel) */
    uint8_t         tap_grp[BIN_TAPS];      /* ear * 2 + 1 if it reaches that ear round the head */
    float           tap_g[BIN_TAPS];
    float           sh_b0, sh_b1, sh_a1;    /* head shadow for reflections from the far side */
    float           er_lp, er_hp;           /* reflections' tone: one-pole low-pass / high-pass */
    unsigned        fdn_len[BIN_FDN_LINES];
    float           fdn_g[BIN_FDN_LINES];   /* loop gain per line (reverb time) */
    float           fdn_damp;               /* in-loop low-pass */
    float           fdn_wet;
    unsigned        fdn_pre;                /* reverb pre-delay, samples (from the reflection line) */
    float           bin_gain;               /* overall level of the room mix (the DAC gives it back) */
    int             comp;
    compressor_stereo_t comp_init;
    int             agc;
    limiter_t       agc_init;
    int             lim;
    limiter_t       lim_init;
    int             gen;
    /* firmware 3.4 */
    char_design_t   chr;                    /* tape / tube / vinyl, both EQ cores (same design) */
    int             conv;                   /* convolution engine after the crossfeed */
    int             mix;                    /* the mix stage: awareness, sidetone, game sounds */
} dsp_bank_t;

extern dsp_bank_t       g_dsp_bank[2];

/* hub <-> controller */
extern volatile int     g_dsp_req;          /* bank the controller asks for, -1 = bit-exact */
extern volatile int     g_dsp_cur;          /* bank the hub plays (written by the hub only) */
extern volatile int     g_dsp_bank_sel;     /* bank the stages run, -1 = pass through (hub only) */
extern volatile unsigned g_dsp_fs;
extern volatile unsigned g_dsp_designed_fs;

/* continuous controls, read by the stages every frame */
extern volatile unsigned g_loud_seq;        /* odd while the controller writes */
extern q2_30            g_loud_coeffs[2][8] DSP_ALIGN8;
extern volatile left_shift_t g_loud_lsh[2];
extern volatile int32_t g_lim_thr;          /* peak, Q27 linear */
extern volatile int32_t g_agc_thr;          /* average, Q27 power */
extern volatile uint32_t g_gen_inc;         /* phase increment, 2^32 = one cycle per frame */
extern volatile int32_t g_gen_amp;          /* Q27 */
extern volatile unsigned g_gen_ch;
extern volatile unsigned g_gen_fs;
extern volatile unsigned g_gen_trig;        /* GEN_BURST restarts when this changes */

/* analysis */
extern volatile int32_t g_ring[RING_LEN];
extern volatile unsigned g_ring_w;
extern volatile float   g_spl_offset_db;
extern volatile int     g_spectrum_on;
extern volatile int     g_display_on;

/* design helpers (dsp_design.c) */
int  dsp_design_bank(dsp_bank_t *k, const dsp_cfg_t *c);
void dsp_design_loudness(unsigned fs, float low_db, float high_db,
                         q2_30 lo[8], left_shift_t *lo_sh, q2_30 hi[8], left_shift_t *hi_sh);
void dsp_design_aweight(float fs, float coef[3][5]);       /* float biquads, b0 b1 b2 a1 a2 */
void dsp_design_octave(float fs, float fc, float coef[5]);
void dsp_design_mic_hpf(float fs, float coef[5]);         /* 100 Hz, 2nd-order Butterworth */
int32_t dsp_db_to_q27(float db);
int32_t dsp_db_to_q27_pow(float db);

#endif
