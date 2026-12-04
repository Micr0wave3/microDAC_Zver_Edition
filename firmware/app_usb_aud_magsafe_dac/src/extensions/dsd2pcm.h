// MagSafe hi-fi DAC, firmware 3.5: DSD-to-PCM conversion (dsd2pcm.c). C only.
//
// DSD arrives as DoP: each 24-bit sample (MSB-aligned in its 32-bit slot) is a marker byte
// (0x05 / 0xFA, alternating) and 16 DSD bits of one channel, the oldest bit first. dsd2pcm_word()
// takes one such word and gives one PCM sample (Q31) at the stream rate: DSD64 (DoP at 176.4 kHz)
// becomes 176.4 kHz PCM, DSD128 (352.8 kHz) becomes 352.8 kHz PCM, so the I2S clock and the DAC
// stay as they are and the whole PCM chain (EQ, personal EQ, limiters, dose meter, display)
// works on DSD too.
//
// The filter (dsd_fir.h, tools/gen_dsd_fir.py) is a 160-tap linear-phase low-pass at the DSD bit
// rate, decimating by 16: flat to 20 kHz within 0.002 dB at DSD64, 117 dB down from 156.4 kHz,
// 100 % modulation = 0 dBFS. It runs as byte lookups: 20 tables of 256 sums (10 stored, the
// other 10 are the same ones read with the byte's bits reversed), about 10 KB.
//
// A word without a DoP marker counts as DSD silence (0x69), so a stream that stops being DoP
// fades to silence instead of turning PCM bits into noise. Delay: 80 bits = 5 frames.
#ifndef DSD2PCM_H_
#define DSD2PCM_H_

#include <stdint.h>

#define DSD2PCM_HIST            (32)        /* bytes of history kept (>= the filter's 20) */
#define DSD2PCM_SILENCE         (0x69)      /* the DSD idle pattern: 4 ones, 4 zeros */

typedef struct {
    uint8_t  h[2 * DSD2PCM_HIST];           /* the history twice, so a window never wraps */
    unsigned p;                             /* the newest byte */
} dsd2pcm_t;

void     dsd2pcm_init(void);                /* build the tables (any thread, harmless to repeat) */
void     dsd2pcm_reset(dsd2pcm_t *d);       /* history = DSD silence */
int      dsd2pcm_is_dop(uint32_t w);        /* the word carries a DoP marker */
int32_t  dsd2pcm_word(dsd2pcm_t *d, uint32_t w);

#endif
