// MagSafe hi-fi DAC, firmware 3.4: the convolution engine (conv.c), on its own thread on tile 1.
//
// Uniform partitioned overlap-save convolution: 256-sample partitions, 512-point FFTs
// (lib_xcore_math's float FFT and complex multiply-accumulate, on the vector unit), one
// frequency-domain delay line per input channel. Three kinds of impulse response:
//
//   CONV_KIND_EQ2       left -> left, right -> right: a headphone correction (from AutoEQ data,
//                       designed on the phone or the computer)
//   CONV_KIND_ROOM_SYM  a symmetric pair of speakers: ipsilateral (left speaker -> left ear, = right
//                       -> right) and contralateral (left speaker -> right ear, = right -> left)
//   CONV_KIND_ROOM4     any pair of speakers: LL, LR, RL, RR (first letter the speaker)
//
// The partitions share one arena (CONV_ARENA_KB, 96 KB by default): 2 KB per partition, with
// the delay lines taking two partitions' worth per partition of IR. So an EQ2 or symmetric IR
// gets 12 partitions (3072 taps: 64 ms at 48 kHz), a four-path one 8 (2048 taps: 43 ms). Rooms
// get a late reverb tail beyond that from a small feedback delay network matched to the IR's
// decay (estimated from the convolved part). Runs up to CONV_MAX_FS (96 kHz); the IR is
// resampled to the stream rate when it's built, so one upload serves every rate.
//
// Latency: CONV_LAT samples (three partitions, 16 ms at 48 kHz). The stereo core writes each frame
// into a ring and reads the result CONV_LAT frames later; if a block isn't ready in time it plays
// the dry signal for it and counts a late block (CONV_ST_OVERLOAD after too many).
//
// Loading (dac_ctrl, from the IR tile 0 streams out of flash): conv_load_begin() says what is
// coming and returns how many taps per path to send; conv_load_data() takes them (16-bit,
// tap-major: tap 0 of every path, then tap 1 ...); conv_load_end() has the conv thread build it.
// The build resamples the IR to the stream rate (windowed sinc), fades its last eighth (a
// sixteenth for EQ2), and scales it so the loudest frequency sits 1 dB under full scale, judged on
// a 94 Hz grid (at 48 kHz) with the two inputs of a room in phase or out of phase.
// conv_norm_cdb() is the resulting level against the IR's own: for EQ2 against the level the
// header gives (gain_cdb: the 16-bit taps are taps / 32768 * 10^(gain_cdb / 2000)), for rooms the
// average power gain from 200 Hz to 4 kHz. The DAC gives back its negative, like the EQ's pre-gain.
//
// A rate change: conv_rate() says whether tile 0 needs to send the IR again (the staging memory
// becomes the delay lines once it's built, so the original taps aren't kept here).
#ifndef CONV_H_
#define CONV_H_

#define CONV_B                  (256)
#define CONV_N                  (512)
#define CONV_BINS               (256)       /* complex bins per partition; bin 0 packs DC and Nyquist */
#ifndef CONV_ARENA_KB
#define CONV_ARENA_KB           (96)
#endif
#define CONV_SLOTS              ((CONV_ARENA_KB * 1024) / (CONV_BINS * 8))
#define CONV_RING               (4 * CONV_B)
#define CONV_LAT                (3 * CONV_B)
#define CONV_MAX_TAPS           ((CONV_SLOTS / 4) * CONV_B)     /* per path, EQ2 / symmetric */

#define CONV_KIND_NONE          (0)
#define CONV_KIND_EQ2           (1)
#define CONV_KIND_ROOM_SYM      (2)
#define CONV_KIND_ROOM4         (3)

#define CONV_ST_OFF             (0)         /* no IR */
#define CONV_ST_LOADING         (1)         /* taking data from tile 0 */
#define CONV_ST_BUILDING        (2)
#define CONV_ST_READY           (3)         /* built for the current rate */
#define CONV_ST_OVERLOAD        (4)         /* blocks came late too often: off until the next load */
#define CONV_ST_RATE            (5)         /* loaded, but the stream rate is above CONV_MAX_FS */
#define CONV_ST_STALE           (6)         /* built for another rate: tile 0 sends it again */

/* ---- controller (dac_ctrl), C and XC */
unsigned conv_load_begin(unsigned kind, unsigned paths, unsigned taps_ir, unsigned fs_ir, unsigned fs,
                         int gain_cdb);
void     conv_load_data(unsigned w[], unsigned n);  /* n words, two 16-bit taps each (low half first) */
void     conv_load_end(void);
void     conv_unload(void);
int      conv_state(void);
int      conv_kind(void);
int      conv_ready_for(unsigned fs);       /* built for this rate and running */
int      conv_rate(unsigned fs);            /* the stream rate now: 1 = send the IR again */
int      conv_norm_cdb(void);               /* level the IR was scaled by, 0.01 dB */
unsigned conv_status_word(void);            /* T_CONV */
unsigned conv_info_word(void);              /* T_CONV_INFO */
unsigned conv_caps(unsigned kind);          /* taps per path this kind gets */
unsigned conv_built_fs(void);
void     dsp_conv_task(void);               /* the thread (never returns) */

#ifndef __XC__
#include <stdint.h>
/* ---- stereo core */
void     conv_restart(void);                /* at a bank switch into a bank with the engine */
void     conv_frame(int32_t *l, int32_t *r);    /* Q27 in, Q27 out (CONV_LAT frames later) */
/* ---- one pass of the thread's work (the host tests call this instead of the thread) */
int      conv_poll(void);
#endif

#endif
