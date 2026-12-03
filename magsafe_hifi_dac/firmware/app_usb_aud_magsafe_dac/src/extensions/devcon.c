// MagSafe hi-fi DAC, firmware 2.5: the USB dev console (see devcon.h).
//
// lib_xua's endpoint 0 thread calls VendorRequests() for every request it doesn't handle itself.
// That thread must never wait on another one, so it only reads a telemetry snapshot the board
// controller publishes (sequence-locked) and drops commands into a single-producer queue the
// board controller drains every 5 ms. Both threads are on tile 0.
#include <string.h>
#include "board.h"
#include "devcon.h"

#define DCQ_LEN         (32)

static volatile unsigned s_seq = 0;
static unsigned s_tel[T_WORDS + TEL0_WORDS];
static volatile unsigned s_eq_seq = 0;
static unsigned s_eq[2 + 24];

static unsigned s_q[DCQ_LEN][6];
static volatile unsigned s_qw = 0, s_qr = 0;
static volatile unsigned s_cmds = 0;

void devcon_publish(const unsigned t1[T_WORDS], const unsigned t0[TEL0_WORDS])
{
    s_seq = s_seq + 1;                          /* odd: writing */
    for (unsigned i = 0; i < T_WORDS; i++)
        s_tel[i] = t1[i];
    for (unsigned i = 0; i < TEL0_WORDS; i++)
        s_tel[T_WORDS + i] = t0[i];
    s_seq = s_seq + 1;
}

void devcon_publish_eq(unsigned count, int preamp_ddb, const unsigned bands[24])
{
    s_eq_seq = s_eq_seq + 1;
    s_eq[0] = count;
    s_eq[1] = (unsigned) preamp_ddb;
    for (unsigned i = 0; i < 24; i++)
        s_eq[2 + i] = bands[i];
    s_eq_seq = s_eq_seq + 1;
}

int devcon_pop(unsigned c[6])
{
    unsigned r = s_qr;
    if (r == s_qw)
        return 0;
    for (int i = 0; i < 6; i++)
        c[i] = s_q[r % DCQ_LEN][i];
    s_qr = r + 1;
    return 1;
}

unsigned devcon_cmd_count(void)
{
    return s_cmds;
}

static int push(unsigned type, unsigned a, unsigned b, unsigned c, unsigned d, unsigned e)
{
    unsigned w = s_qw;
    if (w - s_qr >= DCQ_LEN)
        return 0;                               /* full: the host retries */
    s_q[w % DCQ_LEN][0] = type;
    s_q[w % DCQ_LEN][1] = a;
    s_q[w % DCQ_LEN][2] = b;
    s_q[w % DCQ_LEN][3] = c;
    s_q[w % DCQ_LEN][4] = d;
    s_q[w % DCQ_LEN][5] = e;
    s_qw = w + 1;
    s_cmds = s_cmds + 1;
    return 1;
}

/* copy a consistent snapshot of the telemetry into little-endian bytes */
static unsigned snapshot(unsigned char *out, unsigned max)
{
    unsigned n = (T_WORDS + TEL0_WORDS) * 4;
    unsigned s1, s2, tries = 0;
    if (n > max) n = max;
    do
    {
        s1 = s_seq;
        for (unsigned i = 0; i < n / 4; i++)
        {
            unsigned v = s_tel[i];
            out[4 * i] = v; out[4 * i + 1] = v >> 8; out[4 * i + 2] = v >> 16; out[4 * i + 3] = v >> 24;
        }
        s2 = s_seq;
    } while (((s1 & 1) || s1 != s2) && ++tries < 8);
    return n;
}

/* the parsing is kept apart from the USB calls so the tests can drive it */
int devcon_handle(unsigned dir_in, unsigned req, unsigned wvalue, unsigned windex,
                  const unsigned char *data, unsigned dlen, unsigned char *reply, unsigned *rlen)
{
    *rlen = 0;
    if (dir_in)
    {
        switch (req)
        {
            case DC_GET_INFO:
            {
                unsigned v[5] = {DEVCON_MAGIC, FW_VERSION_WORD, DEVCON_PROTOCOL, T_WORDS, TEL0_WORDS};
                for (int i = 0; i < 5; i++)
                {
                    reply[4 * i] = v[i]; reply[4 * i + 1] = v[i] >> 8;
                    reply[4 * i + 2] = v[i] >> 16; reply[4 * i + 3] = v[i] >> 24;
                }
                *rlen = 20;
                return 1;
            }
            case DC_GET_TELEMETRY:
                *rlen = snapshot(reply, 4 * (T_WORDS + TEL0_WORDS));
                return 1;
            case DC_GET_EQ:
            {
                unsigned s1, s2, tries = 0;
                do
                {
                    s1 = s_eq_seq;
                    for (unsigned i = 0; i < 26; i++)
                    {
                        unsigned v = s_eq[i];
                        reply[4 * i] = v; reply[4 * i + 1] = v >> 8;
                        reply[4 * i + 2] = v >> 16; reply[4 * i + 3] = v >> 24;
                    }
                    s2 = s_eq_seq;
                } while (((s1 & 1) || s1 != s2) && ++tries < 8);
                *rlen = 26 * 4;
                return 1;
            }
            default:
                return 0;
        }
    }
    switch (req)
    {
        case DC_SET_PARAM:
            return push(DCQ_PARAM, wvalue, (unsigned)(int)(short) windex, 0, 0, 0) ? 1 : -1;
        case DC_SET_BAND:
            if (dlen < 8)
                return -1;
            return push(DCQ_BAND, data[0], data[1], data[2] | (data[3] << 8),
                        (unsigned)(int)(short)(data[4] | (data[5] << 8)), data[6] | (data[7] << 8)) ? 1 : -1;
        case DC_ACTION:
            return push(DCQ_ACTION, wvalue, 0, 0, 0, 0) ? 1 : -1;
        default:
            return 0;
    }
}

#if defined(__xcore__) && DEVCON_ENABLE
#include "xud_device.h"
#include "vendorrequests.h"

/* XUD_DoGetRequest() and XUD_GetBuffer() want word-aligned buffers */
static unsigned char s_reply[4 * (T_WORDS + TEL0_WORDS) + 8] __attribute__((aligned(4)));
static unsigned char s_data[64] __attribute__((aligned(4)));

int VendorRequests(XUD_ep ep0_out, XUD_ep ep0_in, USB_SetupPacket_t *sp)
{
    unsigned rlen = 0, dlen = 0;
    int r;

    if (sp->bmRequestType.Type != USB_BM_REQTYPE_TYPE_VENDOR
        || sp->bmRequestType.Recipient != USB_BM_REQTYPE_RECIP_DEV
        || sp->bRequest < DC_GET_INFO || sp->bRequest > DC_GET_EQ)
        return XUD_RES_ERR;

    if (sp->bmRequestType.Direction == USB_BM_REQTYPE_DIRECTION_D2H)
    {
        r = devcon_handle(1, sp->bRequest, sp->wValue, sp->wIndex, 0, 0, s_reply, &rlen);
        if (r <= 0)
            return XUD_RES_ERR;
        return XUD_DoGetRequest(ep0_out, ep0_in, s_reply, rlen, sp->wLength);
    }

    if (sp->wLength)
    {
        XUD_Result_t res = XUD_GetBuffer(ep0_out, s_data, &dlen);
        if (res != XUD_RES_OKAY)
            return res;
    }
    r = devcon_handle(0, sp->bRequest, sp->wValue, sp->wIndex, s_data, dlen, s_reply, &rlen);
    if (r <= 0)
        return XUD_RES_ERR;                     /* stall: unknown, or the queue is full */
    return XUD_DoSetRequestStatus(ep0_in);
}
#endif
