// MagSafe hi-fi DAC, firmware 3.4: the five-key state machine (buttons.c), polled every 5 ms by
// the board controller on tile 0. Callable from C and XC.
#ifndef BUTTONS_H_
#define BUTTONS_H_

#define BTN_POLL_MS             (5)

/* btn_step() out[] */
#define BTN_OUT_HELD            (0)         /* HID keys to report as held */
#define BTN_OUT_WENT            (1)         /* HID keys that went down (a tap) */
#define BTN_OUT_CMD             (2)         /* CMD_* for the DAC controller, 0 = none */
#define BTN_OUT_CUE             (3)         /* PLAY hold reached stage 1-4 (LED cue), 5 = NEXT + PREV
                                               hold done, 6 = VOL+ + VOL- hold done, 0 = none */
#define BTN_OUT_DOWN            (4)         /* firmware 3.4: the debounced keys down (HID bits), for games */
#define BTN_OUT_N               (5)

/* PLAY hold stages, released after:   */
#define BTN_HOLD_1_MS           (1000)      /* 1 s    crossfeed: off -> bs2b -> head model */
#define BTN_HOLD_2_MS           (2500)      /* 2.5 s  loudness on / off */
#define BTN_HOLD_3_MS           (5000)      /* 5 s    commute compressor on / off */
#define BTN_HOLD_4_MS           (10000)     /* 10 s   reset the listening dose */
#define BTN_PAIR_MS             (5000)      /* NEXT + PREV held together: spectrum display on / off */
#define BTN_PAIR_SHORT_MS       (500)       /* ... let go after 0.5-5 s: next display mode */
#define BTN_PAIR_WINDOW_MS      (100)       /* NEXT / PREV (and VOL+ / VOL-) wait this long for the other one */
#define BTN_GAME_MS             (2000)      /* firmware 3.4: VOL+ + VOL- held: the game menu (CMD_GAME) */

void btn_init(void);
/* raw = HID bit mask of the keys down right now (1 = pressed), before debouncing */
void btn_step(unsigned raw, unsigned out[BTN_OUT_N]);

#endif
