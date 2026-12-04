// MagSafe hi-fi DAC, firmware 3.3: the dev console over USB MIDI SysEx (see midi_sysex.h).
//
// Everything here runs on the MIDI thread (board_midi.xc, tile 0): event packets from the host are
// reassembled into SysEx messages, each request goes to devcon_handle_src() exactly as a control
// transfer would, and the reply is cut back into event packets for the host. Only msx_stats() is
// read from another thread (the board controller, for the telemetry).
#include <string.h>
#include "board.h"
#include "devcon.h"
#include "midi_sysex.h"

/* every devcon reply must fit one SysEx reply */
typedef char msx_reply_fits[(4 * (T_WORDS + TEL0_WORDS) <= MSX_REPLY_RAW_MAX
                             && 4 * BLK_MAX_WORDS <= MSX_REPLY_RAW_MAX) ? 1 : -1];

/* ---------------------------------------------------------------- codec */
unsigned msx_pack7(const uint8_t *in, unsigned n, uint8_t *out)
{
    unsigned o = 0;
    for (unsigned i = 0; i < n; i += 7)
    {
        unsigned k = (n - i < 7) ? n - i : 7, hi = 0;
        for (unsigned j = 0; j < k; j++)
            hi |= (unsigned)(in[i + j] >> 7) << j;
        out[o++] = (uint8_t) hi;
        for (unsigned j = 0; j < k; j++)
            out[o++] = in[i + j] & 0x7F;
    }
    return o;
}

unsigned msx_unpack7(const uint8_t *in, unsigned n, uint8_t *out)
{
    unsigned o = 0;
    for (unsigned i = 0; i < n; i += 8)
    {
        unsigned hi = in[i], k = (n - i - 1 < 7) ? n - i - 1 : 7;
        for (unsigned j = 0; j < k; j++)
            out[o++] = (uint8_t)((in[i + 1 + j] & 0x7F) | (((hi >> j) & 1) << 7));
    }
    return o;
}

/* SysEx bytes into USB-MIDI 1.0 event packets: CIN 4 (start / continue, 3 bytes), then 5, 6 or 7
 * (ends with 1, 2 or 3 bytes). Byte 0 (cable | CIN) in bits 0-7, as lib_xua's buffer sends it. */
unsigned msx_events(const uint8_t *sx, unsigned n, unsigned cable, unsigned *w)
{
    unsigned c = 0;
    for (unsigned i = 0; i < n; i += 3)
    {
        unsigned k = (n - i < 3) ? n - i : 3, cin = 0x4;
        if (n - i <= 3)
            cin = 0x4 + k;
        unsigned v = ((cable & 15) << 4) | cin;
        for (unsigned j = 0; j < k; j++)
            v |= (unsigned) sx[i + j] << (8 * (j + 1));
        w[c++] = v;
    }
    return c;
}

static unsigned xor7(const uint8_t *p, unsigned n)
{
    unsigned x = 0;
    for (unsigned i = 0; i < n; i++)
        x ^= p[i];
    return x & 0x7F;
}

static int is_in_request(unsigned req)
{
    return req == DC_GET_INFO || req == DC_GET_TELEMETRY || req == DC_GET_EQ || req == DC_GET_BLOCK;
}

static unsigned reply(uint8_t *out, unsigned max, unsigned seq, unsigned req, unsigned status,
                      const uint8_t *data, unsigned dlen)
{
    unsigned n = 0;
    if (max < 10 + dlen + (dlen + 6) / 7)
        dlen = 0, status = MSX_REFUSED;     /* never happens with MSX_TX_MAX; keeps a short buffer safe */
    out[n++] = 0xF0;
    out[n++] = MSX_MANUF;
    out[n++] = MSX_ID1;
    out[n++] = MSX_ID2;
    out[n++] = MSX_REPLY;
    out[n++] = seq & 0x7F;
    out[n++] = req & 0x7F;
    out[n++] = status & 0x7F;
    n += msx_pack7(data, dlen, out + n);
    out[n] = (uint8_t) xor7(out + 4, n - 4);
    n++;
    out[n++] = 0xF7;
    return n;
}

unsigned msx_handle(const uint8_t *sx, unsigned n, uint8_t *out, unsigned max)
{
    static uint8_t raw[MSX_RAW_MAX + 8];
    static uint8_t rep[MSX_REPLY_RAW_MAX + 8] __attribute__((aligned(4)));
    unsigned rlen = 0;

    if (n < 6 || sx[0] != 0xF0 || sx[n - 1] != 0xF7)
        return 0;

    /* universal identity request */
    if (n == 6 && sx[1] == 0x7E && sx[3] == 0x06 && sx[4] == 0x01)
    {
        const uint8_t id[15] = {0xF0, 0x7E, 0x7F, 0x06, 0x02, MSX_MANUF, MSX_ID1, MSX_ID2, 0x01, 0x00,
                                FW_VERSION_MAJOR & 0x7F, FW_VERSION_MINOR & 0x7F, FW_VERSION_PATCH & 0x7F,
                                DEVCON_PROTOCOL & 0x7F, 0xF7};
        if (max < sizeof id)
            return 0;
        memcpy(out, id, sizeof id);
        return sizeof id;
    }

    /* anyone else's SysEx (or a reply looped back): ignore */
    if (n < 9 || sx[1] != MSX_MANUF || sx[2] != MSX_ID1 || sx[3] != MSX_ID2 || sx[4] != MSX_REQUEST)
        return 0;

    unsigned seq = sx[5], req = sx[6];
    const uint8_t *body = sx + 7;
    unsigned blen = n - 9;                  /* between req and the checksum */
    if (xor7(sx + 4, n - 6) != sx[n - 2] || blen > ((MSX_RAW_MAX + 6) / 7) * 8 || blen % 8 == 1)
        return reply(out, max, seq, req, MSX_MALFORMED, 0, 0);
    unsigned rawn = msx_unpack7(body, blen, raw);
    if (rawn < 4)
        return reply(out, max, seq, req, MSX_MALFORMED, 0, 0);

    unsigned wvalue = raw[0] | (raw[1] << 8), windex = raw[2] | (raw[3] << 8);
    int r;
    if (is_in_request(req))
        r = devcon_handle_src(DEVCON_SRC_MIDI, 1, req, wvalue, windex, 0, 0, rep, &rlen);
    else
        r = devcon_handle_src(DEVCON_SRC_MIDI, 0, req, wvalue, windex, raw + 4, rawn - 4, rep, &rlen);
    if (r <= 0 || rlen > MSX_REPLY_RAW_MAX)
        rlen = 0;
    return reply(out, max, seq, req, r > 0 ? MSX_OK : (r == 0 ? MSX_UNKNOWN : MSX_REFUSED), rep, rlen);
}

/* ---------------------------------------------------------------- transport */
static uint8_t s_rx[MSX_RX_MAX];
static unsigned s_rxn, s_in, s_over;
static uint8_t s_txb[MSX_TX_MAX];
static unsigned s_tx[MSX_TX_WORDS];
static unsigned s_txw, s_txr;
static volatile unsigned s_requests, s_bad, s_dropped;

/* bytes in each event packet, by code index number */
static const uint8_t s_cin_len[16] = {0, 0, 2, 3, 3, 1, 2, 3, 3, 3, 3, 3, 2, 2, 3, 1};

void msx_init(void)
{
    s_rxn = s_in = s_over = 0;
    s_txw = s_txr = 0;
    s_requests = s_bad = s_dropped = 0;
}

static void bump(volatile unsigned *c)
{
    if (*c < 255)
        *c = *c + 1;
}

static void complete(void)
{
    unsigned n = msx_handle(s_rx, s_rxn, s_txb, sizeof s_txb);
    if (s_rxn >= 9 && s_rx[1] == MSX_MANUF && s_rx[4] == MSX_REQUEST)
    {
        s_requests = (s_requests + 1) & 0xFFFF;
        if (n > 7 && s_txb[7] == MSX_MALFORMED)
            bump(&s_bad);
    }
    if (n == 0)
        return;
    unsigned w[(MSX_TX_MAX + 2) / 3];
    unsigned c = msx_events(s_txb, n, 0, w);
    if (MSX_TX_WORDS - (s_txw - s_txr) < c)
    {
        bump(&s_dropped);                   /* the host is not reading: it times out and asks again */
        return;
    }
    for (unsigned i = 0; i < c; i++)
        s_tx[(s_txw + i) % MSX_TX_WORDS] = w[i];
    s_txw += c;
}

static void rx_byte(unsigned b)
{
    if (b >= 0xF8)
        return;                             /* real-time messages may come at any point */
    if (b == 0xF0)
    {
        s_in = 1;
        s_over = 0;
        s_rxn = 0;
        s_rx[s_rxn++] = 0xF0;
        return;
    }
    if (!s_in)
        return;
    if (b == 0xF7)
    {
        s_in = 0;
        if (s_over)
        {
            bump(&s_bad);
            return;
        }
        s_rx[s_rxn++] = 0xF7;
        complete();
        return;
    }
    if (b & 0x80)
    {
        s_in = 0;                           /* any other status byte cuts the message off */
        bump(&s_bad);
        return;
    }
    if (s_rxn < MSX_RX_MAX - 1)
        s_rx[s_rxn++] = (uint8_t) b;
    else
        s_over = 1;
}

void msx_rx_word(unsigned w)
{
    unsigned k = s_cin_len[w & 15];
    for (unsigned j = 0; j < k; j++)
        rx_byte((w >> (8 * (j + 1))) & 0xFF);
}

unsigned msx_tx_count(void)
{
    return s_txw - s_txr;
}

unsigned msx_tx_pop(void)
{
    if (s_txw == s_txr)
        return 0;
    return s_tx[s_txr++ % MSX_TX_WORDS];
}

unsigned msx_stats(void)
{
    return (s_requests & 0xFFFF) | ((s_bad & 255) << 16) | ((s_dropped & 255) << 24);
}
