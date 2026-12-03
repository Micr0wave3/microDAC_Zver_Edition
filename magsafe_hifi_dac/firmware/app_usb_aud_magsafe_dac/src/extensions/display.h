// MagSafe hi-fi DAC, firmware 3.1 (rev 3.2 board): the spectrum display (display.c), run by the
// board controller on tile 0. Callable from C and XC.
//
// 10 bands x 8 levels of LEDs on an IS31FL3737B matrix driver (U16; boards up to rev 3.1 had the
// IS31FL3733B, which firmware 3.0 drives: same lines, other register layout). Band b (0 = 31 Hz at the
// top ... 9 = 16 kHz) is current-source line CS(10 - b), level l (0 = quietest, next to the
// keys' traces ... 7 = the red LED at the board edge) is switch line SW(8 - l). The bars only
// switch LEDs on and off (page 0 of the driver, 16 bytes a frame); per-colour brightness is set
// once in the PWM page and overall brightness with the global current register.
#ifndef DISPLAY_H_
#define DISPLAY_H_

#define DISP_BANDS              (10)
#define DISP_LEVELS             (8)
#define DISP_FRAME_MS           (25)        /* 40 frames a second */
#define DISP_CTRL_BYTES         (16)        /* page 0 registers 0x00-0x0F: SW1-SW8, two each (CS1-6, CS7-12 in D5:D0) */
#define DISP_PWM_BYTES          (192)       /* page 1: SW1-SW12, 16 addresses each (CS1-6 at 0-5, CS7-12 at 8-13) */
#define DISP_NO_LEVEL           (-100000)   /* band level for "nothing" (0.01 dB) */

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
 *   bits 16-23 top of the scale as 1 + (-dBFS) (0 = default), bits 24-27 dB per LED (0 = default) */
void     disp_init(unsigned ui);
unsigned disp_ui(void);
int      disp_on(void);
void     disp_set(int on);                  /* on also starts the power-up sweep */
int      disp_param(unsigned key, int v);   /* P_DISP_*: 1 if the key is one of them */
unsigned disp_gcc(void);                    /* global current for the brightness setting */
unsigned disp_config(int run);              /* function register 0x00 */
void     disp_pwm(unsigned char pwm[DISP_PWM_BYTES]);
/* one frame: band levels in 0.01 dBFS (DISP_NO_LEVEL = nothing), the time since the last frame;
 * writes the on / off bitmap and returns 1 if it differs from the last one */
int      disp_frame(const int cdb[DISP_BANDS], unsigned dt_ms, unsigned char ctrl[DISP_CTRL_BYTES]);
/* where an LED lives */
#ifndef __XC__
void     disp_led(unsigned band, unsigned level, unsigned *reg, unsigned *bit);
#endif
unsigned disp_pwm_addr(unsigned band, unsigned level);
unsigned disp_height(unsigned band);        /* bar height shown now, 0-8 */

#endif
