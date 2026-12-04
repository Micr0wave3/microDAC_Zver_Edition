// MagSafe hi-fi DAC, firmware 3.4: what the DAC controller decides (dac_logic.c), kept apart from
// the I2C register work in audiohw.xc so it can be tested on a PC. Callable from C and XC; every
// function runs in the DAC controller task on tile 1.
#ifndef DAC_LOGIC_H_
#define DAC_LOGIC_H_

#include "board.h"
#include "profile.h"

/* change mask returned by the input functions: what audiohw.xc has to do next */
#define CH_VOL                  (1u << 0)   /* rewrite the volume / mute registers */
#define CH_FILTER               (1u << 1)   /* PCM filter option register */
#define CH_PATH                 (1u << 2)   /* swap / invert register */
#define CH_PROFILE              (1u << 3)   /* tell tile 0 (EV_PROFILE), so it is saved */
#define CH_DSP                  (1u << 4)   /* the DSP configuration changed */
#define CH_GAIN                 (1u << 5)   /* the full-scale output range changed */
#define CH_MIC                  (1u << 6)   /* the headset ADC's mic gain (dl_mic_gain_override) */

/* register values from dl_dac_regs() */
#define DL_VOL_A                (0)         /* PCM volume, left */
#define DL_VOL_B                (1)         /* PCM volume, right */
#define DL_DSD_A                (2)
#define DL_DSD_B                (3)
#define DL_MUTE                 (4)         /* 1 = mute */
#define DL_FILT                 (5)         /* PCM_FILT_OPT */
#define DL_PATH2                (6)         /* PCM_PATH_CTL_2 */
#define DL_NREGS                (7)

/* runtime options from dl_option() */
#define OPT_IDLE_S              (0)
#define OPT_PAUSE_UNPLUG        (1)
#define OPT_AUTO_GAIN           (2)

void     dl_init(void);

/* inputs */
void     dl_set_fs(unsigned fs);
unsigned dl_host_volume(unsigned l_half, unsigned r_half, unsigned mute);
unsigned dl_load_result(int ohm);                       /* plug-in measurement, -1 = failed */
unsigned dl_unplugged(void);
unsigned dl_cmd(unsigned cmd, unsigned fb[2]);          /* fb[0] = FB_* (0 none), fb[1] = n */
unsigned dl_set_param(unsigned key, int value, unsigned fb[2]);
unsigned dl_set_band(unsigned idx, unsigned type, unsigned freq_hz, int gain_ddb, unsigned q_milli);
unsigned dl_load_profile(const unsigned w[PROFILE_WORDS]);
void     dl_get_profile(unsigned w[PROFILE_WORDS]);
unsigned dl_set_pers(const unsigned w[PERS_WORDS]);              /* personal EQ from tile 0 */
void     dl_set_headset(int mic_line);                          /* a plug with a mic line is in */

/* every TICK_MS from audiohw.xc: keeps the DSP, the loudness shelves, the safety limits and the
 * listening dose up to date. Returns a change mask; fb as dl_cmd() */
unsigned dl_tick(unsigned ms, int playing, unsigned fb[2]);

/* outputs */
unsigned dl_range_code(void);                           /* 0 = 1 V, 1 = 1.41 V, 2 = 1.73 V */
void     dl_dac_regs(unsigned r[DL_NREGS]);
unsigned dl_status_flags(void);                         /* ST_* bits it knows about */
void     dl_telemetry(unsigned t[T_WORDS]);
int      dl_take_dose_event(unsigned d[2]);             /* 1 when EV_DOSE is due: d0 mPa2s, d1 s */
int      dl_option(unsigned opt);
int      dl_take_eq_curve(unsigned d[3]);                       /* 1 when EV_EQ_CURVE is due */
int      dl_mic_gain_override(void);                            /* dB while measuring, else -1 */
int      dl_generator_on(void);                                 /* keeps the amplifier awake */
unsigned dl_block(unsigned id, unsigned d[], unsigned n);      /* BLK_*: words written */

/* firmware 3.4: the IR from tile 0 for the convolution engine (conv.h). dl_conv_load() returns the
 * taps per path to send (0: nothing now; it asks again with EV_CONV_RELOAD once there's a rate). */
unsigned dl_conv_load(unsigned kind, unsigned paths, unsigned taps, unsigned fs_ir, int gain_cdb);
void     dl_conv_data(unsigned w[], unsigned n);
void     dl_conv_done(void);
void     dl_conv_off(void);
int      dl_take_conv_reload(void);                     /* 1 when EV_CONV_RELOAD is due */

#endif
