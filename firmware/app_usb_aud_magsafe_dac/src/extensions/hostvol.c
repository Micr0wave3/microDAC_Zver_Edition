// MagSafe hi-fi DAC, firmware 2.5: the phone's volume, read on tile 0 for the DAC.
//
// With XUA_OUT_VOLUME_IN_MIXER set and no mixer (xua_conf.h), lib_xua keeps answering the host's
// USB Audio volume and mute requests but no longer scales the samples. The values stay in its
// endpoint-0 globals on tile 0 (xua_endpoint0.c): 8.8 fixed-point dB, index 0 = master, 1..n =
// channels. The board controller polls them every 5 ms and sends changes to tile 1.
#include "xua_conf.h"
#include "hostvol.h"

#ifndef NUM_USB_CHAN_OUT
#define NUM_USB_CHAN_OUT (2)
#endif

#if defined(__xcore__)
extern int volsOut[];
extern unsigned int mutesOut[];
#define VOLS(i)     (volsOut[i])
#define MUTES(i)    (mutesOut[i])
#else
int g_test_vols[NUM_USB_CHAN_OUT + 1];
unsigned g_test_mutes[NUM_USB_CHAN_OUT + 1];
#define VOLS(i)     (g_test_vols[i])
#define MUTES(i)    (g_test_mutes[i])
#endif

static unsigned s_last[3] = {0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu};

/* 8.8 dB (sign-extended 16-bit; -32768 is lib_xua's "minus infinity") -> 0.5 dB attenuation */
static unsigned atten_half(int db8)
{
    int h;
    if (db8 <= -32767)
        return 254;
    if (db8 >= 0)
        return 0;
    h = (-db8 + 64) / 128;
    return (h > 254) ? 254 : (unsigned) h;
}

int hostvol_poll(unsigned v[3])
{
    int master = VOLS(0);
    unsigned m = MUTES(0) ? 1 : 0;
    for (int c = 0; c < 2; c++)
    {
        int ch = VOLS(1 + c);
        int sum;
        if (master <= -32767 || ch <= -32767)
            sum = -32768;
        else
            sum = master + ch;
        v[c] = atten_half(sum);
        if (MUTES(1 + c))
            m = 1;
    }
    v[2] = m;
    if (v[0] != s_last[0] || v[1] != s_last[1] || v[2] != s_last[2])
    {
        s_last[0] = v[0];
        s_last[1] = v[1];
        s_last[2] = v[2];
        return 1;
    }
    return 0;
}
