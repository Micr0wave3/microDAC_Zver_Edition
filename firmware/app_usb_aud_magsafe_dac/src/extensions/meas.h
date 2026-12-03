// MagSafe hi-fi DAC, firmware 3.2: self-measurement through a loopback plug (meas.c).
//
// A 4-pole plug that feeds the headphone output back into the headset mic input:
//   tip (L) -- 10 uF -- 10k --+-- sleeve (mic)      CTIA: tip L, ring 1 R, ring 2 ground,
//   ring 1 (R) -- 10 uF -- 10k --+                          sleeve mic
//   sleeve -- 4.7k -- ring 2 (ground)   (looks like a headset mic to the jack detection, 1.9 V)
// About -20 dB into the mic input. The board plays stepped sines from its generator (left, then
// right), records them through the headset ADC, and fits each one: frequency response (31 points,
// 20 Hz - 20 kHz, relative to 1 kHz), THD+N at every point, the noise floor and the channel
// balance. The mic gain is ranged for -12 dBFS at the ADC first. Everything the DSP would add is
// off while it runs (EQ, crossfeed, limiter, balance, swap), and the DAC runs at the stream rate.
//
// What it measures is DAC + headphone amplifier + mic input together. The mic input's coupling
// capacitor (C80 with the ADC's 10k: about 14 Hz) takes about 2 dB off at 20 Hz, and the ADC's
// own noise (about -100 dBFS) and distortion set the floor: a THD+N near -90 dB means the analogue
// path is as good as this method can see. Use a 44.1 or 48 kHz stream: THD+N counts everything up
// to half the sample rate.
#ifndef MEAS_H_
#define MEAS_H_

#define MEAS_NF                 (31)        /* frequency points */

/* states (T_MEAS bits 0-7, block word 0) */
#define MS_IDLE                 (0)
#define MS_PREP                 (1)         /* waiting for the DAC at the stream rate and the generator */
#define MS_RANGE                (2)         /* setting the mic gain */
#define MS_LEFT                 (3)
#define MS_RIGHT                (4)
#define MS_NOISE                (5)
#define MS_DONE                 (6)
#define MS_FAILED               (7)

/* errors (block word 0 bits 8-15) */
#define ME_NONE                 (0)
#define ME_NO_PLUG              (1)         /* no 4-pole plug with a mic line in the jack */
#define ME_NO_SIGNAL            (2)         /* nothing comes back, even at the highest mic gain */
#define ME_TOO_HOT              (3)         /* clipping the ADC at the lowest gain and level */
#define ME_ABORTED              (4)
#define ME_NO_STREAM            (5)         /* no sample rate (the audio interface is not running) */
#define ME_TIMEOUT              (6)

/* meas_start() options */
#define MO_FORCE                (1u << 0)   /* run even when the jack logic sees no mic line */

/* block BLK_MEAS (words):
 *   0  state | error << 8 | sequence << 16          4  THD+N at 1 kHz, 0.01 dB: L | R << 16
 *   1  sample rate                                  5  noise floor, 0.01 dBFS at the ADC (int16)
 *   2  mic gain dB | generator dBFS (int8) << 8     6  balance R - L at 1 kHz, 0.01 dB (int16)
 *      | points << 16 | progress % << 24            7  reserved
 *   3  1 kHz level at the ADC, 0.01 dBFS: L | R << 16
 *   8 - 23   response L, 0.01 dB re 1 kHz, int16 pairs (point 0 in the low half); 0x8000 = none
 *   24 - 39  response R
 *   40 - 55  THD+N L, 0.01 dB (int16 pairs)
 *   56 - 71  THD+N R */
#define MEAS_BLOCK_WORDS        (72)

#ifndef __XC__
typedef struct {
    int      gen_on;
    float    freq;
    float    level_dbfs;
    unsigned ch;                            /* 1 left, 2 right */
    int      mic_gain_db;                   /* -1 = the user's setting */
    int      finished;                      /* 1 on the tick it ends (done or failed) */
} meas_out_t;

extern const unsigned short meas_freq[MEAS_NF];

void     meas_init(void);
void     meas_start(unsigned opts);
void     meas_abort(void);
int      meas_active(void);
/* every controller tick; ready = the DAC runs at the stream rate with the generator bank in */
void     meas_tick(unsigned ms, unsigned fs, int mic_line, int ready, meas_out_t *o);
unsigned meas_status_word(void);           /* T_MEAS */
unsigned meas_block(unsigned d[], unsigned n);
#endif

#endif
