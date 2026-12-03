// MagSafe hi-fi DAC, firmware 2.5: the audio-path DSP on tile 1 (dsp.c, dsp_design.c).
//
//   USB -> lib_xua audio hub -> UserBufferManagement() --L--> EQ core (left)  --+
//                                   ^                  --R--> EQ core (right) --+--> stereo core --+
//                                   +--------------------------------------------------------------+
//   stereo core --(ring buffer)--> analyser core (A-weighted level, listening dose, octave bands)
//
// The hub keeps the raw samples whenever no processing is wanted, so the default is bit-exact.
// All configuration comes from the DAC controller task (dac_logic.c) on the same tile.
#ifndef DSP_H_
#define DSP_H_

#define DSP_N_PRESETS           (5)         /* 0 flat, 1 warm, 2 bass, 3 vocal, 4 smooth */
#define DSP_EQ_CUSTOM           (5)         /* the custom bands (dev console / AutoEQ import) */
#define DSP_N_EQ                (6)
#define DSP_MAX_BANDS           (8)         /* static EQ biquads per channel */
#define DSP_N_OCTAVES           (10)        /* 31.5 Hz ... 16 kHz */
#define DSP_DISPLAY_HZ          (50)        /* octave-band frames for the spectrum display */

#ifdef __XC__
/* Threads, started from xua_conf_tasks.h (each runs forever on tile 1) */
void dsp_hub_register(streaming chanend to_eq_l, streaming chanend to_eq_r, streaming chanend from_st);
void dsp_eq_task(streaming chanend c_in, streaming chanend c_out, unsigned ch);
void dsp_stereo_task(streaming chanend c_l, streaming chanend c_r, streaming chanend c_out);
void dsp_analysis_task(void);
#else
#include <stdint.h>
#include "xcore_compat.h"

void dsp_hub_register(chanend_t to_eq_l, chanend_t to_eq_r, chanend_t from_st);
void dsp_eq_task(chanend_t c_in, chanend_t c_out, unsigned ch);
void dsp_stereo_task(chanend_t c_l, chanend_t c_r, chanend_t c_out);
void dsp_analysis_task(void);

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
    int         loud;       /* the two slewed loudness shelves are in the chain */
    int         mono;
    int         xfeed;      /* 0 off, 1 bs2b, 2 head model */
    int         comp;       /* commute compressor */
    int         agc;        /* slow average limiter */
    int         lim;        /* peak limiter */
    int         gen;        /* GEN_* */
} dsp_cfg_t;

typedef struct {
    unsigned    ticks[3];           /* worst 100 MHz ticks per frame since the last read: EQ L, EQ R, stereo */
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
} dsp_stats_t;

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
#endif

/* ---- status, callable from C and XC */
unsigned dsp_fs(void);                      /* current sample rate (0 before the first stream) */
unsigned dsp_read_bands(int b[DSP_N_OCTAVES]);  /* display bands, 0.01 dBFS; returns the frame count */
unsigned dsp_silent_frames(void);           /* consecutive all-zero frames, saturates */
int      dsp_dop_active(void);              /* DoP markers seen on both channels */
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

#endif
