// Host tests for the firmware's C modules (run_tests.sh builds and runs this). The DSP cores run
// as pthreads joined by channel stand-ins, so the hub, the pipeline, the DAC policy and the
// analyser are exercised together, frame by frame, the way the audio thread drives them.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <pthread.h>
#include "board.h"
#include "profile.h"
#include "dsp.h"
#include "dac_logic.h"
#include "buttons.h"
#include "hid_buttons.h"
#include "settings_store.h"
#include "devcon.h"
#include "hostvol.h"
#include "display.h"
#include "headset.h"
#include <unistd.h>
#include "host_shim.h"

void UserBufferManagementInit(unsigned sampFreq);
void UserBufferManagement(unsigned sampsFromUsbToAudio[], unsigned sampsFromAudioToUsb[]);
extern int g_test_vols[];
extern unsigned g_test_mutes[];
extern int g_sim_flash_inited, g_sim_fail_writes;

static int s_fail = 0, s_pass = 0;
#define CHECK(c, ...) do { if (c) s_pass++; else { s_fail++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---------------------------------------------------------------- profile */
static void test_profile(void)
{
    profile_t a, b;
    unsigned w[4];
    uint8_t by[16];
    profile_default(&a);
    a.ohm = 32; a.trim = 7; a.eq = 3; a.xfeed = 2; a.loud = 1; a.balance = -5;
    a.flags = PF_LIMIT | PF_MONO; a.filter = 1; a.sens = 118; a.lim_db = 100; a.agc_db = 80; a.age = 99;
    profile_pack(&a, w);
    profile_unpack(&b, w);
    CHECK(memcmp(&a, &b, sizeof a) == 0, "pack/unpack");
    profile_to_bytes(&a, by);
    memset(&b, 0, sizeof b);
    CHECK(profile_from_bytes(&b, by) && memcmp(&a, &b, sizeof a) == 0, "bytes");
    memset(by, 0, sizeof by);
    CHECK(!profile_from_bytes(&b, by), "empty bytes rejected");
    CHECK(profile_ohm_match(32, 33) && !profile_ohm_match(32, 34), "ohm 32");
    CHECK(profile_ohm_match(300, 311) && !profile_ohm_match(300, 313), "ohm 300");
    CHECK(!profile_ohm_match(0, 0), "ohm 0");
}

/* ---------------------------------------------------------------- buttons */
static unsigned bcmd, bwent, bcue[5];
static void hold(unsigned raw, unsigned ms)
{
    unsigned o[BTN_OUT_N];
    for (unsigned t = 0; t < ms; t += BTN_POLL_MS)
    {
        btn_step(raw, o);
        if (o[BTN_OUT_CMD]) bcmd = o[BTN_OUT_CMD];
        bwent |= o[BTN_OUT_WENT];
        if (o[BTN_OUT_CUE] && o[BTN_OUT_CUE] <= 4) bcue[o[BTN_OUT_CUE]]++;
    }
}

static void test_buttons(void)
{
    const unsigned PLAY = 1u << HID_BIT_PLAY, VU = 1u << HID_BIT_VOLUP, NX = 1u << HID_BIT_NEXT;
    struct { unsigned ms; unsigned cmd; unsigned went; } c[] = {
        {100, 0, 1u << HID_BIT_PLAY}, {1500, CMD_XFEED_CYCLE, 0}, {3000, CMD_LOUD_TOGGLE, 0},
        {6000, CMD_COMP_TOGGLE, 0}, {11000, CMD_DOSE_RESET, 0},
    };
    btn_init();
    for (unsigned i = 0; i < sizeof c / sizeof c[0]; i++)
    {
        bcmd = bwent = 0;
        memset(bcue, 0, sizeof bcue);
        hold(PLAY, c[i].ms);
        hold(0, 100);
        CHECK(bcmd == c[i].cmd && bwent == c[i].went, "hold %u ms: cmd %u went %u", c[i].ms, bcmd, bwent);
    }
    CHECK(bcue[1] == 1 && bcue[2] == 1 && bcue[3] == 1 && bcue[4] == 1, "cues during the 11 s hold");
    /* PLAY, then VOL+ after 400 ms: trim, no Play/Pause, no VOL+ to the phone */
    bcmd = bwent = 0;
    hold(PLAY, 400);
    hold(PLAY | VU, 100);
    hold(VU, 100);
    hold(0, 100);
    CHECK(bcmd == CMD_TRIM_UP && bwent == 0, "combo trim: cmd %u went %u", bcmd, bwent);
    /* PLAY and NEXT together within 250 ms: locked out */
    bcmd = bwent = 0;
    hold(PLAY, 50);
    hold(PLAY | NX, 300);
    hold(0, 100);
    CHECK(bcmd == 0 && bwent == 0, "squeeze guard: cmd %u went %u", bcmd, bwent);
    /* plain VOL+ */
    bcmd = bwent = 0;
    hold(VU, 100);
    hold(0, 50);
    CHECK(bwent == VU && bcmd == 0, "vol+");
    /* NEXT + PREV held 5 s: display toggle while still held, no track skip */
    {
        const unsigned PV = 1u << HID_BIT_PREV;
        unsigned o[BTN_OUT_N], cue5 = 0, at = 0, t;
        bcmd = bwent = 0;
        hold(NX, 40);                               /* NEXT first, PREV 40 ms later */
        for (t = 0; t < 6000; t += BTN_POLL_MS)
        {
            btn_step(NX | PV, o);
            bwent |= o[BTN_OUT_WENT];
            if (o[BTN_OUT_CMD] == CMD_DISP_TOGGLE && !at) at = t + 40;
            if (o[BTN_OUT_CUE] == 5) cue5++;
        }
        hold(0, 100);
        CHECK(at >= 5000 && at <= 5100 && cue5 == 1 && bwent == 0, "pair hold: toggle at %u ms, cue %u, went %u",
              at, cue5, bwent);
        /* let go at 3 s: nothing */
        bcmd = bwent = 0;
        hold(NX | PV, 3000);
        hold(0, 100);
        CHECK(bcmd == 0 && bwent == 0, "pair released early: cmd %u went %u", bcmd, bwent);
        /* NEXT alone: tapped, or sent after the 100 ms wait */
        bcmd = bwent = 0;
        hold(NX, 60);
        hold(0, 50);
        CHECK(bwent == NX && bcmd == 0, "next tap: went %u", bwent);
        bwent = 0;
        hold(NX, 300);
        CHECK(bwent == NX, "next held: went %u", bwent);
        hold(0, 50);
    }
}

/* ---------------------------------------------------------------- spectrum display */
static int lit(const unsigned char c[DISP_CTRL_BYTES], unsigned band, unsigned level)
{
    unsigned reg, bit;
    disp_led(band, level, &reg, &bit);
    return (c[reg] >> bit) & 1;
}

static void test_display(void)
{
    unsigned char c[DISP_CTRL_BYTES], pwm[DISP_PWM_BYTES];
    int quiet[DISP_BANDS], lv[DISP_BANDS];
    unsigned reg, bit, n;
    for (int b = 0; b < DISP_BANDS; b++) quiet[b] = DISP_NO_LEVEL;
    disp_led(0, 0, &reg, &bit);                     /* 31 Hz, quietest = CS10 / SW8 (IS31FL3737B) */
    CHECK(reg == 15 && bit == 3, "band 0 level 0 at reg %u bit %u", reg, bit);
    disp_led(9, 7, &reg, &bit);                     /* 16 kHz, red = CS1 / SW1 */
    CHECK(reg == 0 && bit == 0, "band 9 level 7 at reg %u bit %u", reg, bit);
    disp_led(4, 7, &reg, &bit);                     /* CS6 / SW1: last of the first register */
    CHECK(reg == 0 && bit == 5, "band 4 level 7 at reg %u bit %u", reg, bit);
    disp_led(3, 7, &reg, &bit);                     /* CS7 / SW1: first of the second register */
    CHECK(reg == 1 && bit == 0, "band 3 level 7 at reg %u bit %u", reg, bit);
    CHECK(disp_pwm_addr(0, 0) == 7 * 16 + 9 + 2 && disp_pwm_addr(9, 7) == 0 && disp_pwm_addr(4, 7) == 0x05
          && disp_pwm_addr(3, 7) == 0x08 && disp_pwm_addr(9, 6) == 0x10, "pwm addresses");
    {   /* every LED its own on / off bit and PWM register, none in a row's unused addresses */
        unsigned char seen_bit[DISP_CTRL_BYTES] = {0}, seen_pwm[DISP_PWM_BYTES] = {0};
        int ok = 1;
        for (unsigned b = 0; b < DISP_BANDS; b++)
            for (unsigned l = 0; l < DISP_LEVELS; l++)
            {
                unsigned a = disp_pwm_addr(b, l);
                disp_led(b, l, &reg, &bit);
                ok &= reg < DISP_CTRL_BYTES && bit < 6 && !((seen_bit[reg] >> bit) & 1);
                ok &= a <= 0xBD && (a % 16) != 6 && (a % 16) != 7 && (a % 16) < 14 && !seen_pwm[a];
                if (reg < DISP_CTRL_BYTES) seen_bit[reg] |= (unsigned char)(1u << bit);
                if (a < DISP_PWM_BYTES) seen_pwm[a] = 1;
            }
        CHECK(ok, "LED map is one to one");
    }
    disp_init(0);
    disp_pwm(pwm);
    n = 0;
    for (int i = 0; i < DISP_PWM_BYTES; i++) n += pwm[i] != 0;
    CHECK(n == 80 && pwm[disp_pwm_addr(3, 7)] == 255, "pwm page: %u LEDs", n);
    CHECK(disp_frame(quiet, 25, c) == 0 && !disp_on(), "off: dark");
    disp_init(disp_ui() | 1);
    CHECK(disp_on() && disp_gcc() == 64, "on from the ui word, gcc %u", disp_gcc());
    /* the power-up sweep lights something even in silence, then goes dark */
    n = 0;
    for (int k = 0; k < 12; k++) { disp_frame(quiet, 25, c); for (int i = 0; i < DISP_CTRL_BYTES; i++) n += c[i] != 0; }
    CHECK(n > 0, "sweep shows");
    for (int k = 0; k < 120; k++) disp_frame(quiet, 25, c);
    n = 0;
    for (int i = 0; i < DISP_CTRL_BYTES; i++) n += c[i];
    CHECK(n == 0, "dark after the sweep");
    /* band 5 at -16 dBFS: six LEDs (-41 ... -16 dBFS with the default -6 dBFS / 5 dB scale) */
    memcpy(lv, quiet, sizeof lv);
    lv[5] = -1600;
    disp_frame(lv, 25, c);
    CHECK(lit(c, 5, 0) && lit(c, 5, 5) && !lit(c, 5, 6) && !lit(c, 4, 0), "bar of six");
    CHECK(disp_height(5) == 6, "height %u", disp_height(5));
    /* it falls one LED in 60 ms; the peak dot stays at level 5 for 0.7 s */
    for (int k = 0; k < 16; k++) disp_frame(quiet, 25, c);
    CHECK(disp_height(5) == 0 && lit(c, 5, 5) && !lit(c, 5, 0), "fallen bar, peak held (h %u)", disp_height(5));
    for (int k = 0; k < 40; k++) disp_frame(quiet, 25, c);
    CHECK(!lit(c, 5, 5) && !lit(c, 5, 0), "peak gone");
    /* -6 dBFS lights the red one; settings round trip */
    lv[5] = -600;
    disp_frame(lv, 25, c);
    CHECK(lit(c, 5, 7), "red at -6 dBFS");
    CHECK(disp_param(P_DISP_TOP, -12) && disp_param(P_DISP_STEP, 3) && disp_param(P_DISP_BRIGHT, 8)
          && disp_param(P_DISP_PEAK, 0) && !disp_param(P_TRIM, 1), "display params");
    {
        unsigned ui = disp_ui();
        disp_init(0);
        disp_init(ui);
        CHECK(disp_ui() == ui && disp_gcc() == 200, "ui round trip %08x", ui);
    }
    disp_init(0);
}

/* ---------------------------------------------------------------- host volume */
static void test_hostvol(void)
{
    unsigned v[3];
    g_test_vols[0] = 0; g_test_vols[1] = -20 * 256; g_test_vols[2] = -20 * 256;
    g_test_mutes[0] = g_test_mutes[1] = g_test_mutes[2] = 0;
    CHECK(hostvol_poll(v) == 1 && v[0] == 40 && v[1] == 40 && v[2] == 0, "-20 dB: %u %u %u", v[0], v[1], v[2]);
    CHECK(hostvol_poll(v) == 0, "no change");
    g_test_vols[0] = -6 * 256; g_test_vols[2] = -32768;
    CHECK(hostvol_poll(v) == 1 && v[0] == 52 && v[1] == 254, "master + -inf: %u %u", v[0], v[1]);
    g_test_mutes[0] = 1;
    hostvol_poll(v);
    CHECK(v[2] == 1, "mute");
    g_test_vols[0] = 0; g_test_vols[1] = g_test_vols[2] = 0; g_test_mutes[0] = 0;
    hostvol_poll(v);
}

/* ---------------------------------------------------------------- settings store */
static void reboot_store(void) { store_init(); }

static void test_store(void)
{
    unsigned w[4], s[6];
    profile_t p;
    g_sim_flash_inited = 0;
    store_init();
    store_stats(s);
    CHECK(s[0] == 1 && !(s[4] & 0x80000000u), "first boot: boot %u busy %x", s[0], s[4]);
    CHECK(store_profile_for(32, w) == 0, "new headphone");
    profile_unpack(&p, w);
    CHECK(p.ohm == 32, "slot key");
    p.trim = 12; p.eq = 2;
    profile_pack(&p, w);
    store_update_current(w);
    store_set_custom_band(0, BAND_PK, 1000, -35, 1410);
    store_set_custom_preamp(-40);
    for (int i = 0; i < 1000; i++) store_tick(5);
    store_stats(s);
    CHECK(s[2] >= 1, "written: %u", s[2]);
    reboot_store();
    store_stats(s);
    CHECK(s[0] == 2, "boot count %u", s[0]);
    CHECK(store_profile_for(33, w) == 1, "recalled at 33 ohm");
    profile_unpack(&p, w);
    CHECK(p.trim == 12 && p.eq == 2 && p.ohm == 32, "recalled settings: trim %u eq %u ohm %u", p.trim, p.eq, p.ohm);
    {
        unsigned b[4];
        store_custom_band(0, b);
        CHECK(b[0] == BAND_PK && b[1] == 1000 && (int) b[2] == -35 && b[3] == 1400 && store_custom_preamp() == -40,
              "custom band %u %u %d %u", b[0], b[1], (int) b[2], b[3]);
    }
    /* fill all slots; the 8th new pair replaces the least recently used (32 ohm) */
    for (int k = 0; k < 7; k++)
        store_profile_for(100 + 20 * k, w);
    CHECK(store_profile_for(33, w) == 0, "32 ohm was evicted");
    /* a torn write is skipped and the next page used */
    store_profile_for(16, w);
    profile_unpack(&p, w);
    p.trim = 30;
    profile_pack(&p, w);
    store_update_current(w);
    g_sim_fail_writes = 1;
    for (int i = 0; i < 1000; i++) store_tick(5);
    store_stats(s);
    CHECK(s[3] >= 1, "error counted: %u", s[3]);
    reboot_store();
    CHECK(store_profile_for(16, w) == 1, "16 ohm recalled after torn write");
    profile_unpack(&p, w);
    CHECK(p.trim == 30, "trim after torn write %u", p.trim);
    /* many saves wrap the ring several times */
    for (int n = 0; n < 150; n++)
    {
        p.trim = (unsigned)(n % 60);
        profile_pack(&p, w);
        store_update_current(w);
        for (int i = 0; i < 1001; i++) store_tick(5);
    }
    reboot_store();
    store_profile_for(16, w);
    profile_unpack(&p, w);
    CHECK(p.trim == 149 % 60, "after 150 saves: trim %u", p.trim);
    /* the display settings word */
    store_set_ui(0x05070501u);
    for (int i = 0; i < 1001; i++) store_tick(5);
    reboot_store();
    CHECK(store_ui() == 0x05070501u, "display settings kept: %08x", store_ui());
    /* dose: reset is written at once, growth only after 10 min */
    store_set_dose(5000, 100);
    for (int i = 0; i < 2000; i++) store_tick(5);
    reboot_store();
    CHECK(store_dose() == 0 || store_dose() == 5000, "dose not yet forced");
}

/* ---------------------------------------------------------------- console */
static void test_devcon(void)
{
    unsigned char rep[512], data[8] = {2, BAND_LSC, 0x64, 0x00, 0xE2, 0xFF, 0xD2, 0x02};
    unsigned rl, c[6];
    CHECK(devcon_handle(1, DC_GET_INFO, 0, 0, 0, 0, rep, &rl) == 1 && rl == 20
          && rep[0] == 'M' && rep[1] == 'S' && rep[2] == 'D' && rep[3] == 'C', "info");
    CHECK(devcon_handle(0, DC_SET_PARAM, P_TRIM, 6, 0, 0, rep, &rl) == 1, "set param");
    CHECK(devcon_pop(c) && c[0] == DCQ_PARAM && c[1] == P_TRIM && c[2] == 6, "popped param");
    CHECK(devcon_handle(0, DC_SET_PARAM, P_BALANCE, 0xFFFE, 0, 0, rep, &rl) == 1 && devcon_pop(c) && (int) c[2] == -2, "negative");
    CHECK(devcon_handle(0, DC_SET_BAND, 0, 0, data, 8, rep, &rl) == 1 && devcon_pop(c)
          && c[1] == 2 && c[2] == BAND_LSC && c[3] == 100 && (int) c[4] == -30 && c[5] == 722, "band %u %u %u %d %u",
          c[1], c[2], c[3], (int) c[4], c[5]);
    for (int i = 0; i < 40; i++)
        devcon_handle(0, DC_ACTION, DA_SAVE_NOW, 0, 0, 0, rep, &rl);
    CHECK(devcon_handle(0, DC_ACTION, DA_SAVE_NOW, 0, 0, 0, rep, &rl) == -1, "queue full refuses");
    while (devcon_pop(c));
    CHECK(devcon_handle(1, 0x7F, 0, 0, 0, 0, rep, &rl) == 0, "not ours");
}

/* ---------------------------------------------------------------- the audio path */
static chanend_t hub_l, eq_l_in, hub_r, eq_r_in, eql_out, st_l_in, eqr_out, st_r_in, st_out, hub_ret;
static unsigned g_fs = 44100;

static void *th_eq_l(void *p) { (void) p; dsp_eq_task(eq_l_in, eql_out, 0); return 0; }
static void *th_eq_r(void *p) { (void) p; dsp_eq_task(eq_r_in, eqr_out, 1); return 0; }
static void *th_st(void *p) { (void) p; dsp_stereo_task(st_l_in, st_r_in, st_out); return 0; }
static void *th_an(void *p) { (void) p; dsp_analysis_task(); return 0; }

static unsigned s_frames_since_tick = 0;
static void frame(int32_t l, int32_t r, int32_t *ol, int32_t *or_)
{
    unsigned s[2] = {(unsigned) l, (unsigned) r}, in[2] = {0, 0};
    UserBufferManagement(s, in);
    *ol = (int32_t) s[0];
    *or_ = (int32_t) s[1];
    if (++s_frames_since_tick >= g_fs / 50)
    {
        unsigned fb[2];
        s_frames_since_tick = 0;
        dl_tick(20, 1, fb);
    }
}

static void run_silence(unsigned n)
{
    int32_t a, b;
    for (unsigned i = 0; i < n; i++) frame(0, 0, &a, &b);
}

/* settle on the requested configuration (crossfades and ticks) */
static void settle(void)
{
    for (int k = 0; k < 40; k++)
    {
        run_silence(g_fs / 50);
        if (!dsp_busy()) break;
    }
    run_silence(g_fs / 20);
}

/* gain in dB of a sine through the path, measured on one output channel */
static double sine_gain(double f, double amp_dbfs, int in_mask, int out_ch, unsigned *delay_peak)
{
    double a = pow(10.0, amp_dbfs / 20.0) * 2147483647.0, ein = 0, eout = 0;
    unsigned n = g_fs / 2, warm = g_fs / 4;
    int32_t ol, or_;
    double pk = 0;
    for (unsigned i = 0; i < n + warm; i++)
    {
        double x = a * sin(2 * M_PI * f * i / g_fs);
        int32_t xi = (int32_t) x;
        frame((in_mask & 1) ? xi : 0, (in_mask & 2) ? xi : 0, &ol, &or_);
        if (i >= warm)
        {
            double y = out_ch ? or_ : ol;
            ein += x * x;
            eout += y * y;
            if (fabs(y) > pk) pk = fabs(y);
        }
    }
    if (delay_peak) *delay_peak = (unsigned)(20.0 * log10(pk / 2147483647.0) * -100.0);
    return 10.0 * log10((eout + 1e-9) / ein);
}

static void test_audio(void)
{
    pthread_t t[4];
    unsigned fb[2], r[DL_NREGS], tel[T_WORDS];
    int32_t ol, or_;
    int exact = 1;
    double g1k, g40, g;

    shim_chan_pair(&hub_l, &eq_l_in);
    shim_chan_pair(&hub_r, &eq_r_in);
    shim_chan_pair(&eql_out, &st_l_in);
    shim_chan_pair(&eqr_out, &st_r_in);
    shim_chan_pair(&st_out, &hub_ret);
    dsp_hub_register(hub_l, hub_r, hub_ret);
    pthread_create(&t[0], 0, th_eq_l, 0);
    pthread_create(&t[1], 0, th_eq_r, 0);
    pthread_create(&t[2], 0, th_st, 0);
    pthread_create(&t[3], 0, th_an, 0);

    UserBufferManagementInit(g_fs);
    dl_init();
    dl_set_fs(g_fs);
    dl_host_volume(20, 20, 0);                  /* phone at -10 dB */
    settle();

    /* 1. flat: bit-exact, DAC does the volume */
    srand(1);
    for (int i = 0; i < 5000; i++)
    {
        int32_t a = (int32_t)((unsigned) rand() << 1) ^ rand(), b = (int32_t)((unsigned) rand() << 1);
        frame(a, b, &ol, &or_);
        if (ol != a || or_ != b) exact = 0;
    }
    CHECK(exact && !dsp_processing(), "flat path bit-exact");
    dl_dac_regs(r);
    CHECK(r[DL_VOL_A] == 20 && r[DL_VOL_B] == 20 && r[DL_MUTE] == 0, "DAC volume %u %u", r[DL_VOL_A], r[DL_VOL_B]);

    /* 2. trim and balance */
    dl_set_param(P_TRIM, 4, fb);
    dl_set_param(P_BALANCE, 6, fb);
    dl_dac_regs(r);
    CHECK(r[DL_VOL_A] == 30 && r[DL_VOL_B] == 24, "trim + balance: %u %u", r[DL_VOL_A], r[DL_VOL_B]);
    dl_set_param(P_TRIM, 0, fb);
    dl_set_param(P_BALANCE, 0, fb);

    /* 3. bass preset: -6 dB pre-gain given back by the DAC */
    dl_set_param(P_EQ, 2, fb);
    settle();
    CHECK(dsp_processing(), "processing with the bass preset");
    dl_dac_regs(r);
    CHECK(r[DL_VOL_A] == 8, "giveback: DAC at %u (want 8)", r[DL_VOL_A]);
    g1k = sine_gain(1000, -20, 3, 0, 0);
    g40 = sine_gain(40, -20, 3, 0, 0);
    CHECK(g1k < -5.7 && g1k > -7.0, "1 kHz digital gain %.2f dB", g1k);
    CHECK(g40 - g1k > 4.0 && g40 - g1k < 6.5, "bass lift %.2f dB", g40 - g1k);

    /* 4. host at 0 dB: the DAC can't give the 6 dB back */
    dl_host_volume(0, 0, 0);
    run_silence(g_fs / 10);
    dl_telemetry(tel);
    dl_dac_regs(r);
    CHECK(r[DL_VOL_A] == 0 && (int) tel[T_LOST_CDB] == 600, "lost headroom %d", (int) tel[T_LOST_CDB]);
    dl_host_volume(20, 20, 0);

    /* 5. loudness at a low volume */
    dl_set_param(P_EQ, 0, fb);
    dl_host_volume(60, 60, 0);                  /* -30 dB */
    dl_set_param(P_LOUD, 1, fb);
    settle();
    dl_telemetry(tel);
    CHECK((int) tel[T_LOUD_CDB] == 1200, "loudness boost %d cdB", (int) tel[T_LOUD_CDB]);
    g1k = sine_gain(1000, -20, 3, 0, 0);
    g40 = sine_gain(40, -20, 3, 0, 0);
    dl_dac_regs(r);
    CHECK(g40 - g1k > 9.0, "loudness bass %.2f dB over 1 kHz", g40 - g1k);
    CHECK(r[DL_VOL_A] == 60 - 24, "loudness giveback: DAC %u", r[DL_VOL_A]);
    dl_set_param(P_LOUD, 0, fb);
    dl_host_volume(20, 20, 0);
    settle();

    /* 6. bs2b: one channel in, the other gets the low end */
    dl_set_param(P_XFEED, 1, fb);
    settle();
    g = sine_gain(200, -20, 1, 1, 0);
    CHECK(g > -12.0 && g < -4.0, "bs2b feed at 200 Hz: %.2f dB", g);
    g = sine_gain(200, -20, 3, 0, 0);
    CHECK(fabs(g) < 0.6, "bs2b mono unity: %.2f dB", g);

    /* 7. head model: delay of the far ear */
    dl_set_param(P_XFEED, 2, fb);
    settle();
    {
        int best = -1;
        double bv = 0;
        for (int i = 0; i < 200; i++)
        {
            frame(i == 10 ? 1000000000 : 0, 0, &ol, &or_);
            if (i >= 10 && fabs((double) or_) > bv) { bv = fabs((double) or_); best = i - 10; }
        }
        CHECK(best >= 9 && best <= 16, "far-ear peak after %d samples (261 us = 11.5)", best);
    }
    g = sine_gain(100, -20, 3, 0, 0);
    CHECK(fabs(g) < 0.8, "head model mono: %.2f dB", g);
    dl_set_param(P_XFEED, 0, fb);

    /* 8. safety limiter: 120 dB/V, phone at 0 dB: threshold -10 dBFS */
    dl_set_param(P_SENS, 120, fb);
    dl_host_volume(0, 0, 0);
    settle();
    dl_telemetry(tel);
    CHECK((int) tel[T_LIMIT_THR_CDB] == -1000, "limit threshold %d", (int) tel[T_LIMIT_THR_CDB]);
    {
        unsigned pk;
        sine_gain(1000, 0, 3, 0, &pk);
        CHECK(pk >= 980, "limited peak -%u cdBFS (want <= -9.8 dB)", pk);
    }
    dl_set_param(P_SENS, 0, fb);
    dl_host_volume(20, 20, 0);

    /* 9. DoP passes untouched even with EQ on */
    dl_set_param(P_EQ, 1, fb);
    settle();
    exact = 1;
    for (int i = 0; i < 4000; i++)
    {
        unsigned m = (i & 1) ? 0xFA : 0x05;
        int32_t a = (int32_t)((m << 24) | (rand() & 0xFFFF00)), b = (int32_t)((m << 24) | (rand() & 0xFFFF00));
        frame(a, b, &ol, &or_);
        if (i > 40 && (ol != a || or_ != b)) exact = 0;
    }
    CHECK(exact && dsp_dop_active(), "DoP bit-exact");
    run_silence(200);
    dl_set_param(P_EQ, 0, fb);

    /* 10. generator */
    dl_set_param(P_GEN_FREQ, 1000, fb);
    dl_set_param(P_GEN_LEVEL, -20, fb);
    dl_set_param(P_GEN_MODE, GEN_SINE, fb);
    settle();
    {
        double e = 0;
        unsigned n = g_fs / 2, zc = 0;
        int32_t prev = 0;
        for (unsigned i = 0; i < n; i++)
        {
            frame(0, 0, &ol, &or_);
            e += (double) ol * ol;
            if ((prev < 0) != (ol < 0)) zc++;
            prev = ol;
        }
        g = 10 * log10(e / n / (2147483647.0 * 2147483647.0 / 2));
        CHECK(fabs(g + 20) < 0.3, "generator level %.2f dBFS", g);
        CHECK(zc > 990 && zc < 1010, "generator frequency %u crossings in 0.5 s", zc);
    }
    dl_set_param(P_GEN_MODE, GEN_OFF, fb);
    settle();

    /* 11. level estimate: 100 dB/V assumed (unknown load), phone at 0 dB, -20 dBFS sine */
    dl_host_volume(0, 0, 0);
    settle();
    for (int k = 0; k < 4; k++)
        sine_gain(1000, -20, 3, 0, 0);
    dl_tick(20, 1, fb);
    dl_telemetry(tel);
    CHECK(abs((int) tel[T_SPL_CDB] - 8000) < 150, "SPL estimate %d cdB (want 8000)", (int) tel[T_SPL_CDB]);
    CHECK(tel[T_DOSE_MPA2S] > 0, "dose counting %u mPa2s", tel[T_DOSE_MPA2S]);
    CHECK(tel[T_BITS] >= 24, "bits %u", tel[T_BITS] & 0xFF);

    /* 12. custom EQ (as the console / AutoEQ import sets it): a -6 dB peak at 3 kHz */
    dl_host_volume(20, 20, 0);
    dl_set_band(0, BAND_PK, 3000, -60, 2000);
    dl_set_param(P_CUSTOM_PREAMP, 0, fb);
    dl_set_param(P_CUSTOM_COUNT, 1, fb);
    dl_set_param(P_EQ, DSP_EQ_CUSTOM, fb);
    settle();
    g = sine_gain(3000, -20, 3, 0, 0);
    CHECK(g < -5.5 && g > -6.5, "custom peak at 3 kHz: %.2f dB", g);
    g = sine_gain(300, -20, 3, 0, 0);
    CHECK(fabs(g) < 0.3, "custom EQ at 300 Hz: %.2f dB", g);
    dl_set_param(P_EQ, 0, fb);

    /* 12b. display bands: a 1 kHz sine at -10 dBFS lands in the 1 kHz band, 20 ms frames */
    dl_set_param(P_DISPLAY, 1, fb);
    settle();
    {
        int bd[DSP_N_OCTAVES];
        unsigned s0 = dsp_read_bands(bd), s1;
        sine_gain(1000, -10, 3, 0, 0);
        usleep(30000);                              /* let the analyser thread catch up */
        s1 = dsp_read_bands(bd);
        CHECK(s1 - s0 >= 20, "display frames %u", s1 - s0);
        CHECK(abs(bd[5] + 1000) < 150, "display 1 kHz band %d cdB (want -1000)", bd[5]);
        CHECK(bd[3] < -2000 && bd[8] < -2500, "display 250 Hz / 8 kHz bands %d %d", bd[3], bd[8]);
        dl_telemetry(tel);
        CHECK(tel[T_STATUS] & ST_DISPLAY, "display status bit");
    }
    dl_set_param(P_DISPLAY, 0, fb);

    /* 13. commute compressor: a loud passage comes down, the DAC adds 6 dB make-up */
    dl_set_param(P_COMP, 1, fb);
    settle();
    g = sine_gain(1000, -6, 3, 0, 0);
    dl_dac_regs(r);
    CHECK(g < -8.0, "compressor on a -6 dBFS tone: %.2f dB", g);
    CHECK(r[DL_VOL_A] == 20 - 12, "compressor make-up in the DAC: %u", r[DL_VOL_A]);
    dl_set_param(P_COMP, 0, fb);

    /* 14. forced bit-exact, and a profile from tile 0 */
    dl_set_param(P_EQ, 2, fb);
    dl_set_param(P_DSP_OFF, 1, fb);
    settle();
    CHECK(!dsp_processing(), "DSP off");
    dl_set_param(P_DSP_OFF, 0, fb);
    dl_set_param(P_EQ, 0, fb);
    {
        profile_t p;
        unsigned w[4];
        profile_default(&p);
        p.trim = 10;
        p.eq = 1;
        profile_pack(&p, w);
        dl_load_profile(w);
        dl_dac_regs(r);
        settle();
        dl_dac_regs(r);
        CHECK(r[DL_VOL_A] == 20 + 10 - 6 && dsp_processing(), "loaded profile: DAC %u", r[DL_VOL_A]);
        p.trim = 0; p.eq = 0;
        profile_pack(&p, w);
        dl_load_profile(w);
        settle();
    }

    /* 15. no level jump while a bank change fades: switch the warm preset on mid-tone */
    {
        double a = pow(10.0, -20 / 20.0) * 2147483647.0, pk = 0;
        for (unsigned i = 0; i < g_fs; i++)
        {
            int32_t xi = (int32_t)(a * sin(2 * M_PI * 1000.0 * i / g_fs));
            if (i == g_fs / 4)
                dl_set_param(P_EQ, 1, fb);
            frame(xi, xi, &ol, &or_);
            if (fabs((double) ol) > pk) pk = fabs((double) ol);
        }
        CHECK(pk <= a * 1.02, "fade: peak %.0f vs input %.0f", pk, a);
        dl_set_param(P_EQ, 0, fb);
        settle();
    }

    /* 16. dose reset */
    dl_cmd(CMD_DOSE_RESET, fb);
    dl_telemetry(tel);
    CHECK(fb[0] == FB_DOSE_RESET && tel[T_DOSE_MPA2S] == 0, "dose reset %u", tel[T_DOSE_MPA2S]);

    /* 17. mute */
    dl_host_volume(20, 20, 1);
    dl_dac_regs(r);
    CHECK(r[DL_MUTE] == 1, "muted");
    dl_host_volume(20, 20, 0);

    /* 18. DAC filter register */
    dl_set_param(P_FILTER, 0, fb);
    dl_dac_regs(r);
    CHECK(r[DL_FILT] == 0x42, "fast linear phase + HPF: %02x", r[DL_FILT]);
    dl_set_param(P_FILTER, 4, fb);
    dl_dac_regs(r);
    CHECK(r[DL_FILT] == 0x22, "NOS: %02x", r[DL_FILT]);
    dl_set_param(P_SWAP, 1, fb);
    dl_set_param(P_INV_R, 1, fb);
    dl_dac_regs(r);
    CHECK(r[DL_PATH2] == 0x06, "swap + invert right: %02x", r[DL_PATH2]);
}

/* ---------------------------------------------------------------- headset (rev 3.0) */
/* the board as the decoder sees it: contact voltage -> ADC level, with a scale and offset that
 * differ from the nominal ones, so only a working calibration decodes the keys right */
#define HS_A (1300.0)
#define HS_C (1.9e6)
static int hs_lvl(double mv) { return (int) (HS_C + HS_A * mv); }
static double hs_empty_mv(unsigned bias) { double b = bias ? 3014.0 : 2750.0; return (b * 42000.0 + 1375.0 * 2200.0) / 44200.0; }
static unsigned hs_held, hs_went, hs_bias, hs_held_now;
static int hs_live_min;
static void hs_run(int plugged, double mv, unsigned ms)
{
    for (unsigned t = 0; t < ms; t += HS_TICK_MS)
    {
        unsigned o[HS_OUT_N];
        double v = plugged ? mv : hs_empty_mv(hs_bias);
        (void) hs_tick(plugged, hs_lvl(v), 1, o);
        hs_held |= o[HS_OUT_HELD];
        hs_held_now = o[HS_OUT_HELD];
        hs_went |= o[HS_OUT_WENT];
        hs_bias = o[HS_OUT_BIAS];
        if (hs_mic_live() < hs_live_min) hs_live_min = hs_mic_live();
    }
}
static void hs_clear(void) { hs_held = hs_went = 0; hs_live_min = 1; }

static void test_headset(void)
{
    const unsigned PLAY = 1u << HID_BIT_PLAY, NEXT = 1u << HID_BIT_NEXT, PREV = 1u << HID_BIT_PREV,
                   VU = 1u << HID_BIT_VOLUP, VD = 1u << HID_BIT_VOLDN, AS = 1u << HID_BIT_ASSIST;
    const double IDLE = 1650.0;
    hs_init();
    hs_set_option(1, 1);
    hs_bias = 0;
    /* jack empty at power-up: the two MICBIAS levels calibrate the scale */
    hs_run(0, 0, 1500);
    CHECK(hs_calibrated(), "calibrated with the jack empty");
    CHECK(abs(hs_level_mv(hs_lvl(300.0)) - 300) <= 3, "300 mV reads %d mV", hs_level_mv(hs_lvl(300.0)));
    CHECK(hs_bias == 0, "MICBIAS back at VREF after calibration");
    /* 4-pole headset: mic found, mic live */
    hs_run(1, IDLE, 800);
    CHECK(hs_state() == HS_MIC && hs_mic_live(), "4-pole: state %d live %d", hs_state(), hs_mic_live());
    /* VOL+ 240 ohm: 270 mV, held while pressed, mic gated */
    hs_clear(); hs_run(1, 270.0, 200);
    CHECK(hs_held == VU && hs_went == VU && hs_live_min == 0, "vol+: held %x went %x", hs_held, hs_went);
    hs_clear(); hs_run(1, IDLE, 300);
    CHECK(hs_held_now == 0 && hs_went == 0 && hs_mic_live(), "vol+ released: held %x went %x", hs_held_now, hs_went);
    /* VOL- 470 ohm: 486 mV */
    hs_clear(); hs_run(1, 486.0, 200); hs_run(1, IDLE, 300);
    CHECK(hs_held == VD && hs_went == VD, "vol-: held %x went %x", hs_held, hs_went);
    /* one click: Play/Pause, after the click window */
    hs_clear(); hs_run(1, 0.0, 120); hs_run(1, IDLE, 200);
    CHECK(hs_went == 0, "no tap inside the click window: %x", hs_went);
    hs_run(1, IDLE, 400);
    CHECK(hs_went == PLAY, "one click: %x", hs_went);
    /* two clicks: Next; three: Previous */
    hs_clear(); hs_run(1, 0.0, 100); hs_run(1, IDLE, 150); hs_run(1, 0.0, 100); hs_run(1, IDLE, 600);
    CHECK(hs_went == NEXT, "two clicks: %x", hs_went);
    hs_clear(); hs_run(1, 0.0, 100); hs_run(1, IDLE, 150); hs_run(1, 0.0, 100); hs_run(1, IDLE, 150);
    hs_run(1, 0.0, 100); hs_run(1, IDLE, 600);
    CHECK(hs_went == PREV, "three clicks: %x", hs_went);
    /* held 1 s: the assistant, and nothing on release */
    hs_clear(); hs_run(1, 0.0, 1000); hs_run(1, IDLE, 600);
    CHECK(hs_went == AS, "long press: %x", hs_went);
    /* the 135 ohm key (156 mV): the assistant */
    hs_clear(); hs_run(1, 156.0, 100); hs_run(1, IDLE, 300);
    CHECK(hs_went == AS, "assistant key: %x", hs_went);
    /* a 20 ms glitch is not a key */
    hs_clear(); hs_run(1, 0.0, 20); hs_run(1, IDLE, 600);
    CHECK(hs_went == 0, "glitch: %x", hs_went);
    /* remote off: no keys, the mic stays */
    hs_set_option(1, 0);
    hs_clear(); hs_run(1, 270.0, 200); hs_run(1, IDLE, 300);
    CHECK(hs_went == 0 && hs_mic_live(), "remote off: %x live %d", hs_went, hs_mic_live());
    hs_set_option(0, 1);
    CHECK(!hs_mic_live(), "mic off");
    hs_set_option(1, 1);
    /* unplug, then a 3-pole plug: sleeve on the mic contact, no mic, no keys */
    hs_run(0, 0, 200);
    CHECK(hs_state() == HS_NONE, "unplugged: %d", hs_state());
    hs_clear(); hs_run(1, 0.0, 1500);
    CHECK(hs_state() == HS_3POLE && hs_went == 0 && !hs_mic_live(), "3-pole: state %d went %x", hs_state(), hs_went);
    /* a calibration that makes no sense is refused */
    CHECK(hs_calibrate(100, 101) == -1, "flat calibration refused");
    CHECK(hs_peak_ddb(1u << 30) == 0 && hs_peak_ddb(0) == 0xFFFF && hs_peak_ddb(1u << 29) == 60, "peak dB: %u",
          hs_peak_ddb(1u << 29));

    /* the hub: remote level averaged over 256 frames, the mic's DC removed, gated with a ramp */
    {
        unsigned out[2], in[2];
        int lv[1];
        unsigned q0, q1;
        UserBufferManagementInit(48000);
        q0 = dsp_remote_level(lv);
        dsp_set_mic(1);
        for (unsigned i = 0; i < 48000; i++)
        {
            out[0] = out[1] = 0;
            in[0] = (unsigned) (int32_t) (0x10000000 + (int32_t) (0x01000000 * sin(2 * M_PI * 1000.0 * i / 48000)));
            in[1] = (unsigned) (int32_t) (1234567 << 8);
            UserBufferManagement(out, in);
        }
        q1 = dsp_remote_level(lv);
        CHECK(q1 - q0 == 48000 / 256 && lv[0] == 1234567, "remote level %d after %u blocks", lv[0], q1 - q0);
        CHECK(abs((int32_t) in[0]) < 0x01100000, "mic DC removed: %d", (int32_t) in[0]);
        CHECK(dsp_mic_peak() > (0x01000000 >> 1) * 9 / 10, "mic peak");
        dsp_set_mic(0);
        for (unsigned i = 0; i < 512; i++)
        {
            in[0] = 0x10000000; in[1] = 0;
            UserBufferManagement(out, in);
        }
        CHECK(in[0] == 0, "mic gated: %d", (int32_t) in[0]);
        UserBufferManagementInit(44100);
    }
}

int main(void)
{
    test_profile();
    test_buttons();
    test_display();
    test_hostvol();
    test_store();
    test_devcon();
    test_headset();
    test_audio();
    printf("%d passed, %d failed\n", s_pass, s_fail);
    return s_fail ? 1 : 0;
}
