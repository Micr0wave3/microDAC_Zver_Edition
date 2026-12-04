// MagSafe hi-fi DAC, firmware 3.4: the mic's noise suppressor (see ns.h).
#include <string.h>
#include <stdint.h>
#include "board.h"
#include "ns.h"

#if NS_ENABLE
#include "rnnoise/rnnoise.h"

#define FMASK           (NS_FIFO - 1)
#define FRAME_TICKS     (1000000u)          /* 10 ms of 100 MHz reference ticks */

/* the one RNNoise state (its size is only known to denoise.c: rnnoise_get_size() is checked) */
static double            s_st_mem[3000];
static DenoiseState     *s_st = (DenoiseState *) s_st_mem;

/* FIFOs between the interrupt and the loop */
static volatile int32_t  s_in[NS_FIFO], s_out[NS_FIFO];
static volatile unsigned s_iw = 0, s_ir = 0, s_ow = 0, s_or = 0;
static volatile unsigned s_under = 0, s_under_streak = 0;
/* control (board controller -> thread) */
static volatile unsigned s_req = 0, s_ack = 0;
static volatile int      s_want = 0, s_ready = 0, s_over = 0;
static volatile unsigned s_load_pct = 0, s_vad_pct = 0;
static unsigned          s_under_chk = 0, s_frames_chk = 0, s_frames = 0;

static inline int32_t sat_q31(float v)
{
    float s = v * 65536.0f;                     /* int16 scale -> Q31 */
    if (s >= 2147483520.0f) return INT32_MAX;
    if (s <= -2147483648.0f) return INT32_MIN;
    return (int32_t) s;
}

uint32_t ns_isr_word(uint32_t in)
{
    unsigned w = s_iw;
    int32_t o;
    s_in[w & FMASK] = (int32_t) in;
    s_iw = w + 1;
    if (!s_ready || s_over)
        return in;                              /* not running: straight through */
    if (s_or != s_ow)
    {
        o = s_out[s_or & FMASK];
        s_or = s_or + 1;
        s_under_streak = 0;
    }
    else
    {
        o = 0;                                  /* the frames fell behind */
        if (s_under_streak++ == 0)
            s_under = s_under + 1;
    }
    return (uint32_t) o;
}

static void restart(void)
{
    s_ready = 0;
    if (sizeof s_st_mem < (unsigned) rnnoise_get_size() || rnnoise_init(s_st, 0) != 0)
    {
        s_over = 1;                             /* can't happen with the built-in model */
        return;
    }
    s_ir = s_iw;
    s_or = s_ow;
    for (unsigned i = 0; i < NS_PREFILL; i++)
        s_out[(s_ow + i) & FMASK] = 0;
    s_ow = s_ow + NS_PREFILL;
    s_under_streak = 0;
    s_under_chk = s_under;
    s_frames_chk = s_frames;
    s_over = 0;
    s_ready = 1;
}

int ns_poll(void)
{
    float x[NS_FRAME], y[NS_FRAME], vad;
    unsigned r, t0, dt;

    if (s_req != s_ack)
    {
        unsigned q = s_req;
        if (s_want)
            restart();
        else
            s_ready = 0;
        s_ack = q;
    }
    if (!s_ready || s_over)
    {
        s_ir = s_iw;                            /* nothing kept while it isn't running */
        return 0;
    }
    r = s_ir;
    if (s_iw - r < NS_FRAME)
        return 0;
    if (s_iw - r > NS_FIFO - NS_FRAME)
    {
        s_over = 1;                             /* the input ran away from us */
        return 0;
    }
    t0 = get_reference_time();
    for (unsigned i = 0; i < NS_FRAME; i++)
        x[i] = (float) s_in[(r + i) & FMASK] * (1.0f / 65536.0f);     /* Q31 -> int16 scale */
    s_ir = r + NS_FRAME;
    vad = rnnoise_process_frame(s_st, y, x);
    for (unsigned i = 0; i < NS_FRAME; i++)
        s_out[(s_ow + i) & FMASK] = sat_q31(y[i]);
    s_ow = s_ow + NS_FRAME;
    dt = get_reference_time() - t0;
    s_load_pct = (dt / (FRAME_TICKS / 100u) > 255) ? 255 : dt / (FRAME_TICKS / 100u);
    s_vad_pct = (unsigned)(vad * 100.0f + 0.5f);
    /* every second of frames: two or more runs dry, and it stops until the next start */
    if (++s_frames - s_frames_chk >= 100)
    {
        if (s_under - s_under_chk >= 2)
            s_over = 1;
        s_under_chk = s_under;
        s_frames_chk = s_frames;
    }
    return 1;
}

void ns_request(int on)
{
    s_want = on ? 1 : 0;
    if (!on)
        s_ready = 0;                            /* the interrupt passes samples through at once */
    s_req = s_req + 1;
}

int ns_ready(void)      { return s_ready && !s_over && s_ack == s_req; }
int ns_overloaded(void) { return s_over; }

unsigned ns_status_word(int enabled, int route)
{
    unsigned u = s_under;
    return (enabled ? 1u : 0u) | (route ? 2u : 0u) | (s_ready ? 4u : 0u) | (s_over ? 8u : 0u)
         | ((s_load_pct & 0xFF) << 8) | ((s_vad_pct & 0xFF) << 16) | ((u > 255 ? 255 : u) << 24);
}

#else   /* NS_ENABLE 0: no suppressor; the board controller never asks for it */
void ns_request(int on)     { (void) on; }
int ns_ready(void)          { return 0; }
int ns_overloaded(void)     { return 0; }
unsigned ns_status_word(int enabled, int route)
{
    (void) enabled; (void) route;
    return NS_ST_ABSENT;
}
#endif

#if defined(__xcore__)
/* lib_xua (endpoint 0): the alternate setting of the audio input interface, 0 = not streaming */
extern unsigned g_curStreamAlt_In;

int ns_call_active(void)
{
    return g_curStreamAlt_In != 0;
}

#if NS_ENABLE
#include <xcore/interrupt.h>
#include <xcore/interrupt_wrappers.h>
#include <xcore/triggerable.h>
#include <xcore/hwtimer.h>

static chanend_t s_c;

DEFINE_INTERRUPT_CALLBACK(ns_isr_grp, ns_isr, arg)
{
    uint32_t in;
    (void) arg;
    in = s_chan_in_word(s_c);
    s_chan_out_word(s_c, ns_isr_word(in));
}

DEFINE_INTERRUPT_PERMITTED(ns_isr_grp, void, ns_loop, chanend_t c)
{
    hwtimer_t t = hwtimer_alloc();
    s_c = c;
    triggerable_setup_interrupt_callback(c, NULL, INTERRUPT_CALLBACK(ns_isr));
    triggerable_enable_trigger(c);
    interrupt_unmask_all();
    while (1)
    {
        if (!ns_poll())
            (void) hwtimer_wait_until(t, hwtimer_get_time(t) + 20000);    /* 200 us */
    }
}

void ns_task(chanend_t c)
{
    INTERRUPT_PERMITTED(ns_loop)(c);
}
#endif  /* NS_ENABLE */

#else
/* host tests */
unsigned g_ns_call_active = 0;

int ns_call_active(void)
{
    return g_ns_call_active != 0;
}

void ns_task(chanend_t c)
{
    (void) c;
}
#endif
