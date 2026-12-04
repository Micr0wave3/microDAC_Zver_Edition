// Host stand-ins (see host_shim.h). Test builds only.
#include <pthread.h>
#include <sched.h>
#include <time.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include "host_shim.h"

/* ---------------------------------------------------------------- channels
 * End 2k and end 2k+1 form one channel; a word sent on one end lands in the other end's queue.
 * Each queue holds one word, so a sender blocks until the receiver takes it: stricter than the
 * xcore's channel buffering, which makes pipeline ordering mistakes show up as hangs. A waiting
 * end spins (yielding) for a while before it sleeps: the pipeline hands a word on several times a
 * frame, and on a small machine the sleep-and-wake is what the audio tests would wait for. */
#define MAX_ENDS        (32)
#define QCAP            (1)
#define SPINS           (2000)

typedef struct {
    pthread_mutex_t m;
    pthread_cond_t  cv;
    uint32_t        buf[QCAP];
    unsigned        n, r;
} q_t;

static q_t s_q[MAX_ENDS];
static unsigned s_next_end = 0;

void shim_chan_pair(chanend_t *a, chanend_t *b)
{
    unsigned k = s_next_end;
    s_next_end += 2;
    for (unsigned i = k; i < k + 2; i++)
    {
        pthread_mutex_init(&s_q[i].m, 0);
        pthread_cond_init(&s_q[i].cv, 0);
        s_q[i].n = s_q[i].r = 0;
    }
    *a = k;
    *b = k + 1;
}

void s_chan_out_word(chanend_t c, uint32_t w)
{
    q_t *q = &s_q[c ^ 1];
    for (int i = 0; i < SPINS && __atomic_load_n(&q->n, __ATOMIC_ACQUIRE) == QCAP; i++)
        sched_yield();
    pthread_mutex_lock(&q->m);
    while (q->n == QCAP)
        pthread_cond_wait(&q->cv, &q->m);
    q->buf[(q->r + q->n) % QCAP] = w;
    q->n++;
    pthread_cond_broadcast(&q->cv);
    pthread_mutex_unlock(&q->m);
}

uint32_t s_chan_in_word(chanend_t c)
{
    q_t *q = &s_q[c];
    uint32_t w;
    for (int i = 0; i < SPINS && __atomic_load_n(&q->n, __ATOMIC_ACQUIRE) == 0; i++)
        sched_yield();
    pthread_mutex_lock(&q->m);
    while (q->n == 0)
        pthread_cond_wait(&q->cv, &q->m);
    w = q->buf[q->r];
    q->r = (q->r + 1) % QCAP;
    q->n--;
    pthread_cond_broadcast(&q->cv);
    pthread_mutex_unlock(&q->m);
    return w;
}

/* ---------------------------------------------------------------- timers (100 MHz) */
uint32_t get_reference_time(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t) ts.tv_sec * 100000000u + (uint64_t) ts.tv_nsec / 10u);
}

hwtimer_t hwtimer_alloc(void) { return 1; }
uint32_t hwtimer_get_time(hwtimer_t t) { (void) t; return get_reference_time(); }

uint32_t hwtimer_wait_until(hwtimer_t t, uint32_t until)
{
    (void) t;
    while ((int32_t)(until - get_reference_time()) > 0)
        usleep(200);
    return get_reference_time();
}

/* ---------------------------------------------------------------- lib_audio_dsp assembly, in C
 * adsp_biquad (biquad.S): state = x[n-1] x[n-2] . y[n-1] y[n-2]; the VPU rounds each product
 * (>> 30) and the result is stored unshifted, then returned << lsh. */
int32_t adsp_biquad(int32_t new_sample, q2_30 coeffs[5], int32_t state[8], left_shift_t lsh)
{
    int64_t acc = 0;
    int32_t s[5];
    s[0] = new_sample;
    s[1] = state[0];
    s[2] = state[1];
    s[3] = state[3];
    s[4] = state[4];
    for (int i = 0; i < 5; i++)
        acc += ((int64_t) coeffs[i] * s[i] + (1 << 29)) >> 30;
    state[1] = state[0];
    state[0] = new_sample;
    state[4] = state[3];
    state[3] = (int32_t) acc;
    return (int32_t)((uint32_t)(int32_t) acc << lsh);
}

static int32_t ema(int32_t x, int32_t y, int32_t alpha)
{
    int64_t v = (int64_t) x + ((((int64_t) alpha * ((int64_t) y - x)) + (1ll << 30)) >> 31);
    if (v > INT32_MAX) v = INT32_MAX;
    if (v < INT32_MIN) v = INT32_MIN;
    return (int32_t) v;
}

void adsp_env_detector_peak(env_detector_t *e, int32_t x)
{
    int32_t mag = (x < 0) ? (x == INT32_MIN ? INT32_MAX : -x) : x;
    int32_t a = (mag > e->envelope) ? e->attack_alpha : e->release_alpha;
    e->envelope = ema(e->envelope, mag, a);
}

void adsp_env_detector_rms(env_detector_t *e, int32_t x)
{
    int64_t acc = ((int64_t) x * x + (1 << 26)) >> 27;
    int32_t mag = (acc > INT32_MAX) ? INT32_MAX : (int32_t) acc;
    int32_t a = (mag > e->envelope) ? e->attack_alpha : e->release_alpha;
    e->envelope = ema(e->envelope, mag, a);
}

static int32_t gain_q31(int32_t x, int32_t g)
{
    return (int32_t)(((int64_t) x * g + (1ll << 30)) >> 31);
}

static int32_t div_q31(int32_t num, int32_t den)
{
    int64_t g = ((int64_t) num << 31) / (den ? den : 1);
    return (g > INT32_MAX) ? INT32_MAX : (int32_t) g;
}

int32_t adsp_limiter_peak(limiter_t *lim, int32_t x)
{
    int32_t env, ng = INT32_MAX, a;
    adsp_env_detector_peak(&lim->env_det, x);
    env = lim->env_det.envelope ? lim->env_det.envelope : 1;
    if (lim->threshold < env)
        ng = div_q31(lim->threshold, env);
    a = (lim->gain > ng) ? lim->env_det.attack_alpha : lim->env_det.release_alpha;
    lim->gain = ema(lim->gain, ng, a);
    return gain_q31(x, lim->gain);
}

int32_t adsp_limiter_rms(limiter_t *lim, int32_t x)
{
    int32_t env, ng = INT32_MAX, a;
    adsp_env_detector_rms(&lim->env_det, x);
    env = lim->env_det.envelope ? lim->env_det.envelope : 1;
    if (lim->threshold < env)
    {
        double r = (double) lim->threshold / (double) env;
        ng = (int32_t)(sqrt(r) * 2147483647.0);
    }
    a = (lim->gain > ng) ? lim->env_det.attack_alpha : lim->env_det.release_alpha;
    lim->gain = ema(lim->gain, ng, a);
    return gain_q31(x, lim->gain);
}

void adsp_compressor_rms_sidechain_stereo(compressor_stereo_t *c, int32_t out[2], int32_t l, int32_t r,
                                          int32_t dl, int32_t dr)
{
    int32_t env, ng = INT32_MAX, a;
    adsp_env_detector_rms(&c->env_det_l, dl);
    adsp_env_detector_rms(&c->env_det_r, dr);
    env = (c->env_det_l.envelope > c->env_det_r.envelope) ? c->env_det_l.envelope : c->env_det_r.envelope;
    if (env < 1) env = 1;
    if (c->slope > 0 && c->threshold < env)
    {
        double g = pow((double) c->threshold / (double) env, c->slope);
        ng = (g >= 1.0) ? INT32_MAX : (int32_t)(g * 2147483647.0);
    }
    a = (c->gain > ng) ? c->env_det_l.attack_alpha : c->env_det_l.release_alpha;
    c->gain = ema(c->gain, ng, a);
    out[0] = gain_q31(l, c->gain);
    out[1] = gain_q31(r, c->gain);
}

/* lib_xcore_math itself (f32_sin, the float FFT ...) comes from its reference C build (run_tests.sh) */
