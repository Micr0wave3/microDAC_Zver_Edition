// MagSafe hi-fi DAC rev 2.4: HID report for the media buttons (lib_xua user_hid.h API).
//
// lib_xua's endpoint buffer task (tile 0) calls UserHIDGetData() whenever a report is due;
// board_ctrl_task (also tile 0) calls hid_buttons_publish() every 5 ms, and once more for the
// Play/Pause tap sent when headphones are pulled during playback. Every shared variable
// has exactly one writer, so no lock is needed (word accesses are atomic on xcore).
//
// A press always reaches the host, even one shorter than the HID polling interval: each key
// has a press counter, and a report shows the key down if it is held now or has been pressed
// since the previous report. The button task keeps flagging a change until the last report
// sent matches what should be sent (lib_xua clears the flag when a transfer completes, which
// could otherwise drop a change that arrived mid-transfer).

#include <stddef.h>
#include "xua.h"
#include "user_hid.h"
#include "xua_hid_report.h"
#include "hid_buttons.h"

#if HID_CONTROLS > 0

static volatile unsigned s_held;                            /* writer: button task */
static volatile unsigned s_press_seq[HID_N_BUTTONS];        /* writer: button task */
static volatile unsigned s_sent_seq[HID_N_BUTTONS];         /* writer: UserHIDGetData */
static volatile unsigned s_last_sent;                       /* writer: UserHIDGetData */

static unsigned wanted(void)
{
    unsigned w = s_held;
    for (unsigned i = 0; i < HID_N_BUTTONS; i++)
        if (s_press_seq[i] != s_sent_seq[i])
            w |= 1u << i;
    return w;
}

void hid_buttons_publish(unsigned held, unsigned went_down)
{
    for (unsigned i = 0; i < HID_N_BUTTONS; i++)
        if (went_down & (1u << i))
            s_press_seq[i] = s_press_seq[i] + 1;
    s_held = held;
    if (wanted() != s_last_sent)
        hidSetChangePending(0);         /* no report IDs: the one report is ID 0 */
}

size_t UserHIDGetData(const unsigned id, unsigned char hidData[HID_MAX_DATA_BYTES])
{
    unsigned out = s_held;
    for (unsigned i = 0; i < HID_N_BUTTONS; i++)
    {
        unsigned seq = s_press_seq[i];
        if (seq != s_sent_seq[i])
        {
            out |= 1u << i;
            s_sent_seq[i] = seq;
        }
    }
    s_last_sent = out;
    hidData[0] = (unsigned char) out;
    return 1;
}

void UserHIDInit(void)
{
    for (unsigned i = 0; i < HID_N_BUTTONS; i++)
        s_sent_seq[i] = s_press_seq[i];
    s_last_sent = s_held;
}

#endif /* HID_CONTROLS > 0 */
