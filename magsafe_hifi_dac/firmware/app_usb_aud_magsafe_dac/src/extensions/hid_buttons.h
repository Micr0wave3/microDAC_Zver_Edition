// MagSafe hi-fi DAC rev 2.4: the five media buttons, sent to the phone as USB HID consumer keys
// (scanned by board_ctrl_task in board_ctrl.xc). Firmware 3.0 adds the voice assistant key, sent
// by a headset remote (headset.c).
#ifndef HID_BUTTONS_H_
#define HID_BUTTONS_H_

/* Bit positions in the one-byte HID report (order of the usages in hid_report_descriptor.h) */
#define HID_BIT_PLAY        (0)     /* Play/Pause (0xCD) */
#define HID_BIT_NEXT        (1)     /* Scan Next Track (0xB5) */
#define HID_BIT_PREV        (2)     /* Scan Previous Track (0xB6) */
#define HID_BIT_VOLUP       (3)     /* Volume Increment (0xE9) */
#define HID_BIT_VOLDN       (4)     /* Volume Decrement (0xEA) */
#define HID_BIT_ASSIST      (5)     /* Voice Command (0xCF): Android's assistant (VOICE_ASSIST) */
#define HID_N_BUTTONS       (6)

/* Called by board_ctrl_task every 5 ms: keys to report as held now, and keys that went down
 * since the last call (a bit in went_down that is not in held is a single tap) */
void hid_buttons_publish(unsigned held, unsigned went_down);

#endif
