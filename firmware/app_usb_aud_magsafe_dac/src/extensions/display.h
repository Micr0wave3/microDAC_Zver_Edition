// MagSafe hi-fi DAC, firmware 3.2 (rev 3.2 board): the LED display (display.c), run by the board
// controller on tile 0. Callable from C and XC.
//
// 10 rows x 8 LEDs on an IS31FL3737B matrix driver (U16; boards up to rev 3.1 had the IS31FL3733B,
// which firmware 3.0 drives: same lines, other register layout). Row b (0 = 31 Hz at the top ...
// 9 = 16 kHz) is current-source line CS(10 - b), column l (0 = next to the keys' traces ... 7 =
// the red LED at the board edge) is switch line SW(8 - l). Frames only switch LEDs on and off
// (page 0 of the driver, 16 bytes); per-colour brightness is set once in the PWM page and overall
// brightness with the global current register.
//
// Modes (P_DISP_MODE, or NEXT + PREV held 0.5-5 s): spectrum, VU meter, peak meter, spectrogram,
// beat patterns, Game of Life. Overlays (P_DISP_OVERLAY) flash up over any mode: the phone's
// volume when it changes, the EQ curve on a preset change, a battery when charging the phone
// starts, the red column on a clipped sample. With nothing playing for 10 s the Game of Life
// runs for 5 minutes (P_DISP_IDLE), then the display goes dark until the music comes back.
#ifndef DISPLAY_H_
#define DISPLAY_H_

#define DISP_BANDS              (10)
#define DISP_LEVELS             (8)
#define DISP_FRAME_MS           (25)        /* 40 frames a second */
#define DISP_CTRL_BYTES         (16)        /* page 0 registers 0x00-0x0F: SW1-SW8, two each (CS1-6, CS7-12 in D5:D0) */
#define DISP_PWM_BYTES          (192)       /* page 1: SW1-SW12, 16 addresses each (CS1-6 at 0-5, CS7-12 at 8-13) */
#define DISP_NO_LEVEL           (-100000)   /* band level for "nothing" (0.01 dB) */

/* the display's input from tile 1 (get_bands), 0.01 dBFS unless marked */
#define DI_BAND0                (0)         /* ten octave bands */
#define DI_RMS_L                (10)        /* output RMS since the last frame (sine-referenced) */
#define DI_RMS_R                (11)
#define DI_PK_L                 (12)        /* output peak since the last frame */
#define DI_PK_R                 (13)
#define DI_CLIPS                (14)        /* clip count (total) */
#define DI_FLAGS                (15)        /* ST_* status */
#define DI_BEAT                 (16)        /* firmware 3.4: beat period, ms (0 none) | confidence % << 16 */
#define DI_BEAT_AGO             (17)        /*   ms since the last beat (0xFFFF none) */
#define DISP_IN_WORDS           (18)

/* IS31FL3737B registers (page select and function page as on the IS31FL3733B) */
#define IS31_REG_UNLOCK         (0xFE)      /* write 0xC5 before every page select */
#define IS31_UNLOCK_KEY         (0xC5)
#define IS31_REG_PAGE           (0xFD)
#define IS31_PAGE_LEDS          (0)         /* on / off */
#define IS31_PAGE_PWM           (1)
#define IS31_PAGE_FUNCTION      (3)
#define IS31_FN_CONFIG          (0x00)      /* D5:D3 PWM frequency, D0 1 = running */
#define IS31_FN_GCC             (0x01)      /* global current, 0-255 */
#define IS31_FN_SW_PULLUP       (0x0F)      /* de-ghosting resistors */
#define IS31_FN_CS_PULLDOWN     (0x10)

/* ui word kept in flash (settings_store: store_ui):
 *   bit 0 on, bit 1 peak dots off, bits 8-11 brightness 1-8 (0 = default),
 *   bits 16-23 top of the scale as 1 + (-dBFS) (0 = default), bits 24-27 dB per LED (0 = default)
 * opts byte (settings_store: store_opts bits 8-15; 0 = defaults):
 *   bits 0-2 mode, bit 3 idle Game of Life off, bits 4-7 overlays off (OV_* << 4) */
void     disp_init(unsigned ui);
void     disp_init_opts(unsigned opts);
unsigned disp_ui(void);
unsigned disp_opts(void);
int      disp_on(void);
void     disp_set(int on);                  /* on also starts the power-up sweep */
int      disp_param(unsigned key, int v);   /* P_DISP_*: 1 if the key is one of them */
unsigned disp_mode(void);
void     disp_next_mode(void);
void     disp_seed(unsigned s);
unsigned disp_gcc(void);                    /* global current for the brightness setting */
unsigned disp_config(int run);              /* function register 0x00 */
void     disp_pwm(unsigned char pwm[DISP_PWM_BYTES]);

/* overlays */
void     disp_show_volume(unsigned atten_half, int mute);   /* phone attenuation, 0.5 dB */
void     disp_show_eq(const int half_db[DISP_BANDS]);       /* EQ gain per band, 0.5 dB */
void     disp_charging(int on);                             /* the bar shows when it turns on */

/* one frame: the input above and the time since the last frame; writes the on / off bitmap and
 * returns 1 if it differs from the last one */
int      disp_frame_in(const int in[DISP_IN_WORDS], unsigned dt_ms, unsigned char ctrl[DISP_CTRL_BYTES]);
/* firmware 3.4: a picture of its own (the games): rows[b] bit l lights row b, column l */
int      disp_frame_rows(const unsigned char rows[DISP_BANDS], unsigned char ctrl[DISP_CTRL_BYTES]);
/* the spectrum alone (band levels, music playing): firmware 3.1's call */
int      disp_frame(const int cdb[DISP_BANDS], unsigned dt_ms, unsigned char ctrl[DISP_CTRL_BYTES]);
/* where an LED lives */
#ifndef __XC__
void     disp_led(unsigned band, unsigned level, unsigned *reg, unsigned *bit);
#endif
unsigned disp_pwm_addr(unsigned band, unsigned level);
unsigned disp_height(unsigned band);        /* spectrum bar height shown now, 0-8 */
unsigned disp_row(unsigned band);           /* the LEDs lit in a row last frame, bit l = column l */

#endif
