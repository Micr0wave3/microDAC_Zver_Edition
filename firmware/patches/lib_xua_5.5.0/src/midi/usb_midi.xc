// Copyright 2011-2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.
//
// MSDAC: lib_xua 5.5.0's usb_midi.xc, replaced for the MagSafe hi-fi DAC (firmware 3.3). The board
// has no MIDI UART: its USB MIDI port carries the control console as SysEx instead
// (app_usb_aud_magsafe_dac/src/extensions/board_midi.xc and midi_sysex.c). The ports and the
// clock block lib_xua's main() passes in are never touched; on this board they have no pins.
#include <xs1.h>
#include <xclib.h>
#include <stdint.h>
#include "xua_midi.h"

void board_midi_task(chanend c_midi);                                       // MSDAC

void usb_midi(
#if (MIDI_RX_PORT_WIDTH == 4)
    buffered in port:4 ?p_midi_in,
#else
    buffered in port:1 ?p_midi_in,
#endif
    port ?p_midi_out,
    clock ?clk_midi,
    chanend ?c_midi,
    unsigned cable_number
)
{
    if (!isnull(c_midi))                                                    // MSDAC
        board_midi_task(c_midi);                                            // MSDAC
}
