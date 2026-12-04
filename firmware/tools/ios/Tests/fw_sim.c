// A stand-in for the DAC's SysEx console, built from the firmware's own midi_sysex.c and devcon.c,
// for the app's core tests (test_core.sh). Reads one SysEx message per line (hex) on stdin, feeds
// it in as USB-MIDI event packets, and prints:
//   R <hex>          each reply message
//   C t a b c d e    each console command the board controller would have received
//   .                end of the answer to that line
// Telemetry, the custom EQ and the measurement block are published with fixed patterns first.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "board.h"
#include "devcon.h"
#include "midi_sysex.h"

static const unsigned char cin_len[16] = {0, 0, 2, 3, 3, 1, 2, 3, 3, 3, 3, 3, 2, 2, 3, 1};

int main(void)
{
    unsigned t1[T_WORDS], t0[TEL0_WORDS], eq[4 * CUSTOM_BANDS], blk[BLK_MAX_WORDS];
    for (unsigned i = 0; i < T_WORDS; i++) t1[i] = 0x5A5A0000u ^ (i * 0x01000193u);
    for (unsigned i = 0; i < TEL0_WORDS; i++) t0[i] = 0xA5000000u + i;
    for (unsigned i = 0; i < 4 * CUSTOM_BANDS; i++) eq[i] = i;
    for (unsigned i = 0; i < BLK_MAX_WORDS; i++) blk[i] = 0x00010001u * i;
    blk[0] = 6 | (3u << 16);
    devcon_publish(t1, t0);
    devcon_publish_eq(3, -35, eq);
    devcon_publish_block(BLK_MEAS, blk, BLK_MAX_WORDS);
    msx_init();

    static char line[8192];
    while (fgets(line, sizeof line, stdin))
    {
        unsigned char sx[2048];
        unsigned n = 0, w[1024], c[6];
        for (char *p = line; *p && n < sizeof sx;)
        {
            while (*p == ' ' || *p == '\n' || *p == '\r') p++;
            if (!p[0] || !p[1]) break;
            unsigned v;
            if (sscanf(p, "%2x", &v) != 1) break;
            sx[n++] = (unsigned char) v;
            p += 2;
        }
        unsigned k = msx_events(sx, n, 0, w);
        for (unsigned i = 0; i < k; i++)
            msx_rx_word(w[i]);
        unsigned char out[8192];
        unsigned m = 0;
        while (msx_tx_count())
        {
            unsigned e = msx_tx_pop();
            for (unsigned j = 0; j < cin_len[e & 15]; j++)
                out[m++] = (e >> (8 * (j + 1))) & 0xFF;
        }
        for (unsigned i = 0; i < m;)
        {
            printf("R");
            do printf(" %02X", out[i]); while (out[i++] != 0xF7 && i < m);
            printf("\n");
        }
        while (devcon_pop(c))
            printf("C %u %u %d %d %d %u\n", c[0], c[1], c[2], (int) c[3], (int) c[4], c[5]);
        printf(".\n");
        fflush(stdout);
    }
    return 0;
}
