// MagSafe hi-fi DAC, firmware 3.4: is the listener talking? (aware.c) Run by the left EQ core on
// the high-passed headset mic. C only.
//
// Speech-band (300 Hz - 3 kHz) energy of the mic against three things: the mic's own noise floor
// (minimum over 1.5 s), a fixed floor (-50 dBFS), and the music leaking from the earpieces into the
// mic, which it learns while you're quiet as the ratio of mic to music energy in the same band
// (quick to come down, slow to go up, so loud passages set it). Speech has to hold for 120 ms to
// count, and the voice stays on for 1.2 s after it stops, so the music doesn't pump between words.
#ifndef AWARE_H_
#define AWARE_H_

#define AW_BLOCKS               (6)

typedef struct {
    float    fs;
    float    c1[5], c2[5], s1[2], s2[2];    /* band-pass: high-pass 300 Hz, low-pass 3 kHz */
    float    e, a_e;                        /* 10 ms energy */
    float    nf, blk_min, mins[AW_BLOCKS];
    unsigned blk_n, blk_len, blk_i;
    float    coup;                          /* music -> mic energy ratio */
    unsigned k, run, hold, run_n, hold_n;
    int      voice;
} aware_t;

void aware_init(aware_t *a, float fs);
/* one mic sample (full scale 1) and the music's speech-band energy now; returns the voice flag */
int  aware_push(aware_t *a, float mic, float music_e);
/* the music side: band-pass state for the stereo core's output (call per frame with L + R) */
typedef struct {
    float    c1[5], c2[5], s1[2], s2[2];
    float    e, a_e;
} aware_music_t;
void  aware_music_init(aware_music_t *m, float fs);
float aware_music_push(aware_music_t *m, float x);     /* returns the energy envelope */

#endif
