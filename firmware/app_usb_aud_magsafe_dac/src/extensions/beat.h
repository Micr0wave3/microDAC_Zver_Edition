// MagSafe hi-fi DAC, firmware 3.4: a beat tracker for the rhythm game (beat.c), run by the
// analyser core on the music it already reads. C only.
//
// Onsets: the rise in log energy of the kick (below 150 Hz) and of the top (above 3 kHz), every
// hop of about 10.7 ms. Tempo: the autocorrelation of the last 5.4 s of onsets over 62-188 BPM,
// weighted towards 120 BPM, refined between lags. Phase: a four-beat comb over the onsets; the
// beats themselves come from a predictor that the comb pulls into step (so one loud fill doesn't
// throw it). Confidence: the autocorrelation peak against the onset energy.
#ifndef BEAT_H_
#define BEAT_H_

#include <stdint.h>

#define BEAT_HIST               (512)       /* onset history, hops */
#define BEAT_LAG_MIN            (30)
#define BEAT_LAG_MAX            (92)

typedef struct {
    float    fs, hop_s;
    unsigned hop, hn;                       /* samples per hop, into this hop */
    float    lp[2][2], lpc[5];              /* kick: two-pole low-pass */
    float    hp[2][2], hpc[5];              /* top: two-pole high-pass */
    float    el, eh, ll, lh;                /* hop energies, previous log energies */
    float    on[BEAT_HIST];
    unsigned w;                             /* hops pushed */
    unsigned upd;
    float    period;                        /* hops; 0 = no tempo yet */
    float    next;                          /* predicted next beat, in hops (fractional) */
    unsigned conf;                          /* % */
    uint32_t n;                             /* samples pushed */
} beat_t;

void     beat_init(beat_t *b, float fs);
int      beat_push(beat_t *b, float x);     /* 1 when this sample is a beat */
unsigned beat_period_ms(const beat_t *b);   /* 0 = no tempo */
unsigned beat_conf(const beat_t *b);        /* 0-100 */

#endif
