// MagSafe hi-fi DAC, firmware 3.5 (rev 3.2 board: IS31FL3737B display driver; firmware 3.0 is
// the one for rev 2.5-3.1 boards with the IS31FL3733B; 2.x boards have no headset ADC and simply
// report none): build options, I2C addresses and the codes
// shared by the tile-0 board controller and the tile-1 DAC controller. Usable from C and XC.
#ifndef BOARD_H_
#define BOARD_H_

#define FW_VERSION_MAJOR        (3)
#define FW_VERSION_MINOR        (5)
#define FW_VERSION_PATCH        (0)
#define FW_VERSION_WORD         ((FW_VERSION_MAJOR << 16) | (FW_VERSION_MINOR << 8) | FW_VERSION_PATCH)

/* ---------------------------------------------------------------- build options
 * Every one of these can be overridden on the compiler command line (-DNAME=value).
 * The defaults below are what a fresh board (or a new pair of headphones) starts with; once
 * something is changed it is remembered per headphone in the flash (settings_store.c). */
#ifndef EQ_DEFAULT_PRESET
#define EQ_DEFAULT_PRESET       (0)         /* 0 = flat; presets in dsp_design.c */
#endif
#ifndef XFEED_DEFAULT
#define XFEED_DEFAULT           (0)         /* 0 off, 1 bs2b, 2 head model, 3 speakers in a room */
#endif
#ifndef LOUDNESS_DEFAULT
#define LOUDNESS_DEFAULT        (0)         /* volume-dependent bass / treble compensation */
#endif
#ifndef TRIM_DEFAULT_HALF_DB
#define TRIM_DEFAULT_HALF_DB    (0)         /* DAC attenuation, 0.5 dB units */
#endif
#ifndef TRIM_MAX_HALF_DB
#define TRIM_MAX_HALF_DB        (80)        /* deepest trim: -40 dB */
#endif
#ifndef TRIM_STEP_HALF_DB
#define TRIM_STEP_HALF_DB       (2)         /* one PLAY + VOL press = 1 dB */
#endif
#ifndef DAC_FILTER_DEFAULT
#define DAC_FILTER_DEFAULT      (2)         /* CS43131 interpolation filter, see dac_logic.c:
                                               0 fast linear, 1 slow linear, 2 fast minimum phase
                                               (the Cirrus reset default, as in firmware 2.4),
                                               3 slow minimum phase, 4 non-oversampling */
#endif
#ifndef DAC_HPF_ENABLE
#define DAC_HPF_ENABLE          (1)         /* CS43131 digital DC-blocking high-pass */
#endif
#ifndef DSP_MAX_FS
#define DSP_MAX_FS              (384000)    /* DSP runs up to this rate, bit-exact above. The load
                                               meter switches it off at any rate it can't keep up with */
#endif
#ifndef DSP_LOAD_LIMIT_PCT
#define DSP_LOAD_LIMIT_PCT      (85)        /* a DSP core busier than this per frame = overload */
#endif
#ifndef IDLE_TIMEOUT_S
#define IDLE_TIMEOUT_S          (60)        /* headphone amp off after this long of digital silence */
#endif
#ifndef HP_DETECT_INVERT
#define HP_DETECT_INVERT        (1)         /* J2's tip switch opens with a plug and R41 pulls high.
                                               If plug / unplug read backwards on a built board, set 0. */
#endif
#ifndef PAUSE_ON_UNPLUG
#define PAUSE_ON_UNPLUG         (1)         /* send Play/Pause when the plug is pulled during playback */
#endif
#ifndef AUTO_GAIN
#define AUTO_GAIN               (1)         /* pick the DAC full-scale from the measured load */
#endif
#ifndef VOLUME_IN_DAC
#define VOLUME_IN_DAC           (1)         /* phone volume applied by the CS43131 (xua_conf.h sets
                                               XUA_OUT_VOLUME_IN_MIXER to match) */
#endif

/* Hearing safety (dac_logic.c). Levels are estimates: SPL = sensitivity + output voltage. */
#ifndef SAFETY_LIMITER_DEFAULT
#define SAFETY_LIMITER_DEFAULT  (1)         /* peak limiter on */
#endif
#ifndef SAFETY_PEAK_DB_SPL
#define SAFETY_PEAK_DB_SPL      (110)       /* loudest peak let through, as the SPL of a sine */
#endif
#ifndef SAFETY_AGC_DEFAULT
#define SAFETY_AGC_DEFAULT      (0)         /* slow average-level limiter off */
#endif
#ifndef SAFETY_AVG_DB_SPL
#define SAFETY_AVG_DB_SPL       (85)        /* average level the slow limiter holds to */
#endif
#ifndef SENS_IEM_DBV
#define SENS_IEM_DBV            (115)       /* assumed sensitivity, dB SPL per Vrms, when none is set:   */
#endif                                      /*   loads up to 50 ohm (IEMs)                               */
#ifndef SENS_MID_DBV
#define SENS_MID_DBV            (105)       /*   51-120 ohm                                              */
#endif
#ifndef SENS_HIGH_DBV
#define SENS_HIGH_DBV           (100)       /*   above 120 ohm, or unknown                               */
#endif
#ifndef DOSE_WEEKLY_PA2S
#define DOSE_WEEKLY_PA2S        (5760.0f)   /* WHO safe listening: 80 dB(A) for 40 h a week = 1.6 Pa2h */
#endif

#ifndef BINAURAL_MAX_FS
#define BINAURAL_MAX_FS         (96000)     /* speakers-in-a-room crossfeed up to this rate; above it the
                                               head model alone (its delay lines are sized for 96 kHz) */
#endif
/* Firmware 3.4 */
#ifndef CONV_MAX_FS
#define CONV_MAX_FS             (96000)     /* convolution engine (conv.c) up to this rate, off above */
#endif
#ifndef CHAR_MAX_FS
#define CHAR_MAX_FS             (192000)    /* tape / tube / vinyl (dsp_char.c) up to this rate */
#endif
#ifndef NS_ENABLE
#define NS_ENABLE               (1)         /* 0: built without the noise suppressor (tile 0 gets a thread */
#endif                                      /*    and about 130 KB back; calls keep the gate)            */
#ifndef NS_DEFAULT
#define NS_DEFAULT              (1)         /* neural noise suppression (RNNoise, ns.c) on calls */
#endif
#ifndef AWARE_DEFAULT
#define AWARE_DEFAULT           (0)         /* conversation awareness: 0 off, 1 duck, 2 duck + talk-through */
#endif
#ifndef DUCK_DB_DEFAULT
#define DUCK_DB_DEFAULT         (15)        /* how far the music goes down while you talk */
#endif
#ifndef SFX_DB_DEFAULT
#define SFX_DB_DEFAULT          (-24)       /* game sounds, dBFS */
#endif
#ifndef TALK_DB_DEFAULT
#define TALK_DB_DEFAULT         (0)         /* talk-through: the room at its own level */
#endif
#ifndef SIDETONE_DEFAULT
#define SIDETONE_DEFAULT        (-24)       /* your voice in the headphones on calls, dB (0 = off) */
#endif
#define CHAR_DRIVE_DEFAULT      (40)
#define CHAR_NOISE_DEFAULT      (30)
#define CHAR_WOW_DEFAULT        (30)
#ifndef UPSAMPLE_DEFAULT
#define UPSAMPLE_DEFAULT        (0)         /* send the DAC 352.8 / 384 kHz (dsp_ups.c); off = native rate */
#endif
#ifndef DSD_PCM_DEFAULT
#define DSD_PCM_DEFAULT         (1)         /* firmware 3.5: DSD (DoP) converted to PCM (dsd2pcm.c), so the EQ,
                                               the limiters and the dose meter work on it; 0 = the DAC
                                               decodes DSD itself, bit-perfect, no DSP */
#endif
#ifndef DSD_PCM_MAX_FS
#define DSD_PCM_MAX_FS          (352800)    /* convert DoP up to this stream rate (176400: DSD64 only,
                                               DSD128 then plays native) */
#endif
#define DSD_FLUSH_FRAMES        (16)        /* silent frames while the converter's filter fills */
#ifndef MIC_HPF_DEFAULT
#define MIC_HPF_DEFAULT         (1)         /* headset mic clean-up (dsp.c): 100 Hz high-pass */
#endif
#ifndef MIC_GATE_DEFAULT
#define MIC_GATE_DEFAULT        (1)         /*   gentle noise gate (expander, -15 dB at most) */
#endif
#ifndef MIC_AGC_DEFAULT
#define MIC_AGC_DEFAULT         (1)         /*   automatic level, -20 dBFS speech, +15 dB at most */
#endif

/* Experimental (dev unit) */
#ifndef DEVCON_ENABLE
#define DEVCON_ENABLE           (1)         /* USB vendor-request console (devcon.c, tools/magsafe_ctl.py) */
#endif
#ifndef XSCOPE_PROBES
#define XSCOPE_PROBES           (0)         /* live xSCOPE probes over the XTAG (config.xscope) */
#endif
#ifndef LOOPBACK_IN
#define LOOPBACK_IN             (0)         /* 2-channel USB input carrying what the DAC plays, in
                                               place of the headset mic (measurements) */
#endif
/* Rev 3.0 headset mic (TLV320ADC3120, U17) and remote keys (headset.c) */
#ifndef MIC_IN
#if LOOPBACK_IN
#define MIC_IN                  (0)
#else
#define MIC_IN                  (1)         /* 1-channel USB input: the headset's mic, for calls */
#endif
#endif
#if MIC_IN && LOOPBACK_IN
#error "MIC_IN and LOOPBACK_IN both use the USB input: pick one"
#endif
#ifndef MIC_GAIN_DEFAULT_DB
#define MIC_GAIN_DEFAULT_DB     (24)        /* ADC channel 2 analogue gain, 0-42 dB: a -42 dBV/Pa
                                               headset mic speaking at 94 dB SPL lands near -24 dBFS */
#endif
#ifndef REMOTE_DEFAULT
#define REMOTE_DEFAULT          (1)         /* headset remote keys to the phone */
#endif

/* ---------------------------------------------------------------- I2C (1.8 V bus, tile 0 master) */
#define I2C_ADDR_CS43131        (0x30)
#define I2C_ADDR_TCA6408A       (0x20)      /* ADDR pin to GND */
#define I2C_ADDR_TPS25751       (0x22)      /* ADCIN2 = GND, ADCIN1 = 82k/10k divider */
#define I2C_ADDR_PD_BURST       (0x35)      /* any free address: target of the patch burst write */
#define I2C_ADDR_IS31FL3737     (0x50)      /* rev 3.2 spectrum display driver: ADDR = GND */
#define I2C_ADDR_ADC_FIRST      (0x4C)      /* rev 3.0 TLV320ADC3120: the address follows its ADDR pin, */
#define I2C_ADDR_ADC_LAST       (0x4F)      /* so the first of these four that answers is taken */

/* ---------------------------------------------------------------- tile 0 -> tile 1: commands */
#define CMD_TRIM_UP             (1)         /* less attenuation */
#define CMD_TRIM_DOWN           (2)
#define CMD_EQ_NEXT             (3)
#define CMD_EQ_PREV             (4)
#define CMD_XFEED_CYCLE         (5)         /* off -> bs2b -> head model -> off */
#define CMD_LOUD_TOGGLE         (6)
#define CMD_COMP_TOGGLE         (7)         /* "commute" compressor */
#define CMD_DOSE_RESET          (8)
#define CMD_DISP_TOGGLE         (9)         /* NEXT + PREV held 5 s: handled on tile 0 (display.c) */
#define CMD_DISP_MODE           (10)        /* NEXT + PREV held 0.5-5 s: next display mode (tile 0) */
#define CMD_MEAS_START          (11)        /* self-measurement through a loopback plug (meas.c) */
#define CMD_MEAS_ABORT          (12)
#define CMD_MEAS_FORCE          (13)        /* the same, even when the jack logic sees no mic line */
#define CMD_GAME                (14)        /* VOL+ and VOL- held 2 s: game menu / leave (tile 0) */

/* ---------------------------------------------------------------- parameters (set_param keys)
 * Profile parameters are remembered per headphone; the rest are runtime or global. */
#define P_TRIM                  (1)         /* 0.5 dB attenuation */
#define P_EQ                    (2)         /* preset, DSP_EQ_CUSTOM = custom bands */
#define P_XFEED                 (3)         /* 0 off, 1 bs2b, 2 head model, 3 speakers in a room */
#define P_LOUD                  (4)
#define P_BALANCE               (5)         /* 0.5 dB, + = right louder (left attenuated) */
#define P_MONO                  (6)
#define P_SWAP                  (7)         /* left / right swap in the DAC */
#define P_INV_L                 (8)         /* polarity invert in the DAC */
#define P_INV_R                 (9)
#define P_FILTER                (10)        /* DAC filter mode 0-4 */
#define P_SENS                  (11)        /* dB SPL per Vrms, 0 = assume from the load */
#define P_LIMIT                 (12)        /* peak limiter on / off */
#define P_LIMIT_DB              (13)        /* dB SPL */
#define P_AGC                   (14)        /* slow average limiter on / off */
#define P_AGC_DB                (15)        /* dB SPL */
#define P_COMP                  (16)        /* commute compressor on / off */
#define P_PROFILE_LAST          (16)
#define P_CUSTOM_PREAMP         (32)        /* 0.1 dB, <= 0 (global) */
#define P_CUSTOM_COUNT          (33)        /* bands in use, 0-10 (global) */
#define P_GEN_MODE              (40)        /* test generator: GEN_* (runtime) */
#define P_GEN_FREQ              (41)        /* Hz */
#define P_GEN_LEVEL             (42)        /* dBFS, <= 0 */
#define P_GEN_CH                (43)        /* bit 0 left, bit 1 right */
#define P_SPECTRUM              (44)        /* octave-band analyser on / off */
#define P_DOSE_BASE             (45)        /* restore the dose (mPa2s) from flash, tile 0 only */
#define P_PLAY_BASE             (46)        /* restore the listening time (s) */
#define P_IDLE_S                (47)        /* idle timeout */
#define P_PAUSE_UNPLUG          (48)
#define P_AUTO_GAIN             (49)
#define P_HPF                   (50)
#define P_DSP_OFF               (51)        /* force bit-exact */
#define P_DISPLAY               (52)        /* rev 2.5 spectrum display on / off (global, kept in flash) */
#define P_DISP_BRIGHT           (53)        /* 1-8 */
#define P_DISP_PEAK             (54)        /* peak dots on / off */
#define P_DISP_TOP              (55)        /* band level (dBFS) that lights the red LED, -30 ... 0 */
#define P_DISP_STEP             (56)        /* dB per LED, 2 ... 10 */
#define P_MIC_GAIN              (57)        /* rev 3.0 headset mic gain, dB 0-42 (global, kept in flash) */
#define P_MIC                   (58)        /* headset mic to USB on / off (global, kept in flash) */
#define P_REMOTE                (59)        /* headset remote keys on / off (global, kept in flash) */
/* firmware 3.2 (global, kept in flash unless marked) */
#define P_UPSAMPLE              (60)        /* DAC at 352.8 / 384 kHz on / off */
#define P_MIC_HPF               (61)        /* headset mic clean-up: high-pass */
#define P_MIC_GATE              (62)        /*   noise gate */
#define P_MIC_AGC               (63)        /*   automatic level */
#define P_DISP_MODE             (64)        /* DM_* (tile 0) */
#define P_DISP_IDLE             (65)        /* Game of Life on the display when nothing plays (tile 0) */
#define P_DISP_OVERLAY          (66)        /* OV_* bits: what flashes up over the mode (tile 0) */
#define P_PERS                  (67)        /* personal (hearing-test) EQ on / off; the curve: DC_SET_PERS */
#define P_GEN_TRIGGER           (68)        /* restart the GEN_BURST tone burst (runtime) */
#define P_MIC_TARGET            (69)        /* mic automatic level target, dBFS -30 ... -10 */
/* firmware 3.4 */
#define P_CHAR                  (70)        /* CHAR_*: tape / tube / vinyl character */
#define P_CHAR_DRIVE            (71)        /*   0-100: saturation */
#define P_CHAR_NOISE            (72)        /*   0-100: hiss, surface noise and crackle */
#define P_CHAR_WOW              (73)        /*   0-100: wow and flutter */
#define P_CONV                  (74)        /* convolution: IR slot 0-3, -1 = off (tile 0 keeps it) */
#define P_NS                    (75)        /* neural noise suppression on calls (tile 0) */
#define P_AWARE                 (76)        /* 0 off, 1 lower the music when you talk, 2 also hear the room */
#define P_DUCK_DB               (77)        /*   6-30 dB */
#define P_TALK_DB               (78)        /*   talk-through level, dB -20 ... +12 */
#define P_SIDETONE              (79)        /* your own voice in the headphones on calls: 0 off, -40 ... -6 dB */
#define P_SFX_DB                (80)        /* game sounds, dBFS -40 ... -6 */
#define P_GAME                  (81)        /* GAME_*: start one (0 = leave), tile 0 */
#define P_DSD_PCM               (82)        /* firmware 3.5: DSD converted to PCM (1) or native (0), kept in flash */
/* internal, tile 0 -> tile 1 */
#define P_NS_ROUTE              (90)        /* send the mic through tile 0's noise suppressor */
#define P_CALL                  (91)        /* an app records the mic (USB input stream on) */
#define P_SFX                   (92)        /* play game sound SFX_* */
#define P_GAME_ON               (93)        /* a game runs: keep the amplifier awake */

/* character modes */
#define CHAR_OFF                (0)
#define CHAR_TAPE               (1)
#define CHAR_TUBE               (2)
#define CHAR_VINYL              (3)

/* games */
#define GAME_NONE               (0)
#define GAME_SNAKE              (1)
#define GAME_TETRIS             (2)
#define GAME_PONG               (3)
#define GAME_RHYTHM             (4)
#define GAME_COUNT              (4)
#define GAME_MENU               (5)         /* the menu (T0_GAME only) */

/* game sounds */
#define SFX_NONE                (0)
#define SFX_TICK                (1)         /* a move */
#define SFX_TURN                (2)         /* a rotation / a turn */
#define SFX_EAT                 (3)
#define SFX_LINE                (4)         /* lines cleared */
#define SFX_DROP                (5)
#define SFX_BOUNCE              (6)
#define SFX_POINT               (7)
#define SFX_PERFECT             (8)
#define SFX_GOOD                (9)
#define SFX_MISS                (10)
#define SFX_OVER                (11)
#define SFX_START               (12)
#define SFX_COUNT               (13)

/* Test generator modes */
#define GEN_OFF                 (0)
#define GEN_SINE                (1)
#define GEN_PINK                (2)
#define GEN_WHITE               (3)
#define GEN_LR_ID               (4)         /* 1 s bursts, left then right */
#define GEN_POLARITY            (5)         /* positive half-wave pulses */
#define GEN_SWEEP               (6)         /* 20 Hz - 20 kHz log sweep, 10 s */
#define GEN_BURST               (7)         /* hearing test: three 200 ms beeps, then quiet until P_GEN_TRIGGER */

/* Display modes (P_DISP_MODE) and overlays (P_DISP_OVERLAY bits) */
#define DM_SPECTRUM             (0)         /* ten octave bands */
#define DM_VU                   (1)         /* left / right VU meter */
#define DM_PEAK                 (2)         /* left / right peak meter with hold */
#define DM_SPECTROGRAM          (3)         /* octave bands scrolling in time */
#define DM_BEAT                 (4)         /* patterns on the beat */
#define DM_LIFE                 (5)         /* Conway's Game of Life */
#define DM_COUNT                (6)
#define OV_VOLUME               (1u << 0)   /* phone volume bar on a change */
#define OV_EQ                   (1u << 1)   /* EQ curve on a preset change */
#define OV_CHARGE               (1u << 2)   /* animation when charging through J4 starts */
#define OV_CLIP                 (1u << 3)   /* red column on a clipped sample */
#define OV_ALL                  (0x0Fu)

/* ---------------------------------------------------------------- tile 1 -> tile 0: events */
#define EV_NONE                 (0)
#define EV_STATUS               (1)         /* d0 = ST_* flags, d1 = fs, d2 = load ohm (-1 none) */
#define EV_PAUSE                (2)         /* plug pulled during playback: send Play/Pause */
#define EV_FEEDBACK             (3)         /* d0 = FB_* code, d1 = count / value */
#define EV_LOAD                 (4)         /* d0 = measured ohm (-1 failed), d1 = range code */
#define EV_PROFILE              (5)         /* d0-d3 = packed profile (profile.h): settings changed */
#define EV_DOSE                 (6)         /* d0 = dose mPa2s, d1 = listening seconds */
#define EV_REMOTE               (7)         /* headset remote: d0 = HID keys held, d1 = keys that went down */
#define EV_EQ_CURVE             (8)         /* d0-d2 = EQ gain at the ten display bands, int8 0.5 dB
                                               (d0 bits 0-7 = 31 Hz ...), on a preset change */

#define EV_CONV_RELOAD          (9)         /* firmware 3.4: tile 1 needs the IR again (new rate) */

#define EV_WORDS                (4)

/* EV_STATUS d0 */
#define ST_PLUGGED              (1u << 0)
#define ST_PLAYING              (1u << 1)   /* non-silent audio in the last 300 ms */
#define ST_HIRES                (1u << 2)   /* sample rate above 48 kHz */
#define ST_DOP                  (1u << 3)   /* DSD over PCM is being played */
#define ST_FAM441               (1u << 4)   /* 44.1 kHz family */
#define ST_AMP_ON               (1u << 5)
#define ST_XFEED                (1u << 6)
#define ST_DSP_BYPASS           (1u << 7)   /* DSP wanted but the rate is too high or it overloaded */
#define ST_LOUD                 (1u << 8)
#define ST_COMP                 (1u << 9)
#define ST_LIMITING             (1u << 10)  /* safety limiter taking off more than 1 dB */
#define ST_DOSE_HIGH            (1u << 11)  /* weekly listening dose used up */
#define ST_OVERLOAD             (1u << 12)
#define ST_GEN                  (1u << 13)  /* test generator running */
#define ST_MUTED                (1u << 14)  /* phone muted or volume at minimum */
#define ST_PROCESSING           (1u << 15)  /* the DSP path is in use (not bit-exact) */
#define ST_DISPLAY              (1u << 16)  /* the analyser runs the fast bands for the display */
#define ST_HEADSET              (1u << 17)  /* 4-pole headset with a mic in the jack */
#define ST_UPSAMPLING           (1u << 18)  /* the DAC runs at 352.8 / 384 kHz from a lower stream rate */
#define ST_SPEAKERS             (1u << 19)  /* speakers-in-a-room crossfeed running */
#define ST_PERS_EQ              (1u << 20)  /* personal EQ in the chain */
#define ST_MEASURING            (1u << 21)  /* self-measurement running */
#define ST_CLIPPED              (1u << 22)  /* a sample hit full scale in the last second */
#define ST_CONV                 (1u << 23)  /* firmware 3.4: convolution engine in the chain */
#define ST_CHAR                 (1u << 24)  /*   tape / tube / vinyl */
#define ST_DUCKED               (1u << 25)  /*   music lowered: you are talking */
#define ST_NS                   (1u << 26)  /*   the mic goes through the noise suppressor */
#define ST_DSD_PCM              (1u << 27)  /* firmware 3.5: DSD is being converted to PCM (ST_DOP is set too) */

/* EV_FEEDBACK codes (shown on the LED) */
#define FB_EQ                   (1)         /* n = preset number (0 = flat) */
#define FB_XFEED                (2)         /* n = mode */
#define FB_TRIM                 (3)         /* n = 0 step, 1 at a limit */
#define FB_LOAD                 (4)         /* n = OUT_FS code chosen (0 = 1 V ... 2 = 1.73 V) */
#define FB_LOUD                 (5)         /* n = 1 on, 0 off */
#define FB_COMP                 (6)
#define FB_DOSE_RESET           (7)
#define FB_OVERLOAD             (8)         /* DSP switched off at this rate */
#define FB_PROFILE              (9)         /* n = 1 known headphone recalled, 0 new */
#define FB_DISPLAY              (10)        /* n = 1 on, 0 off, 2 no display driver answers */
#define FB_MEAS                 (11)        /* n = 1 started, 0 finished, 2 failed */
#define FB_GAME                 (12)        /* n = 1 game menu, 0 left */

/* ---------------------------------------------------------------- telemetry (get_telemetry) */
#define T_FS                    (0)
#define T_STATUS                (1)
#define T_LOAD_OHM              (2)         /* int, -1 = unknown */
#define T_RANGE                 (3)
#define T_HOSTVOL               (4)         /* L | R << 8 (0.5 dB attenuation) | mute << 16 */
#define T_DACVOL                (5)         /* A | B << 8 | DSD << 16 | mute << 24 */
#define T_PROFILE0              (6)         /* packed profile words 0-3 */
#define T_PREGAIN_CDB           (10)        /* digital pre-gain, 0.01 dB (signed) */
#define T_LOUD_CDB              (11)        /* loudness boost now */
#define T_LIMIT_THR_CDB         (12)        /* peak limiter threshold, 0.01 dBFS */
#define T_LIMIT_GR_CDB          (13)        /* gain reduction now */
#define T_AGC_GR_CDB            (14)
#define T_COMP_GR_CDB           (15)
#define T_TICKS_EQ              (16)        /* worst ticks per frame, left | right << 16 (100 MHz) */
#define T_TICKS_ST              (17)        /* stereo stage | analyser busy % << 16 */
#define T_FRAME_TICKS           (18)        /* ticks per frame at this rate */
#define T_OVERLOADS             (19)        /* overload count | reason << 16 */
#define T_PEAK_L_CDB            (20)        /* peak since last read, 0.01 dBFS */
#define T_PEAK_R_CDB            (21)
#define T_CLIPS                 (22)
#define T_BITS                  (23)        /* effective bits | DAC decodes DoP << 8 | DoP converted to PCM << 9
                                               | conversion setting << 10 (firmware 3.5) */
#define T_PPM_C                 (24)        /* oscillator vs XMOS crystal, 0.01 ppm */
#define T_SPL_CDB               (25)        /* A-weighted level now, 0.01 dB SPL (estimate) */
#define T_DOSE_MPA2S            (26)
#define T_DOSE_PERMIL           (27)        /* of the weekly allowance */
#define T_I2C_ERR               (28)
#define T_GEN                   (29)        /* mode | ch << 8 | freq << 16 */
#define T_UPTIME_S              (30)
#define T_PLAY_S                (31)        /* listening time counted into the dose */
#define T_SPECTRUM0             (32)        /* 10 octave bands 31.5 Hz - 16 kHz, 0.01 dBFS */
#define T_LOST_CDB              (42)        /* EQ headroom the DAC could not give back */
#define T_VERSION               (43)
#define T_HEADSET               (44)        /* rev 3.0: state (headset.h HS_*) | calibrated << 4 | mic live << 5
                                               | ADC address << 8 (0 = no ADC) | remote presses << 16 */
#define T_MIC_MV                (45)        /* int: mic contact voltage, mV */
#define T_MIC                   (46)        /* mic gain dB | mic on << 8 | remote on << 9 | mic peak << 16
                                               (0.1 dBFS below full scale, since the last read) */
#define T_UPS                   (47)        /* setting | ratio in use << 4 | held native (1 DoP, 2 measuring,
                                               4 overload) << 8 | missed frames << 16 */
#define T_I2S_FS                (48)        /* rate the DAC runs at */
#define T_TICKS_UPS             (49)        /* upsampler worst ticks per input frame */
#define T_MIC_PROC              (50)        /* mic gain now, 0.1 dB (int16) | gate closed << 16 | hpf << 17
                                               | gate on << 18 | agc on << 19 | target -dBFS << 24 */
#define T_MEAS                  (51)        /* state | progress % << 8 | result sequence << 16 */
#define T_LEVELS                (52)        /* L RMS | R RMS << 16, 0.1 dBFS below full scale, last second */
/* firmware 3.4 */
#define T_CHAR                  (53)        /* mode | drive << 8 | noise << 16 | wow << 24 */
#define T_CONV                  (54)        /* conv.h CONV_ST_* | kind << 4 | partitions << 8 | load % << 16
                                               | late blocks << 24 (saturates) */
#define T_CONV_INFO             (55)        /* taps per path at the stream rate | tail RT60 in 10 ms << 16
                                               (0 = no tail) | rate it was built for, kHz << 25 */
#define T_CONV_NORM             (56)        /* int: the engine's level against the IR's own, 0.01 dB */
#define T_AWARE                 (57)        /* mode | voice << 4 | ducked << 5 | call << 6 | ns route << 7
                                               | duck dB << 8 | talk dB + 64 << 16 | sidetone dB (int8) << 24 */
#define T_BEAT                  (58)        /* tempo in 0.1 BPM (0 = none) | confidence % << 16 | band << 24 */
#define T_WORDS                 (59)

/* bulk blocks (dac_if get_block, dev console DC_GET_BLOCK) */
#define BLK_MEAS                (1)         /* self-measurement results, meas.h */
#define BLK_PERS                (2)         /* personal EQ as stored (tile 0) */
#define BLK_IR                  (3)         /* firmware 3.4: the impulse-response slots (ir_store.h) */

#endif
