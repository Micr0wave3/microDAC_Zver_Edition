// MagSafe hi-fi DAC, firmware 3.3: the dev console over USB MIDI SysEx (midi_sysex.c). C and XC.
//
// The DAC shows up as a class-compliant USB MIDI device ("DIY Audio MIDI In / Out" ports) next to
// the audio interface. Phones and computers need no driver for it, and on an iPhone it is the only
// way an app can talk to a USB accessory: the iPhone app (firmware/tools/ios) uses it. Every request
// of the vendor-request console (devcon.h) can be sent as one SysEx message, and the DAC answers
// each with one SysEx message:
//
//   request  F0 7D 4D 53 01 seq req  packed(wValue lo, wValue hi, wIndex lo, wIndex hi, data...) chk F7
//   reply    F0 7D 4D 53 02 seq req status  packed(the bytes the control transfer would return)  chk F7
//
//   7D        the MIDI manufacturer ID for non-commercial use; 4D 53 ("MS") marks this console
//   seq       0-127, chosen by the host and echoed back
//   req       the devcon bRequest (DC_GET_INFO 0x60 ... DC_GET_BLOCK 0x67); IN or OUT follows from it
//   status    0 done, 1 unknown request, 2 refused (bad arguments, or the command queue is full:
//             try again in a few tens of ms), 3 malformed (checksum, length)
//   packed    8 bytes to 7: each group of up to 7 bytes is sent as one byte holding their top bits
//             (bit 0 = first byte) followed by the 7 low bits of each
//   chk       XOR of every byte from the 01 / 02 up to the last packed byte, & 0x7F
//
// It also answers the MIDI universal identity request (F0 7E xx 06 01 F7) with family "MS",
// member 1 and the firmware version, so generic MIDI tools can see what it is.
#ifndef MIDI_SYSEX_H_
#define MIDI_SYSEX_H_

#define MSX_MANUF               (0x7D)
#define MSX_ID1                 (0x4D)
#define MSX_ID2                 (0x53)
#define MSX_REQUEST             (0x01)
#define MSX_REPLY               (0x02)

#define MSX_OK                  (0)
#define MSX_UNKNOWN             (1)
#define MSX_REFUSED             (2)
#define MSX_MALFORMED           (3)

#define MSX_RX_MAX              (160)   /* longest SysEx message taken in, F0 to F7 */
#define MSX_RAW_MAX             (4 + 64) /* wValue, wIndex and up to 64 data bytes */
#define MSX_REPLY_RAW_MAX       (4 * 84) /* the longest devcon reply (telemetry, a block) */
#define MSX_TX_MAX              (8 + 1 + MSX_REPLY_RAW_MAX + (MSX_REPLY_RAW_MAX + 6) / 7 + 2)
#define MSX_TX_WORDS            (4 * ((MSX_TX_MAX + 2) / 3))    /* event packets towards the host: four replies */

/* the transport, run by board_midi.xc (one instance, one thread) */
void     msx_init(void);
void     msx_rx_word(unsigned w);       /* one USB-MIDI event packet from the host, byte 0 in bits 0-7 */
unsigned msx_tx_count(void);            /* event packets waiting to go to the host */
unsigned msx_tx_pop(void);              /* the next one, same byte order */
unsigned msx_stats(void);               /* T0_MIDI: requests (16 bits) | malformed << 16 | dropped << 24
                                           (both saturate at 255) */

#ifndef __XC__
#include <stdint.h>
/* the codec, also used by the host tests (and mirrored in the app's MidiLink.swift) */
unsigned msx_pack7(const uint8_t *in, unsigned n, uint8_t *out);
unsigned msx_unpack7(const uint8_t *in, unsigned n, uint8_t *out);
unsigned msx_events(const uint8_t *sx, unsigned n, unsigned cable, unsigned *w);
/* one complete SysEx message in (F0 ... F7); the reply SysEx out; returns its length, 0 = no reply */
unsigned msx_handle(const uint8_t *sx, unsigned n, uint8_t *out, unsigned max);
#endif

#endif
