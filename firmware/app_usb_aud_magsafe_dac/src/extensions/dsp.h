// MagSafe hi-fi DAC, firmware 3.4: the audio-path DSP on tile 1 (dsp.c, dsp_design.c, dsp_ups.c,
// dsp_char.c, conv.c).
//
//   USB -> lib_xua audio hub -> UserBufferManagement() --L, mic--> EQ core (left) --+
//                                   ^                  --R------> EQ core (right) -+-> stereo core --+
//                                   +--------- L, R, processed mic ----------------------------------+
//   stereo core --(ring buffer)--> analyser core (A-weighted level, listening dose, octave bands,
//                                                 self-measurement)
//   with upsampling on: UserBufferManagement() --L, R--> upsampler --> 2, 4 or 8 frames to the DAC
//
// The EQ cores run up to three 8-biquad cascades per channel: the static EQ (preset or up to ten
// custom bands) and the personal EQ (per ear). The left EQ core also cleans up the headset mic
// (high-pass, noise gate, automatic level) on its way to USB.
//
// The hub keeps the raw samples whenever no processing is wanted, so the default is bit-exact.
// All configuration comes from the DAC controller task (dac_logic.c) on the same tile.
#ifndef DSP_H_
#define DSP_H_

#define DSP_N_PRESETS           (5)         /* 0 flat, 1 warm, 2 bass, 3 vocal, 4 smooth */
#define DSP_EQ_CUSTOM           (5)         /* the custom bands (dev console / AutoEQ import) */
#define DSP_N_EQ                (PROFILE_N_EQ)  /* profile.h: presets and the custom EQ */
#define DSP_MAX_BANDS           (16)        /* static EQ bands (the custom EQ has up to ten) */
#define DSP_N_CASC              (3)         /* 8-biquad cascades per channel (static + personal EQ) */
#define DSP_N_OCTAVES           (10)        /* 31.5 Hz ... 16 kHz */
#define DSP_DISPLAY_HZ          (50)        /* octave-band frames for the spectrum display */

#ifdef __XC__
/* Threads, started from xua_conf_tasks.h (each runs forever on tile 1) */
void dsp_hub_register(streaming chanend to_eq_l, streaming chanend to_eq_r, streaming chanend from_st);
void dsp_ns_register(streaming chanend to_ns);  /* firmware 3.4: the mic to tile 0's suppressor (ns.h) */
void dsp_eq_task(streaming chanend c_in, streaming chanend c_out, unsigned ch);
void dsp_stereo_task(streaming chanend c_l, streaming chanend c_r, streaming chanend c_out);
void dsp_analysis_task(void);
void dsp_ups_start(void);                   /* never returns: becomes the upsampler (dsp_ups.c) */
#else
#include <stdint.h>
#include "xcore_compat.h"
#include "profile.h"

void dsp_hub_register(chanend_t to_eq_l, chanend_t to_eq_r, chanend_t from_st);
void dsp_eq_task(chanend_t c_in, chanend_t c_out, unsigned ch);
void dsp_stereo_task(chanend_t c_l, chanend_t c_r, chanend_t c_out);
void dsp_analysis_task(void);
void dsp_ups_start(void);                   /* xcore: allocates the hub's channel, runs the upsampler */
void dsp_ups_register(chanend_t to_ups);    /* (host tests wire the channel themselves) */
void dsp_ups_task(chanend_t c_in);

typedef struct {
    unsigned type;          /* BAND_* (profile.h) */
    float    freq;          /* Hz */
    float    gain_db;
    float    q;
} dsp_band_t;

/* Structural settings: a change designs a new filter bank and crossfades to it (about 12 ms) */
typedef struct {
    unsigned    fs;
    int         bypass;     /* force bit-exact */
    float       pre_db;     /* digital pre-gain, <= 0 */
    float       giveback_db;/* gain the DAC volume adds back while this bank plays (pre-gain, makeup) */
    int         nb;
    dsp_band_t  band[DSP_MAX_BANDS];
    int         pers;       /* personal EQ in the chain */
    float       pers_db[2][PERS_BANDS];     /* per ear, at pers_freq[] */
    float       pers_bal_db;                /* + = right louder: the left is turned down */
    int         loud;       /* the two slewed loudness shelves are in the chain */
    int         mono;
    int         xfeed;      /* 0 off, 1 bs2b, 2 head model, 3 speakers in a room */
    int         comp;       /* commute compressor */
    int         agc;        /* slow average limiter */
    int         lim;        /* peak limiter */
    int         gen;        /* GEN_* */
    /* firmware 3.4 */
    int         chr;        /* CHAR_*: tape / tube / vinyl (dsp_char.c) */
    int         chr_drive, chr_noise, chr_wow;  /* 0-100 */
    int         conv;       /* the convolution engine (conv.c) in the chain, after the crossfeed */
    int         mix;        /* the mix stage: ducking and talk-through, call sidetone, game sounds */
} dsp_cfg_t;

typedef struct {
    unsigned    ticks[4];           /* worst 100 MHz ticks per frame since the last read: EQ L, EQ R,
                                       stereo, upsampler (per input frame) */
    unsigned    analyser_pct;       /* analyser core busy, % */
    int         peak_cdb[2];        /* output peak since the last read, 0.01 dBFS */
    unsigned    clips;              /* samples that hit full scale (total) */
    int         gr_lim_cdb, gr_agc_cdb, gr_comp_cdb;    /* gain reduction now, 0.01 dB */
    unsigned    bits;               /* effective bits of the incoming stream (last second) */
    int         ppm_c;              /* audio oscillator vs the XMOS crystal, 0.01 ppm */
    int         spl_cdb;            /* A-weighted level, last second, 0.01 dB SPL */
    float       dose_pa2s;          /* exposure since power-up */
    unsigned    play_s;             /* seconds with sound since power-up */
    int         spectrum_cdb[DSP_N_OCTAVES];
    int         rms_ddb[2];         /* output RMS, last second, 0.1 dBFS (-1000 = silence) */
    unsigned    ups_miss;           /* upsampler frames not ready in time (total) */
} dsp_stats_t;

/* self-measurement capture result (analyser core): a sine fit at the generator's frequency */
typedef struct {
    unsigned    seq;                /* = the dsp_meas_capture() call it answers */
    unsigned    n;                  /* samples used */
    float       amp;                /* fitted sine amplitude, full scale = 1 */
    float       resid_rms;          /* RMS of what is left: distortion + noise */
    float       dc;
} dsp_meas_t;

/* ---- called from the DAC controller task only */
int      dsp_apply(const dsp_cfg_t *cfg);   /* 0 = a previous change is still fading, call again */
void     dsp_set_loudness(unsigned fs, float low_db, float high_db);
void     dsp_set_limits(float peak_thr_dbfs, float agc_thr_dbfs);
void     dsp_set_generator(float freq, float level_dbfs, unsigned ch_mask);
void     dsp_set_spl_offset(float db);      /* dB SPL of a digital full-scale sine, -1000 = muted */
void     dsp_set_spectrum(int on);
void     dsp_set_display(int on);        /* fast bands for the rev 2.5 spectrum display */
void     dsp_read_stats(dsp_stats_t *s);    /* resets the peak and tick maxima */
void     dsp_preset(unsigned preset, dsp_band_t band[DSP_MAX_BANDS], int *nb, float *pre_db);
void     dsp_gen_trigger(void);             /* restart a GEN_BURST */
/* EQ response of the static bands at the display's ten octave bands, 0.5 dB (dsp_design.c) */
void     dsp_eq_curve(const dsp_cfg_t *c, int half_db[DSP_N_OCTAVES]);
/* response of one band at f, dB (RBJ cookbook magnitude, float; the web page uses the same) */
float    dsp_band_db(const dsp_band_t *b, float fs, float f);
/* personal EQ: the eight peaking bands per ear that give pers_db at pers_freq[] (dsp_design.c) */
void     dsp_design_pers(const float target_db[PERS_BANDS], float fs, dsp_band_t out[PERS_BANDS]);

/* firmware 3.4: conversation awareness (lower the music while you talk, hear the room), the call
 * sidetone, the mic through tile 0's noise suppressor, game sounds, the beat tracker */
void     dsp_set_aware(int mode, int duck_db, int talk_db, int sidetone_db, int call);
void     dsp_set_ns_route(int on);
void     dsp_set_sfx_level(int dbfs);
void     dsp_sfx(unsigned id);              /* SFX_* */
void     dsp_set_beat(int on);              /* run the beat tracker (a game wants it) */

/* headset mic clean-up */
void     dsp_set_mic_opts(int hpf, int gate, int agc, int target_dbfs);
int      dsp_mic_gain_ddb(void);            /* gate x automatic level now, 0.1 dB */
int      dsp_mic_gate_closed(void);

/* self-measurement (meas.c drives these) */
void     dsp_meas_enable(int on);           /* the hub copies the raw mic samples for the analyser */
unsigned dsp_meas_capture(unsigned n);      /* fit the next n mic samples at the generator frequency */
int      dsp_meas_result(dsp_meas_t *r);    /* 1 once the last capture is done */
uint32_t dsp_gen_inc(void);                 /* the generator's phase step per frame (2^32 = a cycle) */
#endif

/* ---- status, callable from C and XC */
unsigned dsp_fs(void);                      /* current sample rate (0 before the first stream) */
unsigned dsp_read_bands(int b[DSP_N_OCTAVES]);  /* display bands, 0.01 dBFS; returns the frame count */
unsigned dsp_silent_frames(void);           /* consecutive all-zero frames, saturates */
int      dsp_dop_active(void);              /* DoP being played (markers seen, DAC at the stream rate) */
int      dsp_dop_seen(void);                /* DoP markers in the stream (also while upsampling holds it off) */
                                            /* (both: only DoP the DAC decodes, not DoP converted to PCM) */
int      dsp_dsd_pcm(void);                 /* firmware 3.5: DoP is being converted to PCM (dsd2pcm.h) */
int      dsp_dsd_pcm_setting(void);
void     dsp_set_dsd_pcm(int on);           /* P_DSD_PCM */
int      dsp_needs_design(void);            /* the rate changed since the last dsp_apply() */
int      dsp_processing(void);              /* the hub is playing the processed path */
int      dsp_busy(void);                    /* a crossfade to a new bank is in progress */
int      dsp_active_giveback_cdb(void);     /* giveback of the bank in use, 0.01 dB (0 when bit-exact) */
int      dsp_requested_giveback_cdb(void);  /* giveback of the bank asked for */
int      dsp_active_loud(void);             /* the bank in use has the loudness shelves */
int      dsp_requested_loud(void);

/* rev 3.0 headset (MIC_IN): the ADC's channel 1 (remote sense, DC) averaged over 256 frames in
 * 24-bit counts; returns a count that moves on every new average (it stops without I2S) */
unsigned dsp_remote_level(int lvl[1]);
void     dsp_set_mic(int live);             /* 0 = the USB input gets silence (ramped) */
unsigned dsp_mic_peak(void);                /* |mic| peak since the last call, 31-bit */

/* display meters: output RMS and peak of each channel since the last call, 0.01 dBFS
 * (lv[0] RMS L, [1] RMS R, [2] peak L, [3] peak R; -100000 = silence); returns the clip count */
unsigned dsp_read_levels(int lv[4]);
int      dsp_speakers_active(void);         /* xfeed 3 with the room (not above BINAURAL_MAX_FS) */

/* firmware 3.4 */
#define AW_VOICE                (1u << 4)   /* dsp_aware_word(): your voice on the mic now */
#define AW_DUCKED               (1u << 5)   /*   the music is down */
unsigned dsp_aware_word(void);
unsigned dsp_beat_word(void);               /* T_BEAT */
/* the beat for the rhythm game: period (ms, 0 = none) | confidence % << 16, and ms since the
 * last beat (dsp_read_bands' frame carries both, DI_BEAT / DI_BEAT_AGO) */
void     dsp_beat_now(unsigned b[2]);
#ifndef __XC__
void     dsp_ns_register(chanend_t to_ns);  /* the streaming channel to tile 0's suppressor */
#endif

#endif
