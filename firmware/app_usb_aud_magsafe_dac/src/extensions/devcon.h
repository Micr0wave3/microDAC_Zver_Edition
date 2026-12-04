// MagSafe hi-fi DAC, firmware 3.5: the USB dev console (devcon.c, tile 0). C and XC.
//
// Vendor control requests on endpoint 0, device recipient; firmware/tools/magsafe_ctl.py (pyusb /
// libusb) and the WebUSB page firmware/tools/webusb/index.html (Chrome) speak them. Works on
// Linux, macOS and Android without a driver; on Windows both need the WinUSB binding that lib_xua's
// MS OS descriptors give the DFU interface (the web page claims that interface).
//
// Firmware 3.3: the same requests also arrive as SysEx on the USB MIDI port (midi_sysex.h), which
// is how the iPhone app (firmware/tools/ios) reaches them. Each of the two senders has its own
// command queue, so endpoint 0 and the MIDI thread never write the same one.
//
// Build with -DWEBUSB_LANDING_URL=\"you.github.io/dac\" (no https://) to add a WebUSB platform
// descriptor to lib_xua's BOS: Chrome then offers that page when the DAC is plugged in.
#ifndef DEVCON_H_
#define DEVCON_H_

#include "board.h"
#include "profile.h"

#define DEVCON_MAGIC            (0x4344534Du)   /* "MSDC" */
#define DEVCON_PROTOCOL         (4)     /* 2: ten custom bands, personal EQ, blocks (firmware 3.2)
                                           3: impulse responses, character, awareness, games (3.4)
                                           4: DSD to PCM (P_DSD_PCM, T_BITS bits 9-10) (3.5) */

/* bRequest */
#define DC_GET_INFO             (0x60)  /* D2H: magic, firmware, protocol, T_WORDS, TEL0_WORDS */
#define DC_GET_TELEMETRY        (0x61)  /* D2H: T_WORDS + TEL0_WORDS little-endian words */
#define DC_SET_PARAM            (0x62)  /* H2D: wValue = P_* key, wIndex = value (int16) */
#define DC_SET_BAND             (0x63)  /* H2D, 8 bytes: idx, type, freq u16, gain s16 (0.1 dB), Q x 1000 u16 */
#define DC_ACTION               (0x64)  /* H2D: wValue = DA_* */
#define DC_GET_EQ               (0x65)  /* D2H: count, preamp, then 10 bands x 4 words: type, freq, gain
                                           (0.1 dB, signed), Q x 1000 */
#define DC_SET_PERS             (0x66)  /* H2D, 18 bytes: on, balance (s8, 0.5 dB), left gains x 8, right
                                           gains x 8 (s8, 0.5 dB, at 250 500 1k 2k 3k 4k 6k 8k Hz) */
#define DC_GET_BLOCK            (0x67)  /* D2H: wValue = BLK_*: that block's words */
#define DC_WEBUSB_VENDOR        (0x68)  /* WebUSB GET_URL (only with WEBUSB_LANDING_URL) */
#define DC_IR                   (0x69)  /* firmware 3.4, H2D: impulse-response slots, wValue = DIR_* */
#define DC_FIRST                DC_GET_INFO
#define DC_LAST                 DC_IR

/* DC_IR operations (ir_store.h has the slot format) */
#define DIR_BEGIN               (1)     /* wIndex = slot; 24 bytes: kind, paths, 0, 0, taps per path u16,
                                           gain s16 (0.01 dB), rate u32, name (12 bytes, padded) */
#define DIR_DATA                (2)     /* wIndex = offset in 16-bit samples (tap-major); up to 64 bytes */
#define DIR_END                 (3)     /* 4 bytes: CRC-32 (IEEE) of every sample byte, as sent */
#define DIR_SELECT              (4)     /* wIndex = slot, 0xFFFF = none: the IR in use */
#define DIR_DELETE              (5)     /* wIndex = slot */
#define DIR_ABORT               (6)

/* DC_ACTION */
#define DA_SAVE_NOW             (1)
#define DA_FORGET_PROFILES      (2)
#define DA_DOSE_RESET           (3)
#define DA_MEASURE              (4)     /* self-measurement through the loopback plug (wIndex 1 = force) */
#define DA_MEASURE_ABORT        (5)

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
#define T0_OPTS                 (16)    /* the stored options word (board_ctrl.xc OPT_*) */
#define T0_PERS                 (17)    /* personal EQ word 0: on | balance << 8 | magic << 24 */
#define T0_MIDI                 (18)    /* firmware 3.3: SysEx requests | malformed << 16 | dropped
                                           replies << 24 (midi_sysex.c msx_stats) */
#define T0_NS                   (19)    /* firmware 3.4: noise suppression (ns.h ns_status_word) */
#define T0_GAME                 (20)    /* game | state << 4 | score << 8 | best << 20 (games.h) */
#define T0_IR                   (21)    /* IR slots: used mask | selected (0xF none) << 4 | upload state << 8
                                           | last result << 12 | upload progress % << 16 | upload slot << 24
                                           | slots available << 28 (ir_store.h) */
#define TEL0_WORDS              (22)

#define BLK_MAX_WORDS           (72)

/* console command queue entries: c[0] = type, c[1..5] = arguments */
#define DCQ_PARAM               (1)     /* key, value */
#define DCQ_BAND                (2)     /* idx, type, freq, gain_ddb, q_milli */
#define DCQ_ACTION              (3)     /* action, argument */
#define DCQ_PERS                (4)     /* the five packed personal-EQ words (profile.h) */
#define DCQ_IR                  (5)     /* op, slot / offset, and the staged bytes (devcon_ir_data()) */

void devcon_publish(const unsigned t1[T_WORDS], const unsigned t0[TEL0_WORDS]);
void devcon_publish_eq(unsigned count, int preamp_ddb, const unsigned bands[4 * CUSTOM_BANDS]);
void devcon_publish_block(unsigned id, const unsigned d[], unsigned n);
int  devcon_pop(unsigned c[6]);
unsigned devcon_cmd_count(void);
void     devcon_ir_bytes(unsigned char d[64]); /* the bytes of the DCQ_IR entry devcon_pop() just gave */

#define DEVCON_SRC_USB          (0)     /* endpoint 0 */
#define DEVCON_SRC_MIDI         (1)     /* the MIDI thread (midi_sysex.c) */
#define DEVCON_SOURCES          (2)

#ifndef __XC__
/* request parsing (devcon.c); 1 = handled, 0 = not ours, -1 = refused. Each source must be called
 * from one thread only. */
int devcon_handle_src(unsigned src, unsigned dir_in, unsigned req, unsigned wvalue, unsigned windex,
                      const unsigned char *data, unsigned dlen, unsigned char *reply, unsigned *rlen);
int devcon_handle(unsigned dir_in, unsigned req, unsigned wvalue, unsigned windex,
                  const unsigned char *data, unsigned dlen, unsigned char *reply, unsigned *rlen);
#endif

#endif
