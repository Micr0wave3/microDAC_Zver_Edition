// MagSafe hi-fi DAC, firmware 3.3: the USB MIDI thread (tile 0).
//
// lib_xua's usb_midi() drives a 31250-baud MIDI UART; this board has none, so
// firmware/patches/lib_xua_5.5.0/src/midi/usb_midi.xc replaces it with a call to
// board_midi_task(). The channel to lib_xua's endpoint buffer keeps lib_xua's handshake:
//   - from the host: one event packet per word; this thread answers each with an ack once it has
//     taken it in, and the buffer then sends the next one
//   - to the host: one event packet per word; the buffer acks each, and gathers up to 64 of them
//     into the next bulk IN transfer. It drops what does not fit, so the replies go out paced:
//     bursts of up to 16 packets, about 31 k packets/s on average (some 90 kB/s of SysEx), which
//     a host polling once per millisecond still keeps up with.
// SysEx handling is in midi_sysex.c.
#include <xs1.h>
#include "xua_midi.h"
#include "midi_sysex.h"

#define MIDI_TX_TICKS   (3200)      /* 32 us per packet on average (100 MHz reference timer) */
#define MIDI_TX_BURST   (16)

void board_midi_task(chanend c_midi)
{
    timer t;
    unsigned next, now;
    int waiting = 0;

    msx_init();
    t :> next;

    while (1)
    {
        int is_ack;
        unsigned datum;
        int ready = !waiting && (msx_tx_count() != 0);

        select
        {
            case midi_get_ack_or_data(c_midi, is_ack, datum):
                if (is_ack)
                    waiting = 0;            /* the buffer took our last packet */
                else
                {
                    msx_rx_word(datum);     /* may queue a reply */
                    midi_send_ack(c_midi);
                }
                break;

            case ready => t when timerafter(next) :> now:
                if ((int)(now - next) > MIDI_TX_BURST * MIDI_TX_TICKS)
                    next = now - MIDI_TX_BURST * MIDI_TX_TICKS;
                next += MIDI_TX_TICKS;
                midi_send_data(c_midi, msx_tx_pop());
                waiting = 1;
                break;
        }
    }
}
