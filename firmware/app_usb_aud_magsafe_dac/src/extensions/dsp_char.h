// MagSafe hi-fi DAC, firmware 3.4: tape, tube and vinyl character (dsp_char.c). C only.
//
// Runs in each EQ core after the EQ, one channel each, in float (full scale = 1):
//
//   pre-emphasis -> saturator (2x oversampled up to 96 kHz) -> DC block -> tone (up to three
//   biquads) -> wow and flutter (a modulated delay) -> noise (hiss, surface noise, crackle)
//
//   tape   symmetric soft saturation behind a treble pre-emphasis (and the de-emphasis after it),
//          the low "head bump", high-frequency loss that grows with the drive, wow (0.9 Hz),
//          flutter (6.3 Hz) and a slow random drift, tape hiss
//   tube   asymmetric saturation (second harmonic first, as a single-ended triode stage), a touch of
//          low warmth, the output transformer's top end, a little hiss
//   vinyl  mild asymmetric saturation, a softer top, wow at 33 1/3 rpm (0.555 Hz) and warp,
//          surface noise, rumble, crackle and pops; the stereo core adds the cartridge's
//          crosstalk and narrows the bass (char_stereo())
//
// Both channels' modulation and crackle timing come from each core's own sample count, which the
// two cores keep in step (they restart it on every bank change), so the stereo image stays put.
// Small signals pass at unity gain whatever the drive; the saturator only bends the peaks.
#ifndef DSP_CHAR_H_
#define DSP_CHAR_H_

#include <stdint.h>

#define CHAR_HB_TAPS            (12)        /* halfband filter: odd taps per side (47-tap filter) */
#define CHAR_DLY_LEN            (1024)      /* wow delay line, samples (power of two) */
#define CHAR_POST_BQ            (3)

typedef struct {
    float    b[5];                          /* b0 b1 b2 a1 a2 */
} char_bq_t;

typedef struct {
    int      mode;                          /* CHAR_* (board.h); 0 = not in the chain */
    int      os;                            /* 2x oversampling */
    float    fs;
    int      has_pre;
    char_bq_t pre;
    int      npost;
    char_bq_t post[CHAR_POST_BQ];
    float    k, bias, t_b, norm;            /* saturator: T(k (x + bias)) - T(k bias), x norm */
    float    dc_a;                          /* DC blocker pole */
    /* wow and flutter, as delay modulation in samples */
    int      wow;
    float    d0;                            /* centre delay */
    float    w_amp, w_inc;                  /* wow: amplitude (samples), phase step per sample (cycles) */
    float    f_amp, f_inc;                  /* flutter */
    float    r_amp;                         /* slow random drift */
    unsigned r_len;                         /* samples per random step */
    /* noise, linear amplitudes */
    float    hiss, hiss_a;                  /* white through a one-pole high-pass */
    float    surf, surf_hp, surf_lp;        /* vinyl surface noise: band-passed white */
    float    rumble, rumble_a;              /* vinyl rumble (the same in both channels) */
    float    crk_p;                         /* clicks per sample (probability) */
    float    crk_amp;                       /* typical click amplitude */
    float    crk_c1, crk_c2, pop_c1, pop_c2;/* click and pop resonators: y = c1 y1 - c2 y2 + x */
    /* stereo (vinyl, stereo core): Q30 gains */
    int32_t  xtalk_q30, monob_q30, monob_a_q30;
} char_design_t;

typedef struct {
    float    pre[2];
    float    xh[4 * CHAR_HB_TAPS];          /* interpolator input, doubled ring (24 + 24) */
    float    vo[4 * CHAR_HB_TAPS];          /* decimator odd phase, doubled ring */
    float    ve[2 * CHAR_HB_TAPS];          /* decimator even phase, doubled ring (12 + 12) */
    unsigned px, pe;                        /* ring positions */
    float    dc_x, dc_y;
    float    post[CHAR_POST_BQ][2];
    float    dly[CHAR_DLY_LEN];
    unsigned dpos;
    float    dcur, dstep;                   /* delay now and its slope until the next control point */
    float    ph_w, ph_f, ph_q;              /* wow / flutter phases, cycles */
    float    hiss_w1, hiss_z;               /* hiss high-pass */
    float    surf_w1, surf_hp, surf_lp;     /* surface noise band-pass */
    float    rum1, rum2;                    /* rumble low-pass (two poles) */
    float    crk1, crk2, pop1, pop2;        /* click and pop resonators */
    uint32_t rng;
    uint32_t n;                             /* samples since the bank started (both cores alike) */
} char_state_t;

/* stereo part (vinyl) in the stereo core: Q27 samples */
typedef struct {
    int32_t  lp;
} char_stereo_t;

/* design for one rate: mode CHAR_*, drive / noise / wow 0-100 */
void  char_design(char_design_t *d, int mode, int drive, int noise, int wow, float fs);
void  char_reset(char_state_t *s, unsigned ch);
float char_process(char_state_t *s, const char_design_t *d, float x, unsigned ch);
void  char_stereo(char_stereo_t *s, const char_design_t *d, int32_t *l, int32_t *r);

#endif
