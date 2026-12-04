// MagSafe hi-fi DAC, firmware 3.4: the interface between the board controller (tile 0, client)
// and the DAC controller (tile 1, server). XC only.
//
// Only the client starts a transaction and the server never waits on the client, so the two
// tiles can't deadlock: tile 1 queues its events and raises event_ready(); tile 0 pops them.
#ifndef BOARD_IF_H_
#define BOARD_IF_H_

#ifdef __XC__

#include "board.h"

typedef interface dac_if {
    /* button actions (CMD_*) */
    void cmd(unsigned c);

    /* the phone's volume: attenuation in 0.5 dB per channel, mute */
    void host_volume(unsigned l_half, unsigned r_half, unsigned mute);

    /* one parameter (P_*), from the dev console or restored from flash */
    void set_param(unsigned key, int value);

    /* one custom EQ band: type (BAND_*), frequency in Hz, gain in 0.1 dB, Q x 1000 */
    void set_band(unsigned idx, unsigned type, unsigned freq_hz, int gain_ddb, unsigned q_milli);

    /* a whole headphone profile (profile.h packing), after a plug-in or at power-up */
    void load_profile(unsigned w[n], unsigned n);

    /* telemetry block (T_* in board.h) */
    void get_telemetry(unsigned t[n], unsigned n);

    /* the display's input (display.h DI_*): the latest octave-band frame and the output meters,
     * 0.01 dBFS (-100000 = nothing), the clip count and the status flags, fetched every 25 ms;
     * returns the analyser's frame count */
    unsigned get_bands(int b[n], unsigned n);

    /* the personal EQ (profile.h packing), at power-up and when the console changes it */
    void set_pers(unsigned w[n], unsigned n);

    /* a bulk block (BLK_* in board.h); returns the words it has */
    unsigned get_block(unsigned id, unsigned d[n], unsigned n);

    /* firmware 3.4: the IR in use (ir_store.h) for the convolution engine (conv.h). conv_load()
     * returns the taps per path to send (0: nothing now), then conv_data() takes them tap-major,
     * two 16-bit samples a word (up to 64 words a call), and conv_done() has it built */
    unsigned conv_load(unsigned kind, unsigned paths, unsigned taps, unsigned fs_ir, int gain_cdb);
    void conv_data(unsigned w[n], unsigned n);
    void conv_done(void);
    void conv_off(void);

    [[notification]] slave void event_ready(void);
    [[clears_notification]] unsigned pop_event(unsigned d[n], unsigned n);
} dac_if;

#endif
#endif
