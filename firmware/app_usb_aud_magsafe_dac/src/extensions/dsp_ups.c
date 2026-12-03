// MagSafe hi-fi DAC, firmware 3.2: the upsampler (see dsp_ups.h).
//
// Timing. At every stream frame k the hub sends the processed frame x[k] tagged with bank k & 1
// and starts playing bank (k - 1) & 1, which the upsampler filled during the previous stream
// frame: one stream frame of latency on top of the filter's own 48 input samples. The upsampler
// has a whole stream frame for its 2 x ratio dot products; if a bank is not finished in time the
// hub plays it anyway and counts a miss (telemetry T_UPS).
//
// Headroom. The filter's overshoot on full-scale material (inter-sample peaks) is up to about
// 3 dB, so the input goes in at half scale and the output is saturated back to 32 bits.
#include <string.h>
#include "board.h"
#include "dsp_internal.h"
#include "dsp_ups.h"
#include "ups_fir.h"

#if defined(__xcore__)
#include "xmath/xmath.h"
#endif

#define F_RESET             (1u << 16)

/* controller -> hub */
static volatile unsigned s_enable = UPSAMPLE_DEFAULT;
static volatile unsigned s_hold = 0;
static volatile unsigned s_restart = 0;
/* hub -> controller */
static volatile unsigned s_ratio = 1;
static volatile unsigned s_usb_fs = 0;
static volatile unsigned s_miss = 0;
/* upsampler -> hub / controller */
static volatile int32_t  s_out[2][UPS_MAX_RATIO][2];
static volatile unsigned s_done = 0, s_done_n = 0;
static volatile unsigned s_ticks = 0;
/* controller only */
static unsigned c_ticks_seen = 0, c_over = 0, c_over_fs = 0;

/* hub only */
static chanend_t s_c_ups;
static volatile int s_registered = 0;
static unsigned h_ratio = 1, h_shift = 0, h_bank = 0, h_rd = 1, h_first = 1, h_sent = 0;
static int32_t  h_acc[2];

/* ---------------------------------------------------------------- settings */
unsigned ups_wanted(unsigned fs)
{
    unsigned target, r;
    if (!s_enable || s_hold || fs == 0 || !s_registered)
        return 1;
    if (fs % 11025 == 0)
        target = UPS_TARGET_441;
    else if (fs % 8000 == 0)
        target = UPS_TARGET_48;
    else
        return 1;
    if (fs >= target || target % fs)
        return 1;
    r = target / fs;
    return (r == 2 || r == 4 || r == 8) ? r : 1;
}

void ups_set_enable(int on)
{
    s_enable = on ? 1 : 0;
    s_hold &= ~UPS_HOLD_OVERLOAD;               /* a new setting gets a new try */
    c_over = 0;
}

int ups_enabled(void)                   { return (int) s_enable; }
unsigned ups_hold_bits(void)            { return s_hold; }
unsigned ups_ratio(void)                { return s_ratio; }
unsigned ups_i2s_fs(void)               { return s_usb_fs * s_ratio; }
unsigned ups_misses(void)               { return s_miss; }
unsigned ups_read_ticks(void)           { return c_ticks_seen; }

void ups_hold(unsigned bits, int on)
{
    if (on)
        s_hold |= bits;
    else
        s_hold &= ~bits;
}

/* every controller tick: the overload guard, then a restart if the ratio should change */
void ups_tick(unsigned fs)
{
    unsigned t = s_ticks;
    s_ticks = 0;
    c_ticks_seen = t;
    if (fs != c_over_fs)
    {
        c_over_fs = fs;
        c_over = 0;
        s_hold &= ~UPS_HOLD_OVERLOAD;
    }
    if (s_ratio > 1 && fs)
    {
        unsigned frame = 100000000u / fs;
        if (t * 100 > frame * DSP_LOAD_LIMIT_PCT)
        {
            if (++c_over >= 2)
                s_hold |= UPS_HOLD_OVERLOAD;
        }
        else
            c_over = 0;
    }
    if (s_usb_fs && ups_wanted(s_usb_fs) != s_ratio)
        s_restart = 1;
}

/* ---------------------------------------------------------------- lib_xua hooks (hub thread) */
unsigned UserUpsRatio(unsigned usbFreq)
{
    unsigned r = ups_wanted(usbFreq);
    s_usb_fs = usbFreq;
    s_ratio = r;
    s_restart = 0;
    return r;
}

unsigned UserUpsRestart(void)
{
    return s_restart;
}

/* once per I2S frame while upsampling, after the frame went out: the next frame to play, and the
 * ADC's samples averaged down (written back at the last frame, just before the USB transfer) */
void UserUpsFrame(unsigned counter, unsigned samplesOut[], unsigned samplesIn[])
{
    unsigned n = counter + 1;
#if MIC_IN
    int32_t a = ((int32_t) samplesIn[0]) >> h_shift, b = ((int32_t) samplesIn[1]) >> h_shift;
    if (counter == 0)
    {
        h_acc[0] = a;
        h_acc[1] = b;
    }
    else
    {
        h_acc[0] += a;
        h_acc[1] += b;
    }
    if (n >= h_ratio)
    {
        samplesIn[0] = (unsigned) h_acc[0];
        samplesIn[1] = (unsigned) h_acc[1];
    }
#else
    (void) samplesIn;
#endif
    if (n < h_ratio)
    {
        samplesOut[0] = (unsigned) s_out[h_rd][n][0];
        samplesOut[1] = (unsigned) s_out[h_rd][n][1];
    }
}

/* ---------------------------------------------------------------- hub side (dsp.c) */
void dsp_ups_register(chanend_t to_ups)
{
    s_c_ups = to_ups;
    s_registered = 1;
}

void ups_hub_init(unsigned usb_fs)
{
    (void) usb_fs;
    h_ratio = s_ratio;
    h_shift = (h_ratio >= 8) ? 3 : (h_ratio >= 4) ? 2 : (h_ratio >= 2) ? 1 : 0;
    h_bank = 0;
    h_rd = 1;
    h_first = 1;
    for (int b = 0; b < 2; b++)
        for (int p = 0; p < UPS_MAX_RATIO; p++)
            s_out[b][p][0] = s_out[b][p][1] = 0;
}

int ups_hub_active(void)
{
    return h_ratio > 1 && s_registered;
}

void ups_hub_frame(int32_t l, int32_t r, unsigned out[2])
{
    unsigned b = h_bank;
    h_rd = b ^ 1;                               /* filled during the last stream frame */
    if (!h_first && s_done != h_rd)
        s_miss = s_miss + 1;
    out[0] = (unsigned) s_out[h_rd][0][0];
    out[1] = (unsigned) s_out[h_rd][0][1];
    s_chan_out_word(s_c_ups, b | (h_ratio << 8) | (h_first ? F_RESET : 0));
    s_chan_out_word(s_c_ups, (uint32_t) l);
    s_chan_out_word(s_c_ups, (uint32_t) r);
    h_first = 0;
    h_bank = b ^ 1;
    h_sent++;
}

/* ---------------------------------------------------------------- the upsampler thread */
static inline int64_t dot(const int32_t *x, const int32_t *h)
{
#if defined(__xcore__)
    return vect_s32_dot(x, h, UPS_TAPS, 0, 0);
#else
    /* the VPU's arithmetic: each product rounded to Q30, then summed */
    int64_t acc = 0;
    for (int k = 0; k < UPS_TAPS; k++)
        acc += ((int64_t) x[k] * h[k] + (1 << 29)) >> 30;
    return acc;
#endif
}

static inline int32_t sat_x2(int64_t v)
{
    v *= 2;
    if (v > INT32_MAX) return INT32_MAX;
    if (v < INT32_MIN) return INT32_MIN;
    return (int32_t) v;
}

void dsp_ups_task(chanend_t c_in)
{
    static int32_t hist[2][2 * UPS_TAPS] DSP_ALIGN8;  /* each sample twice: a window is always contiguous */
    unsigned pos = 0;
    memset(hist, 0, sizeof hist);
    while (1)
    {
        unsigned h = s_chan_in_word(c_in);
        int32_t x0 = (int32_t) s_chan_in_word(c_in);
        int32_t x1 = (int32_t) s_chan_in_word(c_in);
        uint32_t t0 = get_reference_time();
        unsigned bank = h & 1, ratio = (h >> 8) & 0xF, d;
        const int32_t *co;

        if (h & F_RESET)
            memset(hist, 0, sizeof hist);
        pos = pos ? pos - 1 : UPS_TAPS - 1;     /* newest first */
        hist[0][pos] = hist[0][pos + UPS_TAPS] = x0 >> 1;
        hist[1][pos] = hist[1][pos + UPS_TAPS] = x1 >> 1;
        co = (ratio == 8) ? &ups_fir_8[0][0] : (ratio == 4) ? &ups_fir_4[0][0] : &ups_fir_2[0][0];
        if (ratio > UPS_MAX_RATIO)
            ratio = UPS_MAX_RATIO;
        for (unsigned p = 0; p < ratio; p++, co += UPS_TAPS)
        {
            s_out[bank][p][0] = sat_x2(dot(&hist[0][pos], co));
            s_out[bank][p][1] = sat_x2(dot(&hist[1][pos], co));
        }
        s_done = bank;
        s_done_n = s_done_n + 1;
        d = get_reference_time() - t0;
        if (d > s_ticks)
            s_ticks = d;
    }
}

#if !defined(__xcore__)
/* host tests: wait for the upsampler to catch up (on the chip the I2S timing does this) */
#include <sched.h>
void ups_test_sync(void)
{
    while (s_done_n != h_sent)
        sched_yield();
}
#endif

#if defined(__xcore__)
void dsp_ups_start(void)
{
    streaming_channel_t ch = s_chan_alloc();
    dsp_ups_register(ch.end_a);
    dsp_ups_task(ch.end_b);
}
#endif
