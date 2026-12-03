// MagSafe hi-fi DAC, firmware 3.2: the self-measurement sequence (see meas.h). Runs in the DAC
// controller task, every tick; the captures and the sine fits run on the analyser core (dsp.c).
#include <string.h>
#include <math.h>
#include "board.h"
#include "dsp.h"
#include "meas.h"

#define GEN_START_DBFS          (-6.0f)
#define GAIN_START_DB           (12)
#define TARGET_DBFS             (-12.0f)
#define SETTLE_MS               (100)
#define SETTLE_FIRST_MS         (400)       /* the mic coupling and a gain step settle */
#define STEP_TIMEOUT_MS         (2000)
#define PREP_TIMEOUT_MS         (5000)
#define NA                      (-32768)

const unsigned short meas_freq[MEAS_NF] = {
    20, 25, 31, 40, 50, 63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800, 1000, 1250, 1600,
    2000, 2500, 3150, 4000, 5000, 6300, 8000, 10000, 12500, 16000, 20000
};
#define IDX_1K                  (17)

static int      s_state = MS_IDLE, s_err = ME_NONE;
static unsigned s_seq = 0, s_opts = 0, s_fs = 0;
static unsigned s_ms = 0, s_wait = 0, s_idx = 0, s_tries = 0, s_cap_seq = 0;
static int      s_capturing = 0;
static int      s_gain = GAIN_START_DB;
static float    s_gen_db = GEN_START_DBFS;
static float    s_amp1k[2];
static int16_t  s_fr[2][MEAS_NF], s_thdn[2][MEAS_NF];
static int      s_lvl1k[2], s_thd1k[2], s_noise, s_bal;
static unsigned s_progress = 0;

static int clamp16(float v)
{
    int i = (int)(v + (v >= 0.0f ? 0.5f : -0.5f));
    return (i > 32767) ? 32767 : (i < -32767) ? -32767 : i;
}

static float db20(float v)
{
    return (v > 1e-12f) ? 20.0f * log10f(v) : -240.0f;
}

void meas_init(void)
{
    s_state = MS_IDLE;
    s_err = ME_NONE;
    s_capturing = 0;
    for (int c = 0; c < 2; c++)
        for (int i = 0; i < MEAS_NF; i++)
            s_fr[c][i] = s_thdn[c][i] = NA;
    s_lvl1k[0] = s_lvl1k[1] = s_thd1k[0] = s_thd1k[1] = s_noise = s_bal = NA;
}

void meas_start(unsigned opts)
{
    meas_init();
    s_opts = opts;
    s_state = MS_PREP;
    s_ms = 0;
    s_wait = 0;
    s_idx = 0;
    s_tries = 0;
    s_gain = GAIN_START_DB;
    s_gen_db = GEN_START_DBFS;
    s_progress = 0;
}

void meas_abort(void)
{
    if (s_state != MS_IDLE && s_state != MS_DONE && s_state != MS_FAILED)
    {
        s_state = MS_FAILED;
        s_err = ME_ABORTED;
        s_seq++;
    }
}

int meas_active(void)
{
    return s_state != MS_IDLE && s_state != MS_DONE && s_state != MS_FAILED;
}

static void fail(int e)
{
    s_state = MS_FAILED;
    s_err = e;
    s_capturing = 0;
    s_seq++;
}

/* samples to fit at frequency f: 6 periods, 4096 - 8192 (all 8192 at 1 kHz, for THD+N) */
static unsigned cap_len(unsigned f, unsigned fs)
{
    unsigned n = (f && fs) ? 6 * fs / f : 8192;
    if (f == 1000) n = 8192;
    if (n < 4096) n = 4096;
    if (n > 8192) n = 8192;
    return n;
}

/* start a capture once the settle time is over; 1 when a result came back */
static int step(unsigned ms, unsigned f, unsigned settle, dsp_meas_t *r)
{
    s_ms += ms;
    if (!s_capturing)
    {
        if (s_ms < settle)
            return 0;
        s_cap_seq = dsp_meas_capture(cap_len(f, s_fs));
        s_capturing = 1;
        s_ms = 0;
        return 0;
    }
    if (dsp_meas_result(r) && r->seq == s_cap_seq)
    {
        s_capturing = 0;
        s_ms = 0;
        return 1;
    }
    if (s_ms > STEP_TIMEOUT_MS)
        fail(ME_TIMEOUT);
    return 0;
}

void meas_tick(unsigned ms, unsigned fs, int mic_line, int ready, meas_out_t *o)
{
    dsp_meas_t r;
    unsigned ch = (s_state == MS_RIGHT) ? 2 : 1;
    o->finished = 0;
    o->gen_on = 0;
    o->freq = 1000.0f;
    o->level_dbfs = s_gen_db;
    o->ch = 1;
    o->mic_gain_db = -1;
    if (!meas_active())
        return;

    switch (s_state)
    {
        case MS_PREP:
            s_ms += ms;
            if (fs == 0)
            {
                fail(ME_NO_STREAM);
                break;
            }
            if (!mic_line && !(s_opts & MO_FORCE))
            {
                fail(ME_NO_PLUG);
                break;
            }
            if (ready)
            {
                s_fs = fs;
                s_state = MS_RANGE;
                s_ms = 0;
                s_tries = 0;
            }
            else if (s_ms > PREP_TIMEOUT_MS)
                fail(ME_TIMEOUT);
            break;

        case MS_RANGE:
            if (step(ms, 1000, SETTLE_FIRST_MS, &r))
            {
                float lv = db20(r.amp);
                if (lv > TARGET_DBFS - 3.0f && lv < TARGET_DBFS + 3.0f)
                {
                    s_state = MS_LEFT;
                    s_idx = 0;
                    break;
                }
                if (++s_tries > 6)
                {
                    fail(lv < TARGET_DBFS ? ME_NO_SIGNAL : ME_TOO_HOT);
                    break;
                }
                if (lv < -80.0f && s_gain >= 42)
                {
                    fail(ME_NO_SIGNAL);
                    break;
                }
                {
                    int want = s_gain + (int)(TARGET_DBFS - lv + (TARGET_DBFS > lv ? 0.5f : -0.5f));
                    if (lv < -80.0f)
                        want = s_gain + 24;
                    if (want > 42) want = 42;
                    if (want < 0)
                    {
                        /* even at 0 dB too hot: turn the generator down instead */
                        s_gen_db += (float) want;
                        if (s_gen_db < -40.0f)
                        {
                            fail(ME_TOO_HOT);
                            break;
                        }
                        want = 0;
                    }
                    s_gain = want;
                }
            }
            break;

        case MS_LEFT:
        case MS_RIGHT:
        {
            unsigned f = meas_freq[s_idx];
            int c = (s_state == MS_RIGHT) ? 1 : 0;
            if (f > fs * 45 / 100)
            {
                s_fr[c][s_idx] = s_thdn[c][s_idx] = NA;     /* above the band at this rate */
                r.amp = 0.0f;
            }
            else if (!step(ms, f, (s_idx == 0) ? SETTLE_FIRST_MS : SETTLE_MS, &r))
                break;
            else
            {
                float thdn = (r.amp > 1e-9f) ? db20(r.resid_rms * 1.41421356f / r.amp) : 0.0f;
                s_thdn[c][s_idx] = (int16_t) clamp16(100.0f * thdn);
                s_fr[c][s_idx] = (int16_t) clamp16(100.0f * db20(r.amp));   /* absolute for now */
                if (s_idx == IDX_1K)
                {
                    s_amp1k[c] = r.amp;
                    s_lvl1k[c] = clamp16(100.0f * db20(r.amp));
                    s_thd1k[c] = clamp16(100.0f * thdn);
                }
            }
            if (++s_idx >= MEAS_NF)
            {
                /* relative to 1 kHz */
                for (int i = 0; i < MEAS_NF; i++)
                    if (s_fr[c][i] != NA && s_lvl1k[c] != NA)
                        s_fr[c][i] = (int16_t) clamp16((float) s_fr[c][i] - (float) s_lvl1k[c]);
                s_idx = 0;
                s_ms = 0;
                s_state = (s_state == MS_LEFT) ? MS_RIGHT : MS_NOISE;
                if (s_state == MS_NOISE && s_amp1k[0] > 0.0f && s_amp1k[1] > 0.0f)
                    s_bal = clamp16(100.0f * db20(s_amp1k[1] / s_amp1k[0]));
            }
            break;
        }

        case MS_NOISE:
            if (step(ms, 1000, SETTLE_FIRST_MS, &r))
            {
                s_noise = clamp16(100.0f * db20(r.resid_rms * 1.41421356f));    /* sine-referenced dBFS */
                s_state = MS_DONE;
                s_seq++;
                o->finished = 1;
            }
            break;

        default:
            break;
    }

    /* what the generator and the mic gain should be doing now */
    if (s_state == MS_FAILED)
    {
        o->finished = 1;
        return;
    }
    ch = (s_state == MS_RIGHT) ? 2 : 1;
    o->mic_gain_db = s_gain;
    o->gen_on = 1;
    o->ch = ch;
    o->level_dbfs = (s_state == MS_NOISE) ? -120.0f : s_gen_db;
    o->freq = (s_state == MS_LEFT || s_state == MS_RIGHT) ? (float) meas_freq[s_idx < MEAS_NF ? s_idx : 0] : 1000.0f;
    {
        unsigned done = (s_state == MS_LEFT) ? s_idx : (s_state == MS_RIGHT) ? MEAS_NF + s_idx
                      : (s_state == MS_NOISE || s_state == MS_DONE) ? 2 * MEAS_NF : 0;
        s_progress = (s_state == MS_DONE) ? 100 : done * 100 / (2 * MEAS_NF + 1);
    }
}

unsigned meas_status_word(void)
{
    return (unsigned) s_state | (s_progress << 8) | ((s_seq & 0xFFFF) << 16);
}

static unsigned pair(int a, int b)
{
    return ((unsigned) a & 0xFFFF) | (((unsigned) b & 0xFFFF) << 16);
}

unsigned meas_block(unsigned d[], unsigned n)
{
    unsigned b[MEAS_BLOCK_WORDS];
    memset(b, 0, sizeof b);
    b[0] = (unsigned) s_state | ((unsigned) s_err << 8) | ((s_seq & 0xFFFF) << 16);
    b[1] = s_fs;
    b[2] = (unsigned) s_gain | (((unsigned)(int) s_gen_db & 0xFF) << 8) | (MEAS_NF << 16) | (s_progress << 24);
    b[3] = pair(s_lvl1k[0], s_lvl1k[1]);
    b[4] = pair(s_thd1k[0], s_thd1k[1]);
    b[5] = pair(s_noise, 0);
    b[6] = pair(s_bal, 0);
    for (int i = 0; i < MEAS_NF; i += 2)
    {
        int j = i + 1;
        b[8 + i / 2]  = pair(s_fr[0][i], j < MEAS_NF ? s_fr[0][j] : NA);
        b[24 + i / 2] = pair(s_fr[1][i], j < MEAS_NF ? s_fr[1][j] : NA);
        b[40 + i / 2] = pair(s_thdn[0][i], j < MEAS_NF ? s_thdn[0][j] : NA);
        b[56 + i / 2] = pair(s_thdn[1][i], j < MEAS_NF ? s_thdn[1][j] : NA);
    }
    for (unsigned i = 0; i < n && i < MEAS_BLOCK_WORDS; i++)
        d[i] = b[i];
    return MEAS_BLOCK_WORDS;
}
