// MagSafe hi-fi DAC, firmware 2.5: the USB dev console (devcon.c, tile 0). C and XC.
//
// Vendor control requests on endpoint 0, device recipient; firmware/tools/magsafe_ctl.py speaks
// them (pyusb / libusb). Works on Linux and macOS without a driver; on Windows libusb needs the
// WinUSB binding that lib_xua's MS OS descriptors give the DFU interface.
#ifndef DEVCON_H_
#define DEVCON_H_

#include "board.h"

#define DEVCON_MAGIC            (0x4344534Du)   /* "MSDC" */
#define DEVCON_PROTOCOL         (1)

/* bRequest */
#define DC_GET_INFO             (0x60)  /* D2H: magic, firmware, protocol, T_WORDS, TEL0_WORDS */
#define DC_GET_TELEMETRY        (0x61)  /* D2H: T_WORDS + TEL0_WORDS little-endian words */
#define DC_SET_PARAM            (0x62)  /* H2D: wValue = P_* key, wIndex = value (int16) */
#define DC_SET_BAND             (0x63)  /* H2D, 8 bytes: idx, type, freq u16, gain s16 (0.1 dB), Q x 1000 u16 */
#define DC_ACTION               (0x64)  /* H2D: wValue = DA_* */
#define DC_GET_EQ               (0x65)  /* D2H: count, preamp s16, 6 x 8-byte bands */

/* DC_ACTION */
#define DA_SAVE_NOW             (1)
#define DA_FORGET_PROFILES      (2)
#define DA_DOSE_RESET           (3)

/* tile-0 telemetry block (after the T_WORDS tile-1 block) */
#define T0_PD_RESULT            (0)     /* patch load result: 0 ok, 1 none compiled in, < 0 error */
#define T0_PD_FLAGS             (1)     /* plug | dfp << 1 | source << 2 | charger << 3 | charging << 4 */
#define T0_PD_TRIES             (2)     /* power-role swap tries | data-role tries << 8 */
#define T0_STORE                (3)     /* 6 words: boot count, sequence, writes, errors, busy (bit 31: no
                                           data partition), profiles in use */
#define T0_CONSOLE_CMDS         (9)
#define T0_PROFILE_RESULT       (10)    /* last plug-in: 0 new, 1 recalled, 2 default (no load) */
#define T0_HID_PRESSES          (11)
#define T0_UPTIME_S             (12)
#define T0_EVENTS               (13)
#define T0_DISPLAY              (14)    /* on | driver answers << 1 | write errors << 8 | frames << 16 */
#define T0_DISPLAY_UI           (15)    /* the display settings word (display.h) */
#define TEL0_WORDS              (16)

/* console command queue entries: c[0] = type, c[1..5] = arguments */
#define DCQ_PARAM               (1)     /* key, value */
#define DCQ_BAND                (2)     /* idx, type, freq, gain_ddb, q_milli */
#define DCQ_ACTION              (3)     /* action */

void devcon_publish(const unsigned t1[T_WORDS], const unsigned t0[TEL0_WORDS]);
void devcon_publish_eq(unsigned count, int preamp_ddb, const unsigned bands[24]);
int  devcon_pop(unsigned c[6]);
unsigned devcon_cmd_count(void);

#ifndef __XC__
/* request parsing (devcon.c); 1 = handled, 0 = not ours, -1 = refused */
int devcon_handle(unsigned dir_in, unsigned req, unsigned wvalue, unsigned windex,
                  const unsigned char *data, unsigned dlen, unsigned char *reply, unsigned *rlen);
#endif

#endif
