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
#include "dsp_ups.h"
#include "meas.h"
#include "midi_sysex.h"
#include "conv.h"
#include "ns.h"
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
        /* let go at 3 s: the next display mode (firmware 3.2), no track skip */
        bcmd = bwent = 0;
        hold(NX | PV, 3000);
        hold(0, 100);
        CHECK(bcmd == CMD_DISP_MODE && bwent == 0, "pair released at 3 s: cmd %u went %u", bcmd, bwent);
        /* a short squeeze (200 ms): nothing at all */
        bcmd = bwent = 0;
        hold(NX | PV, 200);
        hold(0, 100);
        CHECK(bcmd == 0 && bwent == 0, "pair squeezed 200 ms: cmd %u went %u", bcmd, bwent);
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

/* ---------------------------------------------------------------- display (firmware 3.2 modes) */
static unsigned rows_lit(void)
{
    unsigned n = 0;
    for (unsigned b = 0; b < DISP_BANDS; b++)
        n += __builtin_popcount(disp_row(b));
    return n;
}

static void din_quiet(int in[DISP_IN_WORDS], int playing)
{
    for (int i = 0; i < DISP_IN_WORDS; i++) in[i] = DISP_NO_LEVEL;
    in[DI_CLIPS] = 0;
    in[DI_FLAGS] = playing ? (int) ST_PLAYING : 0;
}

static void test_display_modes(void)
{
    unsigned char c[DISP_CTRL_BYTES];
    int in[DISP_IN_WORDS];
    disp_init(1);
    disp_init_opts(0);
    CHECK(disp_mode() == DM_SPECTRUM && disp_opts() == 0, "default opts %02x", disp_opts());
    din_quiet(in, 1);
    for (int k = 0; k < 40; k++) disp_frame_in(in, 25, c);      /* past the sweep */
    /* VU: left -18 dBFS RMS (0 VU) lights 7 columns on rows 1-3 after the ballistics; right silent */
    CHECK(disp_param(P_DISP_MODE, DM_VU) && disp_mode() == DM_VU, "VU mode");
    in[DI_RMS_L] = -1800;
    for (int k = 0; k < 40; k++) disp_frame_in(in, 25, c);
    CHECK(disp_row(2) == 0x7F && disp_row(7) == 0 && disp_row(0) == 0, "VU 0 dB: row %02x right %02x", disp_row(2), disp_row(7));
    /* peak: right at -0.05 dBFS lights all eight with the red one; it falls 20 dB in 1.5 s */
    disp_param(P_DISP_MODE, DM_PEAK);
    din_quiet(in, 1);
    in[DI_PK_R] = -5;
    disp_frame_in(in, 25, c);
    CHECK(disp_row(7) == 0xFF && disp_row(2) == 0, "peak full scale: %02x", disp_row(7));
    in[DI_PK_R] = DISP_NO_LEVEL;
    for (int k = 0; k < 40; k++) disp_frame_in(in, 25, c);      /* 1 s: -13 dB, the hold dot stays */
    CHECK((disp_row(7) & 0x80) && __builtin_popcount(disp_row(7)) <= 5, "peak falling, dot held: %02x", disp_row(7));
    for (int k = 0; k < 120; k++) disp_frame_in(in, 25, c);
    CHECK(disp_row(7) == 0, "peak gone: %02x", disp_row(7));
    /* spectrogram: a 1 kHz tone shows in its row, scrolling in from the red edge */
    disp_param(P_DISP_MODE, DM_SPECTROGRAM);
    din_quiet(in, 1);
    in[DI_BAND0 + 5] = -1000;
    for (int k = 0; k < 12; k++) disp_frame_in(in, 25, c);      /* 300 ms: three columns */
    CHECK(disp_row(5) == 0xE0 && disp_row(4) == 0, "spectrogram row %02x", disp_row(5));
    /* beat: bass pulses trigger patterns */
    disp_param(P_DISP_MODE, DM_BEAT);
    {
        unsigned seen = 0;
        din_quiet(in, 1);
        for (int k = 0; k < 200; k++)
        {
            in[DI_BAND0 + 0] = in[DI_BAND0 + 1] = ((k % 20) < 2) ? -1500 : -4500;   /* 120 BPM */
            disp_frame_in(in, 25, c);
            seen += rows_lit();
        }
        CHECK(seen > 50, "beat patterns lit %u", seen);
    }
    /* life: something alive, and it changes */
    disp_param(P_DISP_MODE, DM_LIFE);
    {
        unsigned r0[DISP_BANDS], diff = 0, alive = 0;
        din_quiet(in, 1);
        disp_frame_in(in, 25, c);
        for (unsigned b = 0; b < DISP_BANDS; b++) r0[b] = disp_row(b);
        for (int k = 0; k < 40; k++) { disp_frame_in(in, 25, c); alive += rows_lit() > 0; }
        for (unsigned b = 0; b < DISP_BANDS; b++) diff += r0[b] != disp_row(b);
        CHECK(alive == 40 && diff > 0, "life: alive %u frames, %u rows changed", alive, diff);
    }
    /* idle: spectrum with nothing playing turns into Life after 10 s, dark after 5 min more */
    disp_param(P_DISP_MODE, DM_SPECTRUM);
    din_quiet(in, 0);
    for (int k = 0; k < 360; k++) disp_frame_in(in, 25, c);     /* 9 s */
    CHECK(rows_lit() == 0, "idle 9 s: dark");
    for (int k = 0; k < 80; k++) disp_frame_in(in, 25, c);
    CHECK(rows_lit() > 0, "idle 11 s: life");
    for (int k = 0; k < 12100; k++) disp_frame_in(in, 25, c);
    CHECK(rows_lit() == 0, "idle 5 min: dark again");
    disp_param(P_DISP_IDLE, 0);
    CHECK(disp_opts() == 0x08, "idle off in the opts: %02x", disp_opts());
    disp_param(P_DISP_IDLE, 1);
    /* overlays: volume -30 dB lights half of the 80 LEDs, then the mode is back */
    din_quiet(in, 1);
    disp_show_volume(60, 0);
    disp_frame_in(in, 25, c);
    CHECK(rows_lit() == 40 && disp_row(0) == 0xFF && disp_row(5) == 0, "volume -30 dB: %u LEDs", rows_lit());
    for (int k = 0; k < 70; k++) disp_frame_in(in, 25, c);
    CHECK(rows_lit() == 0, "volume overlay gone");
    /* EQ curve: +6 dB at 31 Hz is 3 LEDs right of the centre, -4 dB at 16 kHz two to the left */
    {
        int h[DISP_BANDS] = {12, 8, 4, 0, 0, 0, 0, 0, 0, -8};
        disp_show_eq(h);
        disp_frame_in(in, 25, c);
        CHECK(disp_row(0) == 0xF8 && disp_row(3) == 0x18 && disp_row(9) == 0x1E, "EQ curve %02x %02x %02x",
              disp_row(0), disp_row(3), disp_row(9));
        for (int k = 0; k < 90; k++) disp_frame_in(in, 25, c);
    }
    /* charging: the battery when it starts, not again while it stays on */
    disp_charging(1);
    disp_frame_in(in, 25, c);
    CHECK(disp_row(2) == 0x7F && (disp_row(4) & 0x81) == 0x81, "battery %02x %02x", disp_row(2), disp_row(4));
    for (int k = 0; k < 100; k++) disp_frame_in(in, 25, c);
    disp_charging(1);
    disp_frame_in(in, 25, c);
    CHECK(rows_lit() == 0, "charging shown once");
    disp_charging(0);
    /* clipping: the red column for 300 ms */
    in[DI_CLIPS] = 3;
    disp_frame_in(in, 25, c);
    CHECK(disp_row(0) == 0x80 && disp_row(9) == 0x80, "clip column");
    for (int k = 0; k < 14; k++) disp_frame_in(in, 25, c);
    CHECK(rows_lit() == 0, "clip column gone");
    /* overlays off */
    disp_param(P_DISP_OVERLAY, 0);
    disp_show_volume(0, 0);
    disp_frame_in(in, 25, c);
    CHECK(rows_lit() == 0 && disp_opts() == 0xF0, "overlays off: opts %02x", disp_opts());
    disp_param(P_DISP_OVERLAY, OV_ALL);
    /* next mode (the key combo): the mode's column for a moment */
    disp_next_mode();
    disp_frame_in(in, 25, c);
    CHECK(disp_mode() == DM_VU && disp_row(4) == 0x02, "mode icon %02x", disp_row(4));
    disp_param(P_DISP_MODE, DM_SPECTRUM);
    disp_init(0);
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
    test_display_modes();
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

/* an image as firmware 3.1 wrote it (version 1, six bands) is read, then rewritten as version 2 */
extern uint8_t g_sim_flash[][STORE_PAGE_BYTES];
static uint32_t t_crc32(const uint8_t *p, unsigned n)
{
    uint32_t c = 0xFFFFFFFFu;
    for (unsigned i = 0; i < n; i++)
    {
        c ^= p[i];
        for (int k = 0; k < 8; k++)
            c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1)));
    }
    return ~c;
}

static void test_store_v1(void)
{
    uint8_t img[256];
    profile_t p;
    unsigned w[4], b[4], s[6];
    unsigned n = 36 + 6 * 6 + 16 * 8;
    memset(img, 0xFF, sizeof img);
    memset(img, 0, n + 4);
    img[0] = 'M'; img[1] = 'S'; img[2] = 'D'; img[3] = 'S';
    img[4] = 200;                                   /* sequence */
    img[8] = 1; img[10] = (uint8_t)(n + 4);         /* version 1, 204 bytes */
    img[12] = 7;                                    /* boots */
    img[24] = 0; img[25] = 1;                       /* current slot 0, used mask */
    img[28] = (uint8_t)(-25 & 0xFF); img[29] = 0xFF;   /* preamp -2.5 dB */
    img[30] = 2;                                    /* two bands */
    img[32] = 0x01;                                 /* display on */
    img[36] = BAND_PK; img[37] = 28; img[38] = 0xE8; img[39] = 0x03; img[40] = (uint8_t)(-30 & 0xFF); img[41] = 0xFF;
    img[42] = BAND_LSC; img[43] = 14; img[44] = 100; img[45] = 0; img[46] = 40; img[47] = 0;
    profile_default(&p);
    p.trim = 9;
    profile_to_bytes(&p, img + 72);
    {
        uint32_t c = t_crc32(img, n);
        img[n] = c; img[n + 1] = c >> 8; img[n + 2] = c >> 16; img[n + 3] = c >> 24;
    }
    g_sim_flash_inited = 0;
    store_init();                                   /* formats the simulated flash */
    memcpy(g_sim_flash[16], img, 256);              /* sector 1, page 0 */
    store_init();
    store_stats(s);
    store_boot_profile(w);
    profile_unpack(&p, w);
    CHECK(s[0] == 8 && p.trim == 9, "v1 image read: boots %u trim %u", s[0], p.trim);
    CHECK(store_custom_count() == 2 && store_custom_preamp() == -25 && store_custom_band(0, b) && b[1] == 1000
          && (int) b[2] == -30 && b[3] == 1400, "v1 bands: %u %d %u %d %u", store_custom_count(), store_custom_preamp(), b[1],
          (int) b[2], b[3]);
    CHECK(store_custom_band(6, b) && b[0] == BAND_OFF && store_opts() == 0 && (store_ui() & 1), "v1: new fields default");
    for (int i = 0; i < 1001; i++) store_tick(5);
    reboot_store();
    store_stats(s);
    CHECK(s[0] == 9 && store_custom_count() == 2 && g_sim_flash[17][8] == 2,
          "rewritten as version 2 (boots %u, version byte %u)", s[0], g_sim_flash[17][8]);
}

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
    /* firmware 3.2: options word, personal EQ, ten bands */
    {
        pers_eq_t e, f;
        unsigned pw[PERS_WORDS], b[4];
        pers_default(&e);
        e.on = 1; e.bal = -3; e.gain[0][5] = 12; e.gain[1][7] = 20;
        pers_pack(&e, pw);
        store_set_pers(pw);
        store_set_opts(0x00120003u);
        store_set_custom_band(9, BAND_HSC, 9000, 25, 700);
        for (int i = 0; i < 1001; i++) store_tick(5);
        reboot_store();
        store_pers(pw);
        CHECK(pers_unpack(&f, pw) && memcmp(&e, &f, sizeof e) == 0, "personal EQ kept");
        CHECK(store_opts() == 0x00120003u, "options kept %08x", store_opts());
        CHECK(store_custom_band(9, b) && b[0] == BAND_HSC && b[1] == 9000 && (int) b[2] == 25 && store_custom_count() == 10,
              "tenth band kept: %u %u %d, count %u", b[0], b[1], (int) b[2], store_custom_count());
    }
    test_store_v1();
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
    /* protocol 2: personal EQ, blocks, actions with an argument, ten bands */
    {
        unsigned char pe[18] = {1, (unsigned char) -4, 0, 2, 4, 6, 8, 10, 12, 14, 1, 1, 1, 1, 1, 1, 1, (unsigned char) -30};
        unsigned bl[3] = {11, 22, 33}, eqb[4 * CUSTOM_BANDS];
        pers_eq_t e;
        CHECK(devcon_handle(0, DC_SET_PERS, 0, 0, pe, 18, rep, &rl) == 1 && devcon_pop(c) && c[0] == DCQ_PERS
              && pers_unpack(&e, c + 1) && e.on == 1 && e.bal == -4 && e.gain[0][7] == 14 && e.gain[1][7] == -24,
              "personal EQ request (gain clamped to -12 dB: %d)", e.gain[1][7]);
        CHECK(devcon_handle(0, DC_SET_PERS, 0, 0, pe, 10, rep, &rl) == -1, "short personal EQ refused");
        devcon_publish_block(BLK_MEAS, bl, 3);
        CHECK(devcon_handle(1, DC_GET_BLOCK, BLK_MEAS, 0, 0, 0, rep, &rl) == 1 && rl == 12 && rep[4] == 22, "block");
        CHECK(devcon_handle(1, DC_GET_BLOCK, 9, 0, 0, 0, rep, &rl) == -1, "unknown block refused");
        CHECK(devcon_handle(0, DC_ACTION, DA_MEASURE, 1, 0, 0, rep, &rl) == 1 && devcon_pop(c) && c[1] == DA_MEASURE
              && c[2] == 1, "action argument");
        for (unsigned i = 0; i < 4 * CUSTOM_BANDS; i++) eqb[i] = i;
        devcon_publish_eq(10, -35, eqb);
        CHECK(devcon_handle(1, DC_GET_EQ, 0, 0, 0, 0, rep, &rl) == 1 && rl == 4 * (2 + 4 * CUSTOM_BANDS) && rep[0] == 10
              && rep[4 * 41] == 39, "ten-band EQ readback (%u bytes)", rl);
        CHECK(devcon_handle(1, DC_GET_INFO, 0, 0, 0, 0, rep, &rl) == 1 && rep[8] == 4 && rep[16] == TEL0_WORDS && TEL0_WORDS == 22, "protocol 4, 22 tile-0 words");
    }
}

/* ---------------------------------------------------------------- console over USB MIDI SysEx */
static const uint8_t t_cinlen[16] = {0, 0, 2, 3, 3, 1, 2, 3, 3, 3, 3, 3, 2, 2, 3, 1};

/* packing written another way (bit by bit), as a check on msx_pack7 */
static unsigned t_pack(const uint8_t *in, unsigned n, uint8_t *out)
{
    unsigned o = 0;
    for (unsigned g = 0; g * 7 < n; g++)
    {
        unsigned h = o++;
        out[h] = 0;
        for (unsigned j = 0; j < 7 && g * 7 + j < n; j++)
        {
            uint8_t b = in[g * 7 + j];
            if (b & 0x80)
                out[h] |= (uint8_t)(1u << j);
            out[o++] = b & 0x7F;
        }
    }
    return o;
}

static unsigned t_request(unsigned seq, unsigned req, unsigned wv, unsigned wi, const uint8_t *d, unsigned dn, uint8_t *sx)
{
    uint8_t raw[80];
    unsigned n = 0, x = 0;
    raw[0] = wv; raw[1] = wv >> 8; raw[2] = wi; raw[3] = wi >> 8;
    for (unsigned i = 0; i < dn; i++) raw[4 + i] = d[i];
    sx[n++] = 0xF0; sx[n++] = 0x7D; sx[n++] = 0x4D; sx[n++] = 0x53; sx[n++] = 0x01; sx[n++] = seq; sx[n++] = req;
    n += t_pack(raw, 4 + dn, sx + n);
    for (unsigned i = 4; i < n; i++) x ^= sx[i];
    sx[n++] = x & 0x7F;
    sx[n++] = 0xF7;
    return n;
}

/* style 0: CIN 4 / 5-7 packets; style 1: one byte per packet (CIN F) with MIDI clock in between */
static void t_send(const uint8_t *sx, unsigned n, int style)
{
    if (style == 0)
    {
        unsigned w[64], c = msx_events(sx, n, 0, w);
        for (unsigned i = 0; i < c; i++) msx_rx_word(w[i]);
        return;
    }
    for (unsigned i = 0; i < n; i++)
    {
        msx_rx_word(0x0F | ((unsigned) sx[i] << 8));
        if (i % 5 == 2) msx_rx_word(0x0F | (0xF8u << 8));
    }
}

static unsigned t_collect(uint8_t *out, unsigned max)
{
    unsigned n = 0;
    while (msx_tx_count())
    {
        unsigned w = msx_tx_pop();
        for (unsigned j = 0; j < t_cinlen[w & 15] && n < max; j++)
            out[n++] = (w >> (8 * (j + 1))) & 0xFF;
    }
    return n;
}

/* checks the framing of the first reply in buf; returns its length (0: bad) */
static unsigned t_reply(const uint8_t *b, unsigned n, unsigned *seq, unsigned *req, unsigned *st, uint8_t *d, unsigned *dn)
{
    unsigned e = 0, x = 0;
    while (e < n && b[e] != 0xF7) e++;
    if (e >= n || e < 9 || b[0] != 0xF0 || b[1] != 0x7D || b[2] != 0x4D || b[3] != 0x53 || b[4] != 0x02)
        return 0;
    for (unsigned i = 4; i < e - 1; i++) x ^= b[i];
    if ((x & 0x7F) != b[e - 1])
        return 0;
    *seq = b[5]; *req = b[6]; *st = b[7];
    *dn = msx_unpack7(b + 8, e - 9, d);
    return e + 1;
}

static void test_midi(void)
{
    uint8_t sx[400], rx[4096], d[400], a[300], p1[400], p2[400];
    unsigned n, seq, req, st, dn, c[6];

    /* the packing */
    {
        const uint8_t v[3] = {0x80, 0x01, 0xFF};
        n = msx_pack7(v, 3, p1);
        CHECK(n == 4 && p1[0] == 0x05 && p1[1] == 0x00 && p1[2] == 0x01 && p1[3] == 0x7F, "pack7 vector");
        int ok = 1;
        for (unsigned len = 0; len <= 300 && ok; len += 1 + len / 7)
        {
            for (unsigned i = 0; i < len; i++) a[i] = (uint8_t)(i * 151 + len * 7 + 3);
            unsigned k1 = msx_pack7(a, len, p1), k2 = t_pack(a, len, p2);
            ok = k1 == k2 && k1 == len + (len + 6) / 7 && !memcmp(p1, p2, k1);
            for (unsigned i = 0; i < k1; i++) ok = ok && p1[i] < 0x80;
            ok = ok && msx_unpack7(p1, k1, d) == len && !memcmp(d, a, len);
        }
        CHECK(ok, "pack7 / unpack7 round trip, 0-300 bytes");
        const uint8_t s7[7] = {0xF0, 1, 2, 3, 4, 5, 0xF7}, s6[6] = {0xF0, 1, 2, 3, 4, 0xF7};
        unsigned w[4];
        CHECK(msx_events(s7, 7, 0, w) == 3 && w[0] == (0x04 | 0xF0 << 8 | 1 << 16 | 2u << 24) && (w[1] & 15) == 4
              && w[2] == (0x05 | 0xF7 << 8), "events: 7 bytes end with CIN 5");
        CHECK(msx_events(s6, 6, 0, w) == 2 && w[1] == (0x07 | 3 << 8 | 4 << 16 | 0xF7u << 24), "events: 6 bytes end with CIN 7");
    }

    msx_init();
    while (devcon_pop(c));

    /* info */
    n = t_request(5, DC_GET_INFO, 0, 0, 0, 0, sx);
    t_send(sx, n, 0);
    n = t_collect(rx, sizeof rx);
    CHECK(t_reply(rx, n, &seq, &req, &st, d, &dn) == n && seq == 5 && req == DC_GET_INFO && st == MSX_OK && dn == 20
          && d[0] == 'M' && d[3] == 'C' && d[4] == FW_VERSION_PATCH && d[5] == FW_VERSION_MINOR && d[6] == FW_VERSION_MAJOR
          && d[16] == TEL0_WORDS, "info over SysEx (%u bytes, status %u)", dn, st);

    /* settings */
    n = t_request(6, DC_SET_PARAM, P_TRIM, 6, 0, 0, sx);
    t_send(sx, n, 0);
    n = t_collect(rx, sizeof rx);
    CHECK(t_reply(rx, n, &seq, &req, &st, d, &dn) && seq == 6 && st == MSX_OK && dn == 0
          && devcon_pop(c) && c[0] == DCQ_PARAM && c[1] == P_TRIM && c[2] == 6, "set param over SysEx");
    n = t_request(7, DC_SET_PARAM, P_BALANCE, 0xFFFE, 0, 0, sx);
    t_send(sx, n, 1);
    n = t_collect(rx, sizeof rx);
    CHECK(t_reply(rx, n, &seq, &req, &st, d, &dn) && st == MSX_OK && devcon_pop(c) && (int) c[2] == -2,
          "negative value, one byte per packet with MIDI clock in between");
    {
        const uint8_t bd[8] = {2, BAND_LSC, 0x64, 0x00, 0xE2, 0xFF, 0xD2, 0x02};
        n = t_request(8, DC_SET_BAND, 0, 0, bd, 8, sx);
        t_send(sx, n, 0);
        n = t_collect(rx, sizeof rx);
        CHECK(t_reply(rx, n, &seq, &req, &st, d, &dn) && st == MSX_OK && devcon_pop(c) && c[0] == DCQ_BAND && c[1] == 2
              && c[3] == 100 && (int) c[4] == -30 && c[5] == 722, "band over SysEx (bytes with the top bit set)");
        const uint8_t pe[18] = {1, 0xFC, 0, 2, 4, 6, 8, 10, 12, 14, 1, 1, 1, 1, 1, 1, 1, 0xE2};
        pers_eq_t e;
        n = t_request(9, DC_SET_PERS, 0, 0, pe, 18, sx);
        t_send(sx, n, 0);
        n = t_collect(rx, sizeof rx);
        CHECK(t_reply(rx, n, &seq, &req, &st, d, &dn) && st == MSX_OK && devcon_pop(c) && c[0] == DCQ_PERS
              && pers_unpack(&e, c + 1) && e.bal == -4 && e.gain[0][7] == 14, "personal EQ over SysEx");
    }

    /* telemetry and a block: the longest replies */
    {
        unsigned t1[T_WORDS], t0[TEL0_WORDS], bl[BLK_MAX_WORDS];
        for (unsigned i = 0; i < T_WORDS; i++) t1[i] = 0x81000000u + i * 0x01010101u;
        for (unsigned i = 0; i < TEL0_WORDS; i++) t0[i] = 0xFF00FF00u ^ i;
        devcon_publish(t1, t0);
        n = t_request(10, DC_GET_TELEMETRY, 0, 0, 0, 0, sx);
        t_send(sx, n, 1);
        n = t_collect(rx, sizeof rx);
        int ok = t_reply(rx, n, &seq, &req, &st, d, &dn) == n && st == MSX_OK && dn == 4 * (T_WORDS + TEL0_WORDS);
        for (unsigned i = 0; ok && i < T_WORDS + TEL0_WORDS; i++)
        {
            unsigned v = d[4 * i] | d[4 * i + 1] << 8 | d[4 * i + 2] << 16 | (unsigned) d[4 * i + 3] << 24;
            ok = v == (i < T_WORDS ? t1[i] : t0[i - T_WORDS]);
        }
        CHECK(ok, "telemetry over SysEx (%u bytes in a %u-byte message)", dn, n);
        for (unsigned i = 0; i < BLK_MAX_WORDS; i++) bl[i] = 0xDEADBEEFu + i;
        devcon_publish_block(BLK_MEAS, bl, BLK_MAX_WORDS);
        n = t_request(11, DC_GET_BLOCK, BLK_MEAS, 0, 0, 0, sx);
        t_send(sx, n, 0);
        n = t_collect(rx, sizeof rx);
        CHECK(t_reply(rx, n, &seq, &req, &st, d, &dn) && st == MSX_OK && dn == 4 * BLK_MAX_WORDS
              && d[4 * 71] == ((0xDEADBEEFu + 71) & 255), "a 72-word block over SysEx");
        n = t_request(12, DC_GET_BLOCK, 9, 0, 0, 0, sx);
        t_send(sx, n, 0);
        n = t_collect(rx, sizeof rx);
        CHECK(t_reply(rx, n, &seq, &req, &st, d, &dn) && st == MSX_REFUSED && dn == 0, "unknown block refused");
    }

    /* errors */
    {
        unsigned bad0 = (msx_stats() >> 16) & 255;
        n = t_request(13, DC_SET_PARAM, P_TRIM, 2, 0, 0, sx);
        sx[n - 2] ^= 0x11;
        t_send(sx, n, 0);
        n = t_collect(rx, sizeof rx);
        CHECK(t_reply(rx, n, &seq, &req, &st, d, &dn) && seq == 13 && st == MSX_MALFORMED && !devcon_pop(c)
              && ((msx_stats() >> 16) & 255) == bad0 + 1, "bad checksum: malformed, nothing queued");
        n = t_request(14, 0x6F, 0, 0, 0, 0, sx);
        t_send(sx, n, 0);
        n = t_collect(rx, sizeof rx);
        CHECK(t_reply(rx, n, &seq, &req, &st, d, &dn) && st == MSX_UNKNOWN, "unknown request");
        const uint8_t other[8] = {0xF0, 0x43, 0x10, 0x4C, 0x00, 0x00, 0x7E, 0xF7};
        t_send(other, 8, 0);
        CHECK(msx_tx_count() == 0, "someone else's SysEx: no answer");
        unsigned w[80], k = 0;
        w[k++] = 0x04 | 0xF0 << 8 | 0x7D << 16 | 0x4D << 24;
        for (int i = 0; i < 70; i++) w[k++] = 0x04 | 0x01 << 8 | 0x02 << 16 | 0x03 << 24;
        w[k++] = 0x05 | 0xF7 << 8;
        for (unsigned i = 0; i < k; i++) msx_rx_word(w[i]);
        CHECK(msx_tx_count() == 0 && ((msx_stats() >> 16) & 255) == bad0 + 2, "overlong SysEx dropped");
        n = t_request(15, DC_SET_PARAM, P_TRIM, 3, 0, 0, sx);
        msx_rx_word(0x04 | 0xF0 << 8 | 0x7D << 16 | 0x4D << 24);
        msx_rx_word(0x09 | 0x90 << 8 | 60 << 16 | 100 << 24);      /* a note-on cuts it off */
        t_send(sx, n, 0);
        n = t_collect(rx, sizeof rx);
        CHECK(t_reply(rx, n, &seq, &req, &st, d, &dn) && seq == 15 && st == MSX_OK && devcon_pop(c) && c[2] == 3,
              "a status byte inside SysEx: dropped, the next request works");
        while (devcon_pop(c));
    }

    /* each sender has its own queue */
    {
        unsigned char rep[64];
        unsigned rl, refused = 0;
        for (unsigned i = 0; i < 33; i++)
        {
            n = t_request(i & 127, DC_ACTION, DA_SAVE_NOW, 0, 0, 0, sx);
            t_send(sx, n, 0);
            n = t_collect(rx, sizeof rx);
            if (t_reply(rx, n, &seq, &req, &st, d, &dn) && st == MSX_REFUSED) refused++;
        }
        CHECK(refused == 1, "MIDI queue full: refused (%u)", refused);
        CHECK(devcon_handle(0, DC_ACTION, DA_DOSE_RESET, 0, 0, 0, rep, &rl) == 1, "endpoint 0 queue still takes commands");
        unsigned got = 0, dose = 0;
        while (devcon_pop(c)) { got++; if (c[1] == DA_DOSE_RESET) dose = 1; }
        CHECK(got == 33 && dose, "both queues drained (%u)", got);
    }

    /* identity */
    {
        const uint8_t idr[6] = {0xF0, 0x7E, 0x7F, 0x06, 0x01, 0xF7};
        t_send(idr, 6, 0);
        n = t_collect(rx, sizeof rx);
        CHECK(n == 15 && rx[4] == 0x02 && rx[5] == 0x7D && rx[6] == 0x4D && rx[7] == 0x53 && rx[11] == FW_VERSION_MINOR
              && rx[14] == 0xF7, "universal identity reply");
    }

    /* the host not reading: replies beyond the queue are dropped, the queued ones stay whole */
    {
        unsigned dr0 = msx_stats() >> 24;
        for (unsigned i = 0; i < 6; i++)
        {
            n = t_request(20 + i, DC_GET_TELEMETRY, 0, 0, 0, 0, sx);
            t_send(sx, n, 0);
        }
        CHECK((msx_stats() >> 24) == dr0 + 2, "two replies dropped (%u)", (msx_stats() >> 24) - dr0);
        n = t_collect(rx, sizeof rx);
        unsigned off = 0, ok = 1;
        for (unsigned i = 0; i < 4 && ok; i++)
        {
            unsigned l = t_reply(rx + off, n - off, &seq, &req, &st, d, &dn);
            ok = l && seq == 20 + i && dn == 4 * (T_WORDS + TEL0_WORDS);
            off += l;
        }
        CHECK(ok && off == n, "four whole replies queued");
    }
    CHECK((msx_stats() & 0xFFFF) > 30, "request count %u", msx_stats() & 0xFFFF);
}

/* ---------------------------------------------------------------- the audio path */
static chanend_t hub_l, eq_l_in, hub_r, eq_r_in, eql_out, st_l_in, eqr_out, st_r_in, st_out, hub_ret;
static unsigned g_fs = 44100;

static void *th_eq_l(void *p) { (void) p; dsp_eq_task(eq_l_in, eql_out, 0); return 0; }
static void *th_eq_r(void *p) { (void) p; dsp_eq_task(eq_r_in, eqr_out, 1); return 0; }
static void *th_st(void *p) { (void) p; dsp_stereo_task(st_l_in, st_r_in, st_out); return 0; }
static void *th_an(void *p) { (void) p; dsp_analysis_task(); return 0; }

static unsigned s_frames_since_tick = 0;
void ups_test_sync(void);
/* the headset mic input (firmware 3.2): what the ADC delivers, and what goes to USB; with t_loop
 * a loopback plug feeds the output back at -20 dB (after the mic gain), as 24-bit samples with
 * a little noise */
static int32_t t_mic_in = 0, t_mic_out = 0, t_last_l = 0, t_last_r = 0;
static int t_loop = 0, t_loop_gain_db = -1000;
static double t_loop_k = 0.0;
static uint32_t t_noise = 1;
static void frame(int32_t l, int32_t r, int32_t *ol, int32_t *or_)
{
    unsigned s[2] = {(unsigned) l, (unsigned) r}, in[2] = {0, 0};
    if (t_loop)
    {
        int g = dl_mic_gain_override();
        double v;
        if (g < 0) g = 24;
        if (g != t_loop_gain_db)
        {
            t_loop_gain_db = g;
            t_loop_k = 0.1 * pow(10.0, g / 20.0);
        }
        t_noise = t_noise * 1664525u + 1013904223u;
        v = ((double) t_last_l + (double) t_last_r) * t_loop_k + (double)((int32_t) t_noise >> 17);
        if (v > 2147483000.0) v = 2147483000.0;
        if (v < -2147483000.0) v = -2147483000.0;
        t_mic_in = (int32_t)((int64_t) v & ~0xFFll);
    }
    in[0] = (unsigned) t_mic_in;
    UserBufferManagement(s, in);
    ups_test_sync();                            /* upsampling: the frame is ready, as on the chip */
    *ol = (int32_t) s[0];
    *or_ = (int32_t) s[1];
    t_mic_out = (int32_t) in[0];
    t_last_l = *ol;
    t_last_r = *or_;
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

static void test_audio_32(void);
static void test_audio_34(void);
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

    /* 9. DSD conversion off: DoP passes untouched even with EQ on, and the DAC decodes it */
    dl_set_param(P_DSD_PCM, 0, fb);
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
    CHECK(exact && dsp_dop_active() && !dsp_dsd_pcm(), "DoP bit-exact");
    run_silence(200);
    dl_set_param(P_EQ, 0, fb);

    /* 9b. firmware 3.5, conversion on (the default): DoP becomes PCM, the DAC stays in PCM mode,
     * and the DSP works on it. 0xEEEE = 75 % ones = half scale. */
    dl_set_param(P_DSD_PCM, 1, fb);
    settle();
    {
        int32_t pk_mute = 0;
        double s = 0;
        unsigned n = 0;
        for (int i = 0; i < 1200; i++)
        {
            unsigned m = (i & 1) ? 0xFA : 0x05;
            int32_t a = (int32_t)((m << 24) | (0xEEEEu << 8));
            frame(a, a, &ol, &or_);
            if (i >= 31 && i < 31 + DSD_FLUSH_FRAMES && abs(ol) > pk_mute) pk_mute = abs(ol);
            if (i >= 600) { s += ol / 2147483648.0; n++; }
        }
        dl_telemetry(tel);
        CHECK(dsp_dsd_pcm() && !dsp_dop_active() && !dsp_dop_seen(), "DSD to PCM: on, DAC left in PCM mode");
        CHECK(pk_mute == 0, "DSD to PCM: silent while the filter fills (peak %d)", pk_mute);
        CHECK(fabs(s / n - 0.5) < 1e-5, "DSD to PCM: 75 %% ones = %.6f (want 0.5)", s / n);
        CHECK((dl_status_flags() & ST_DSD_PCM) && ((tel[T_BITS] >> 9) & 3) == 3, "DSD to PCM: status and telemetry");
    }
    /* with the DSP on (mono), the converted DSD goes through it: left +0.5 and right -0.5 (25 %
     * ones) mix to 0 */
    dl_set_param(P_MONO, 1, fb);
    {
        double s = 0;
        unsigned n = 0;
        for (int i = 0; i < 6000; i++)
        {
            unsigned m = (i & 1) ? 0xFA : 0x05;
            int32_t a = (int32_t)((m << 24) | (0xEEEEu << 8)), b = (int32_t)((m << 24) | (0x8888u << 8));
            frame(a, b, &ol, &or_);
            if (i >= 5000) { s += fabs(ol / 2147483648.0) + fabs(or_ / 2147483648.0); n++; }
        }
        CHECK(dsp_processing() && dsp_dsd_pcm() && s / n < 0.001,
              "DSD to PCM through the DSP (mono): %.5f, processing %d", s / n, dsp_processing());
    }
    dl_set_param(P_MONO, 0, fb);
    /* back to PCM: conversion stops and PCM plays at its level again (test 8's limiter may still be
     * in its 10 s hold, so the path need not be bit-exact here) */
    run_silence(400);
    settle();
    g = sine_gain(1000, -20, 3, 0, 0);
    CHECK(!dsp_dsd_pcm() && !dsp_dop_seen() && fabs(g) < 0.1, "PCM after DSD: conversion off, 1 kHz at %.3f dB", g);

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
    test_audio_32();
}

/* ---------------------------------------------------------------- firmware 3.2 audio features */
static chanend_t ups_hub, ups_in;
static void *th_ups(void *p) { (void) p; dsp_ups_task(ups_in); return 0; }
void ups_test_sync(void);

/* mean square of the mic output over n frames of a mic input sine (amp dBFS) */
static double mic_run(double f, double amp_dbfs, unsigned n, unsigned warm)
{
    double a = pow(10.0, amp_dbfs / 20.0) * 2147483647.0, e = 0;
    int32_t ol, or_;
    for (unsigned i = 0; i < n + warm; i++)
    {
        t_mic_in = (int32_t)(a * sin(2 * M_PI * f * i / g_fs));
        frame(0, 0, &ol, &or_);
        if (i >= warm) e += (double) t_mic_out * t_mic_out;
    }
    return 10 * log10(e / n / (2147483647.0 * 2147483647.0 / 2) + 1e-30);
}

/* speech-like: 200 ms syllables of a sine, 100 ms pauses; returns the level the syllables come
 * out at (input level + the mic chain's gain over the run) */
static double mic_syllables(double f, double amp_dbfs, unsigned n, unsigned warm)
{
    double a = pow(10.0, amp_dbfs / 20.0) * 2147483647.0, e = 0, ein = 0;
    unsigned per = g_fs * 3 / 10, on = g_fs / 5;
    int32_t ol, or_;
    for (unsigned i = 0; i < n + warm; i++)
    {
        t_mic_in = ((i % per) < on) ? (int32_t)(a * sin(2 * M_PI * f * i / g_fs)) : 0;
        frame(0, 0, &ol, &or_);
        if (i >= warm) { e += (double) t_mic_out * t_mic_out; ein += (double) t_mic_in * t_mic_in; }
    }
    return amp_dbfs + 10 * log10(e / ein + 1e-30);
}

static double mic_noise(double amp_dbfs, unsigned n, unsigned warm, double *in_db)
{
    double a = pow(10.0, amp_dbfs / 20.0) * 2147483647.0 * 1.7320508, e = 0, ein = 0;
    int32_t ol, or_;
    for (unsigned i = 0; i < n + warm; i++)
    {
        t_noise = t_noise * 1664525u + 1013904223u;
        t_mic_in = (int32_t)(a * ((double)(int32_t) t_noise / 2147483648.0));
        frame(0, 0, &ol, &or_);
        if (i >= warm) { e += (double) t_mic_out * t_mic_out; ein += (double) t_mic_in * t_mic_in; }
    }
    *in_db = 10 * log10(ein / n / (2147483647.0 * 2147483647.0 / 2) + 1e-30);
    return 10 * log10(e / n / (2147483647.0 * 2147483647.0 / 2) + 1e-30);
}

static void test_upsampler(void)
{
    pthread_t t;
    unsigned i, k, ratio;
    int exact = 1;
    static double y[8 * 4410];
    unsigned n_out = 0;
    unsigned sio[2], adc[2];
    const double A = pow(10.0, -6 / 20.0) * 2147483647.0, f = 1000.0;
    static int32_t xin[4410 + 200];

    shim_chan_pair(&ups_hub, &ups_in);
    dsp_ups_register(ups_hub);
    pthread_create(&t, 0, th_ups, 0);
    /* ratios */
    ups_set_enable(0);
    CHECK(UserUpsRatio(44100) == 1, "off: x1");
    ups_set_enable(1);
    CHECK(UserUpsRatio(48000) == 8 && UserUpsRatio(96000) == 4 && UserUpsRatio(192000) == 2 && UserUpsRatio(384000) == 1
          && UserUpsRatio(88200) == 4 && UserUpsRatio(352800) == 1, "ratios to 352.8 / 384 kHz");
    ups_hold(UPS_HOLD_DOP, 1);
    CHECK(UserUpsRatio(48000) == 1, "held at the stream rate for DoP");
    ups_hold(UPS_HOLD_DOP, 0);
    ratio = UserUpsRatio(44100);
    CHECK(ratio == 8 && ups_i2s_fs() == 352800 && !UserUpsRestart(), "44.1 kHz -> 352.8 kHz");
    ups_set_enable(0);
    ups_tick(44100);
    CHECK(UserUpsRestart() == 1, "a change asks the hub to restart");
    ups_set_enable(1);
    ratio = UserUpsRatio(44100);
    UserBufferManagementInit(44100);
    dl_set_fs(44100);
    settle();                                   /* bit-exact path; the hub drives the upsampler */
    /* a 1 kHz sine at -6 dBFS through the hub as lib_xua's patched loop calls it */
    for (i = 0; i < 4410 + 200; i++)
        xin[i] = (int32_t)(A * sin(2 * M_PI * f * i / 44100.0));
    for (i = 0; i < 4410 + 200; i++)
    {
        sio[0] = sio[1] = (unsigned) xin[i];
        adc[0] = adc[1] = 0;
        UserBufferManagement(sio, adc);
        ups_test_sync();
        for (k = 0; k < ratio; k++)
        {
            /* phase 0 of each stream frame is the input itself, 49 frames late */
            if (k == 0 && i >= 64 && (int32_t) sio[0] != (xin[i - 49] & ~1)) exact = 0;
            if (i >= 200 && n_out < 8 * 4410) y[n_out++] = (int32_t) sio[0];   /* past the start-up */
            adc[0] = (unsigned)(int32_t)(1000 * (int) k);
            adc[1] = 0;
            UserUpsFrame(k, sio, adc);
        }
        if (i == 100)
            CHECK((int32_t) adc[0] == (1000 * 28) >> 3, "ADC averaged over the 8 frames: %d", (int32_t) adc[0]);
    }
    CHECK(exact, "x8: the original samples pass unchanged (but the last bit)");
    {
        /* fit the 352.8 kHz output with a 1 kHz sine: what is left is the filter's error */
        double sc = 0, ss = 0, scc = 0, sss = 0, scs = 0, sxc = 0, sxs = 0, e = 0, a, b, det, img = 0;
        for (i = 0; i < n_out; i++)
        {
            double c = cos(2 * M_PI * f * i / 352800.0), sn = sin(2 * M_PI * f * i / 352800.0);
            sc += c; ss += sn; scc += c * c; sss += sn * sn; scs += c * sn; sxc += y[i] * c; sxs += y[i] * sn;
        }
        det = scc * sss - scs * scs;
        a = (sxc * sss - sxs * scs) / det;
        b = (sxs * scc - sxc * scs) / det;
        for (i = 0; i < n_out; i++)
        {
            double r = y[i] - a * cos(2 * M_PI * f * i / 352800.0) - b * sin(2 * M_PI * f * i / 352800.0);
            e += r * r;
        }
        {
            /* the strongest image: 44.1 kHz - 1 kHz */
            double ic = 0, is = 0;
            for (i = 0; i < n_out; i++)
            {
                ic += y[i] * cos(2 * M_PI * 43100.0 * i / 352800.0);
                is += y[i] * sin(2 * M_PI * 43100.0 * i / 352800.0);
            }
            img = 2 * sqrt(ic * ic + is * is) / n_out;
        }
        e = 10 * log10(e / n_out / (a * a + b * b) * 2);
        img = 20 * log10(img / sqrt(a * a + b * b));
        CHECK(fabs(20 * log10(sqrt(a * a + b * b) / A)) < 0.001, "x8 gain %.5f dB", 20 * log10(sqrt(a * a + b * b) / A));
        CHECK(e < -120.0, "x8 error after a sine fit %.1f dB", e);
        CHECK(img < -125.0, "x8 image at 43.1 kHz %.1f dB", img);
    }
    CHECK(ups_misses() == 0, "no late frames: %u", ups_misses());
    /* DoP while upsampling, DSD conversion off: silence, and the controller holds the DAC at the
     * stream rate */
    dsp_set_dsd_pcm(0);
    {
        unsigned fb[2], quiet = 1;
        for (i = 0; i < 4000; i++)
        {
            unsigned m = (i & 1) ? 0xFA : 0x05;
            sio[0] = (m << 24) | 0x123400;
            sio[1] = (m << 24) | 0x567800;
            UserBufferManagement(sio, adc);
            ups_test_sync();
            if (i > 300 && sio[0] != 0) quiet = 0;
            if (i % 882 == 0) dl_tick(20, 1, fb);
        }
        CHECK(quiet && dsp_dop_seen() && !dsp_dop_active() && (ups_hold_bits() & UPS_HOLD_DOP) && UserUpsRestart(),
              "DoP while upsampling: silent, restart at x1 asked");
        CHECK(UserUpsRatio(44100) == 1, "DoP: x1 after the restart");
        UserBufferManagementInit(44100);
    }
    ups_hold(UPS_HOLD_DOP, 0);
    /* firmware 3.5, conversion on: DoP is PCM by the time it reaches the upsampler, so it keeps
     * upsampling and plays */
    dsp_set_dsd_pcm(1);
    UserUpsRatio(44100);
    UserBufferManagementInit(44100);
    {
        unsigned fb[2], loud = 0;
        for (i = 0; i < 4000; i++)
        {
            unsigned m = (i & 1) ? 0xFA : 0x05;
            sio[0] = (m << 24) | 0xEEEE00;
            sio[1] = (m << 24) | 0xEEEE00;
            UserBufferManagement(sio, adc);
            ups_test_sync();
            if (i > 1000 && sio[0] != 0) loud++;
            if (i % 882 == 0) dl_tick(20, 1, fb);
        }
        CHECK(loud > 2900 && dsp_dsd_pcm() && !(ups_hold_bits() & UPS_HOLD_DOP) && ups_ratio() > 1,
              "DSD to PCM while upsampling: plays, upsampled x%u (%u loud frames)", ups_ratio(), loud);
    }
    ups_set_enable(0);
    UserUpsRatio(44100);
    UserBufferManagementInit(44100);
    dl_set_fs(44100);
    settle();
}

static void test_audio_32(void)
{
    unsigned fb[2], r[DL_NREGS], tel[T_WORDS];
    int32_t ol, or_;
    double g, g2, a1, a2;

    dl_set_param(P_SWAP, 0, fb);
    dl_set_param(P_INV_R, 0, fb);
    dl_set_param(P_FILTER, DAC_FILTER_DEFAULT, fb);
    dl_host_volume(20, 20, 0);
    settle();

    /* 19. ten custom bands: the tenth (in the second cascade) works */
    {
        static const unsigned fq[10] = {60, 120, 250, 500, 1000, 2000, 3000, 5000, 8000, 14000};
        for (int i = 0; i < 10; i++)
            dl_set_band(i, BAND_PK, fq[i], (i == 9) ? 60 : -30, 2000);
        dl_set_param(P_CUSTOM_PREAMP, -60, fb);
        dl_set_param(P_CUSTOM_COUNT, 10, fb);
        dl_set_param(P_EQ, DSP_EQ_CUSTOM, fb);
        settle();
        g = sine_gain(14000, -20, 3, 0, 0);
        dl_set_param(P_CUSTOM_COUNT, 9, fb);
        settle();
        g2 = sine_gain(14000, -20, 3, 0, 0);
        CHECK(g - g2 > 5.5 && g - g2 < 6.5, "tenth band: +%.2f dB at 14 kHz", g - g2);
        a1 = sine_gain(1000, -20, 3, 0, 0);
        CHECK(a1 < -9.3 && a1 > -10.5, "ten bands: 1 kHz at %.2f dB (preamp -6, band -3, neighbours)", a1);
        dl_set_param(P_EQ, 0, fb);
        dl_set_param(P_CUSTOM_COUNT, 0, fb);
    }

    /* 20. personal EQ: +6 dB at 4 kHz in the left ear, the right ear 1 dB louder */
    {
        pers_eq_t e;
        unsigned w[PERS_WORDS];
        pers_default(&e);
        e.on = 1;
        e.bal = 2;
        e.gain[0][5] = 12;
        pers_pack(&e, w);
        dl_set_pers(w);
        settle();
        a1 = sine_gain(1000, -20, 1, 0, 0);
        a2 = sine_gain(4000, -20, 1, 0, 0);
        g = sine_gain(1000, -20, 2, 1, 0);
        g2 = sine_gain(4000, -20, 2, 1, 0);
        dl_dac_regs(r);
        dl_telemetry(tel);
        CHECK(fabs(a2 - a1 - 6.0) < 0.5, "personal EQ left 4 kHz: %+.2f dB", a2 - a1);
        CHECK(fabs(g2 - g) < 0.3, "personal EQ right 4 kHz: %+.2f dB", g2 - g);
        CHECK(fabs(a1 + 7.0) < 0.4 && fabs(g + 6.0) < 0.4, "pre-gain -6 dB, left 1 dB down: L %.2f R %.2f", a1, g);
        CHECK(r[DL_VOL_A] == 20 - 12 && (tel[T_STATUS] & ST_PERS_EQ), "giveback 6 dB: DAC %u", r[DL_VOL_A]);
        dl_set_param(P_PERS, 0, fb);
        settle();
        CHECK(!dsp_processing(), "personal EQ off: bit-exact again");
    }

    /* 21. speakers in a room: reflections and a decaying tail on top of the head model */
    dl_set_param(P_XFEED, 3, fb);
    settle();
    {
        static double er[66150];
        double e_dir = 0, e_ref = 0, e_t1 = 0, e_t2 = 0, e_t3 = 0;
        int best = -1;
        double bv = 0;
        for (int i = 0; i < 66150 + 10; i++)
        {
            frame(i == 10 ? 1000000000 : 0, 0, &ol, &or_);
            if (i >= 10) er[i - 10] = (double) or_;
            if (i >= 10 && i < 50) e_dir += (double) ol * ol;       /* the near ear's direct sound */
        }
        for (int i = 0; i < 66150; i++)
        {
            double v = er[i] * er[i];
            if (i < 40) { if (fabs(er[i]) > bv) { bv = fabs(er[i]); best = i; } }
            else if (i < 900) e_ref += v;
            else if (i >= 2205 && i < 6615) e_t1 += v;
            else if (i >= 26460 && i < 30870) e_t2 += v;
            else if (i >= 61740) e_t3 += v;
        }
        dl_telemetry(tel);
        dl_dac_regs(r);
        CHECK(best >= 9 && best <= 16, "speakers: far-ear direct sound after %d samples", best);
        CHECK(e_ref > 0.06 * e_dir && e_ref < 0.6 * e_dir, "far-ear reflections %.1f dB re the near ear's direct sound",
              10 * log10(e_ref / e_dir));
        CHECK(e_t1 > 1e-5 * e_dir, "reverb tail 50-150 ms: %.1f dB", 10 * log10(e_t1 / e_dir + 1e-30));
        CHECK(e_t2 < 1e-3 * e_t1 && e_t3 < 1e-9 * e_t1, "tail decays: %.1f dB at 0.6 s, %.1f dB at 1.4 s",
              10 * log10(e_t2 / e_t1 + 1e-30), 10 * log10(e_t3 / e_t1 + 1e-30));
        CHECK((tel[T_STATUS] & ST_SPEAKERS) && r[DL_VOL_A] == 20 - 6, "speakers status, 3 dB giveback: DAC %u", r[DL_VOL_A]);
        g = sine_gain(1000, -20, 3, 0, 0);
        CHECK(g > -6.0 && g < 1.0, "speakers mono 1 kHz: %.2f dB", g);
    }
    dl_set_param(P_XFEED, 0, fb);
    settle();

    /* 22. hearing-test bursts: three beeps, quiet, and again on a trigger */
    dl_set_param(P_GEN_FREQ, 1000, fb);
    dl_set_param(P_GEN_LEVEL, -20, fb);
    dl_set_param(P_GEN_CH, 1, fb);
    dl_set_param(P_GEN_MODE, GEN_BURST, fb);
    settle();
    run_silence(g_fs * 2);
    dl_set_param(P_GEN_TRIGGER, 1, fb);
    {
        double e[16];
        unsigned w = g_fs / 10, okk = 1;
        memset(e, 0, sizeof e);
        for (unsigned i = 0; i < 16 * w; i++)
        {
            frame(0, 0, &ol, &or_);
            e[i / w] += (double) ol * ol + (double) or_ * or_ * 1000.0;
        }
        for (int k = 0; k < 16; k++)
        {
            int on = (k < 12) && ((k / 2) % 2 == 0);
            double db = 10 * log10(e[k] / w / (2147483647.0 * 2147483647.0 / 2) + 1e-30);
            if (on && (db < -24 || db > -19.5)) okk = 0;
            if (!on && k != 2 && k != 6 && k != 10 && db > -60) okk = 0;      /* (ramps cross the edges) */
        }
        CHECK(okk, "burst: on %.1f dB, gap %.1f dB, after %.1f dB",
              10 * log10(e[0] / w / (2147483647.0 * 2147483647.0 / 2) + 1e-30),
              10 * log10(e[3] / w / (2147483647.0 * 2147483647.0 / 2) + 1e-30),
              10 * log10(e[14] / w / (2147483647.0 * 2147483647.0 / 2) + 1e-30));
    }
    dl_set_param(P_GEN_MODE, GEN_OFF, fb);
    dl_set_param(P_GEN_CH, 3, fb);
    settle();

    /* 23. display meters: a -10 dBFS sine on the left */
    {
        int lv[4];
        dsp_read_levels(lv);
        sine_gain(1000, -10, 1, 0, 0);
        dsp_read_levels(lv);
        CHECK(abs(lv[0] + 1000) < 30 && lv[1] == -100000 && abs(lv[2] + 1000) < 30 && lv[3] == -100000,
              "meters: RMS %d, peak %d, right %d", lv[0], lv[2], lv[1]);
        for (int k = 0; k < 3; k++)
            sine_gain(1000, -10, 1, 0, 0);
        dl_tick(20, 1, fb);
        dl_telemetry(tel);
        CHECK(abs((int)(tel[T_LEVELS] & 0xFFFF) - 100) <= 3 && (tel[T_LEVELS] >> 16) == 0xFFFF,
              "1 s levels: %u / %u", tel[T_LEVELS] & 0xFFFF, tel[T_LEVELS] >> 16);
    }

    /* 24. headset mic clean-up in the left EQ core */
    dsp_set_mic(1);
    dl_set_param(P_MIC_HPF, 1, fb);
    dl_set_param(P_MIC_GATE, 0, fb);
    dl_set_param(P_MIC_AGC, 0, fb);
    g = mic_run(1000, -30, g_fs / 2, g_fs / 5);
    g2 = mic_run(50, -30, g_fs / 2, g_fs / 5);
    CHECK(fabs(g + 30) < 0.3 && g2 - g < -10.5 && g2 - g > -14.0, "mic high-pass: 1 kHz %.2f dBFS, 50 Hz %.2f dB",
          g, g2 - g);
    dl_set_param(P_MIC_GATE, 1, fb);
    {
        double in_db, out_db;
        (void) mic_noise(-50, g_fs / 2, g_fs * 3, &in_db);   /* the floor is learnt in 1.5 s */
        out_db = mic_noise(-50, g_fs / 2, 0, &in_db);
        CHECK(out_db - in_db < -12.0, "gate on steady noise: %.1f dB", out_db - in_db);
        g = mic_run(1000, -20, g_fs / 4, g_fs / 20);
        CHECK(fabs(g + 20) < 1.0, "gate opens for speech: %.2f dBFS", g);
    }
    dl_set_param(P_MIC_GATE, 0, fb);
    dl_set_param(P_MIC_AGC, 1, fb);
    dl_set_param(P_MIC_TARGET, -20, fb);
    g = mic_syllables(1000, -6, g_fs * 3 / 10 * 4, g_fs * 3 / 10 * 6);
    CHECK(fabs(g + 12) < 1.5, "automatic level: -6 dBFS speech in, %.2f dBFS out (6 dB down at most)", g);
    g = mic_syllables(1000, -35, g_fs * 3 / 10 * 4, g_fs * 3 / 10 * 25);
    CHECK(fabs(g + 20) < 2.0, "automatic level: -35 dBFS speech in, %.2f dBFS out", g);
    g = mic_run(1000, -35, g_fs, g_fs * 2);
    CHECK(g > -22.5 && g < -18.5, "a steady hum after speech keeps the gain it had: %.2f dBFS", g);
    dl_telemetry(tel);
    CHECK((tel[T_MIC_PROC] & (7u << 17)) == ((1u << 17) | (1u << 19)) && (tel[T_MIC_PROC] >> 24) == 20,
          "mic telemetry %08x", tel[T_MIC_PROC]);
    dl_set_param(P_MIC_GATE, MIC_GATE_DEFAULT, fb);
    dl_set_param(P_MIC_AGC, MIC_AGC_DEFAULT, fb);
    t_mic_in = 0;

    /* 25. self-measurement through a (simulated) loopback plug */
    {
        unsigned b[MEAS_BLOCK_WORDS], st = 0, n = 0, okfr = 1, nmeas = 0;
        int worst = 0;
        dl_set_param(P_SWAP, 1, fb);
        dl_set_headset(1);
        t_loop = 1;
        dl_cmd(CMD_MEAS_START, fb);
        CHECK(fb[0] == FB_MEAS && fb[1] == 1, "measurement started");
        for (n = 0; n < 90u * g_fs; n++)
        {
            frame(0, 0, &ol, &or_);
            if ((n % 4410) == 0)
            {
                dl_telemetry(tel);
                st = tel[T_MEAS] & 0xFF;
                if (st == MS_DONE || st == MS_FAILED) break;
            }
        }
        t_loop = 0;
        t_mic_in = 0;
        dl_block(BLK_MEAS, b, MEAS_BLOCK_WORDS);
        CHECK(st == MS_DONE && ((b[0] >> 8) & 0xFF) == ME_NONE, "measurement done: state %u error %u after %.1f s",
              st, (b[0] >> 8) & 0xFF, (double) n / g_fs);
        for (int c = 0; c < 2; c++)
            for (int i = 0; i < MEAS_NF; i++)
            {
                int v = (int16_t)((b[8 + 16 * c + i / 2] >> (16 * (i & 1))) & 0xFFFF);
                if (meas_freq[i] > g_fs * 45 / 100) { if (v != -32768) okfr = 0; continue; }
                nmeas++;
                if (abs(v) > abs(worst)) worst = v;
                if (abs(v) > 20) okfr = 0;
            }
        CHECK(okfr && nmeas == 60, "flat response: worst %d cdB over %u points", worst, nmeas);
        CHECK((int16_t)(b[4] & 0xFFFF) < -8500 && (int16_t)(b[4] >> 16) < -8500, "THD+N 1 kHz: %.1f / %.1f dB",
              (int16_t)(b[4] & 0xFFFF) / 100.0, (int16_t)(b[4] >> 16) / 100.0);
        CHECK((int16_t)(b[5] & 0xFFFF) < -9500, "noise floor %.1f dBFS", (int16_t)(b[5] & 0xFFFF) / 100.0);
        CHECK(abs((int16_t)(b[6] & 0xFFFF)) < 10, "balance %d cdB", (int16_t)(b[6] & 0xFFFF));
        CHECK(abs((int)(b[2] & 0xFF) - 14) <= 2 && abs((int16_t)(b[3] & 0xFFFF) + 1200) < 300,
              "ranged: mic gain %u dB, 1 kHz at %.1f dBFS", b[2] & 0xFF, (int16_t)(b[3] & 0xFFFF) / 100.0);
        settle();
        dl_dac_regs(r);
        dl_telemetry(tel);
        CHECK(r[DL_PATH2] == 0x02 && dl_mic_gain_override() == -1 && !(tel[T_STATUS] & ST_MEASURING)
              && !dsp_processing(), "settings back after the measurement: path %02x", r[DL_PATH2]);
        /* without the plug it refuses */
        dl_set_headset(0);
        dl_cmd(CMD_MEAS_START, fb);
        for (n = 0; n < g_fs / 5; n++)
            frame(0, 0, &ol, &or_);
        dl_block(BLK_MEAS, b, MEAS_BLOCK_WORDS);
        CHECK((b[0] & 0xFF) == MS_FAILED && ((b[0] >> 8) & 0xFF) == ME_NO_PLUG, "no plug: state %u error %u",
              b[0] & 0xFF, (b[0] >> 8) & 0xFF);
        dl_set_param(P_SWAP, 0, fb);
        settle();
    }

    test_upsampler();
    test_audio_34();
}

/* ---------------------------------------------------------------- firmware 3.4 through the pipeline */
static void *th_conv(void *p) { (void) p; dsp_conv_task(); return 0; }
static chanend_t ns_a, ns_b;
static void *th_ns_isr(void *p)
{
    (void) p;
    while (1)
    {
        uint32_t w = s_chan_in_word(ns_b);
        s_chan_out_word(ns_b, ns_isr_word(w));
    }
    return 0;
}
static void *th_ns_poll(void *p) { (void) p; while (1) if (!ns_poll()) usleep(200); return 0; }

/* RMS of the left output over n frames, dBFS (sine-referenced); music and mic sines as given */
static double out_level(double f_mus, double mus_dbfs, double f_mic, double mic_dbfs, int syll, unsigned n, unsigned warm)
{
    double am = pow(10.0, mus_dbfs / 20.0) * 2147483647.0, ak = pow(10.0, mic_dbfs / 20.0) * 2147483647.0, e = 0;
    unsigned per = g_fs * 3 / 10, on = g_fs / 5;
    int32_t ol, or_;
    for (unsigned i = 0; i < n + warm; i++)
    {
        int32_t x = (mus_dbfs > -200) ? (int32_t)(am * sin(2 * M_PI * f_mus * i / g_fs)) : 0;
        t_mic_in = (mic_dbfs > -200 && (!syll || (i % per) < on)) ? (int32_t)(ak * sin(2 * M_PI * f_mic * i / g_fs)) : 0;
        frame(x, x, &ol, &or_);
        if (i >= warm) e += (double) ol * ol;
    }
    t_mic_in = 0;
    return 10 * log10(e / n / (2147483647.0 * 2147483647.0 / 2) + 1e-30);
}

static void conv_send_delta(unsigned kind, unsigned paths, unsigned fs_ir, float v)
{
    unsigned send = dl_conv_load(kind, paths, 64, fs_ir, 0), w[64];
    memset(w, 0, sizeof w);
    for (unsigned p = 0; p < paths; p++)            /* tap 0 of every path: v, the rest 0 */
    {
        unsigned q = (unsigned)(int)(v * 32768.0f) & 0xFFFF;
        w[p / 2] |= q << (16 * (p & 1));
    }
    for (unsigned i = 0; i < (send * paths + 1) / 2; i += 64)
    {
        unsigned n = (send * paths + 1) / 2 - i;
        dl_conv_data(w, n > 64 ? 64 : n);
        memset(w, 0, sizeof w);
    }
    dl_conv_done();
    for (int k = 0; k < 200 && conv_state() != CONV_ST_READY; k++)
        usleep(2000);
}

static void test_audio_34(void)
{
    unsigned fb[2], r[DL_NREGS], tel[T_WORDS];
    pthread_t tc, tn1, tn2;
    double g, a, b;

    dl_set_param(P_UPSAMPLE, 0, fb);
    dl_host_volume(20, 20, 0);
    settle();
    CHECK(!dsp_processing(), "3.4: starts bit-exact");

    /* 30. character: tube, unity for small signals, in the status and telemetry */
    dl_set_param(P_CHAR, CHAR_TUBE, fb);
    dl_set_param(P_CHAR_DRIVE, 50, fb);
    settle();
    g = sine_gain(1000, -40, 3, 0, 0);
    dl_telemetry(tel);
    CHECK(dsp_processing() && fabs(g) < 0.4 && (dl_status_flags() & ST_CHAR) && (tel[T_CHAR] & 0xFF) == CHAR_TUBE
          && ((tel[T_CHAR] >> 8) & 0xFF) == 50, "tube in the chain, %.2f dB at -40 dBFS", g);
    dl_set_param(P_CHAR, CHAR_OFF, fb);
    settle();
    CHECK(!dsp_processing(), "character off: bit-exact again");

    /* 31. convolution: a 48 kHz IR (a tap of 0.5) built for the 44.1 kHz stream on its own thread */
    pthread_create(&tc, 0, th_conv, 0);
    usleep(5000);
    conv_send_delta(CONV_KIND_EQ2, 2, 48000, 0.5f);
    settle();
    g = sine_gain(1000, -20, 3, 0, 0);
    dl_dac_regs(r);
    dl_telemetry(tel);
    CHECK(conv_ready_for(44100) && (dl_status_flags() & ST_CONV) && fabs(g + 1.0) < 0.15,
          "EQ2 IR in the chain: %.2f dB (the loudest frequency 1 dB under full scale)", g);
    CHECK(r[DL_VOL_A] == 30 && (int) tel[T_CONV_NORM] > 480 && (int) tel[T_CONV_NORM] < 520,
          "the engine raised the IR %.2f dB, the DAC turns down by as much (%u)", (int) tel[T_CONV_NORM] / 100.0, r[DL_VOL_A]);
    CHECK((tel[T_CONV] & 0xF) == CONV_ST_READY && (tel[T_CONV_INFO] & 0xFFFF) == 3072 && (tel[T_CONV_INFO] >> 25) == 44,
          "conv telemetry %08x %08x", tel[T_CONV], tel[T_CONV_INFO]);
    /* a measured room replaces the speakers simulation */
    dl_set_param(P_XFEED, 3, fb);
    conv_send_delta(CONV_KIND_ROOM_SYM, 2, 44100, 0.5f);
    settle();
    CHECK(conv_ready_for(44100) && !dsp_speakers_active() && (dl_status_flags() & ST_CONV), "room IR: no simulated room");
    dl_set_param(P_XFEED, 0, fb);
    /* a new rate wants the IR again; a pause doesn't */
    (void) dl_take_conv_reload();
    dl_set_fs(0);
    CHECK(!dl_take_conv_reload(), "a pause keeps the IR");
    dl_set_fs(48000);
    CHECK(dl_take_conv_reload() && conv_state() == CONV_ST_STALE, "48 kHz: send it again");
    dl_set_fs(44100);
    CHECK(dl_take_conv_reload(), "back to 44.1 kHz: again");
    conv_send_delta(CONV_KIND_EQ2, 2, 48000, 0.5f);
    settle();
    CHECK(conv_ready_for(44100), "rebuilt");
    dl_conv_off();
    settle();
    CHECK(!dsp_processing() && !(dl_status_flags() & ST_CONV), "IR off: bit-exact again");

    /* 32. a game: the mix stage on, its sounds over silence */
    dl_set_param(P_GAME_ON, 1, fb);
    settle();
    dl_set_param(P_SFX, SFX_START, fb);
    a = out_level(0, -1000, 0, -1000, 0, g_fs / 2, 0);
    CHECK(dsp_processing() && dl_generator_on() && a > -40 && a < -26, "game sound at %.1f dBFS", a);
    dl_set_param(P_GAME_ON, 0, fb);
    settle();
    CHECK(!dsp_processing(), "game over: bit-exact again");

    /* 33. a call with a headset: your voice in the headphones 20 dB down */
    dsp_set_mic(1);
    dl_set_param(P_MIC_GATE, 0, fb);
    dl_set_param(P_MIC_AGC, 0, fb);
    dl_set_headset(1);
    dl_set_param(P_CALL, 1, fb);
    dl_set_param(P_SIDETONE, -20, fb);
    settle();
    a = out_level(0, -1000, 1000, -20, 0, g_fs / 2, g_fs / 4);
    CHECK(a > -41.5 && a < -38.5, "sidetone at %.1f dBFS (mic at -20)", a);
    dl_set_param(P_CALL, 0, fb);

    /* 34. awareness: the music 15 dB down while you talk, back when you stop */
    dl_set_param(P_AWARE, 1, fb);
    dl_set_param(P_DUCK_DB, 15, fb);
    settle();
    b = out_level(700, -20, 0, -1000, 0, g_fs / 2, g_fs);
    a = out_level(700, -20, 1100, -20, 1, g_fs / 2, g_fs / 2);
    CHECK(b - a > 12 && b - a < 17 && (dl_status_flags() & ST_DUCKED), "talking: music %.1f dB down", b - a);
    g = out_level(700, -20, 0, -1000, 0, g_fs / 2, 4 * g_fs);   /* 1.2 s hold, then the release */
    CHECK(fabs(g - b) < 1.0 && !(dl_status_flags() & ST_DUCKED), "quiet: music back (%.1f dB)", g - b);
    /* talk-through: the room in while ducked */
    dl_set_param(P_AWARE, 2, fb);
    dl_set_param(P_TALK_DB, 0, fb);
    a = out_level(0, -1000, 1100, -20, 1, g_fs / 2, g_fs / 2);
    CHECK(a > -27 && a < -20, "talk-through: the mic at %.1f dBFS", a);
    dl_set_param(P_AWARE, 0, fb);
    dl_set_headset(0);
    settle();

    /* 35. the mic through the noise suppressor (another thread here, tile 0 on the chip) */
    shim_chan_pair(&ns_a, &ns_b);
    dsp_ns_register(ns_a);
    pthread_create(&tn1, 0, th_ns_isr, 0);
    pthread_create(&tn2, 0, th_ns_poll, 0);
    {
        double in_db, off_db, on_db, lp = 0;
        int32_t ol, or_;
        unsigned n = g_fs, warm = g_fs / 2;
        off_db = 0;
        for (int pass = 0; pass < 2; pass++)
        {
            double e = 0, ein = 0;
            if (pass == 1)
            {
                ns_request(1);
                for (int k = 0; k < 100 && !ns_ready(); k++)
                    usleep(1000);
                dl_set_param(P_NS_ROUTE, 1, fb);
            }
            for (unsigned i = 0; i < n + warm; i++)
            {
                t_noise = t_noise * 1664525u + 1013904223u;
                lp += 0.05 * ((double)(int32_t) t_noise / 2147483648.0 - lp);
                t_mic_in = (int32_t)(lp * 0.1 * 2147483648.0);
                frame(0, 0, &ol, &or_);
                if (i >= warm) { e += (double) t_mic_out * t_mic_out; ein += (double) t_mic_in * t_mic_in; }
            }
            in_db = 10 * log10(ein);
            if (pass == 0) off_db = 10 * log10(e) - in_db;
            else on_db = 10 * log10(e) - in_db;
        }
        t_mic_in = 0;
        dl_telemetry(tel);
        CHECK(ns_ready() && on_db < off_db - 10 && (tel[T_AWARE] & 0x80) && (dl_status_flags() & ST_NS),
              "noise suppressor: room noise %.1f dB without, %.1f dB with", off_db, on_db);
        dl_set_param(P_NS_ROUTE, 0, fb);
        ns_request(0);
    }
    dl_set_param(P_MIC_GATE, MIC_GATE_DEFAULT, fb);
    dl_set_param(P_MIC_AGC, MIC_AGC_DEFAULT, fb);
    settle();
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
        dsp_set_mic_opts(1, 0, 0, -20);             /* high-pass only: the DC goes, the level stays */
        for (unsigned i = 0; i < 48000; i++)
        {
            out[0] = out[1] = 0;
            in[0] = (unsigned) (int32_t) (0x10000000 + (int32_t) (0x01000000 * sin(2 * M_PI * 1000.0 * i / 48000)));
            in[1] = (unsigned) (int32_t) (1234567 << 8);
            UserBufferManagement(out, in);
        }
        q1 = dsp_remote_level(lv);
        CHECK(q1 - q0 == 48000 / 256 && lv[0] == 1234567, "remote level %d after %u blocks", lv[0], q1 - q0);
        {
            int32_t mx = 0, mn = 0;
            for (unsigned i = 0; i < 480; i++)
            {
                out[0] = out[1] = 0;
                in[0] = (unsigned) (int32_t) (0x10000000 + (int32_t) (0x01000000 * sin(2 * M_PI * 1000.0 * i / 48000)));
                in[1] = 0;
                UserBufferManagement(out, in);
                if ((int32_t) in[0] > mx) mx = (int32_t) in[0];
                if ((int32_t) in[0] < mn) mn = (int32_t) in[0];
            }
            CHECK(mx < 0x01100000 && mn > -0x01100000 && mx > 0x00F00000, "mic DC removed: %d ... %d", mn, mx);
        }
        CHECK(dsp_mic_peak() > (0x01000000 >> 1) * 9 / 10, "mic peak");
        dsp_set_mic(0);
        for (unsigned i = 0; i < 512; i++)
        {
            in[0] = 0x10000000; in[1] = 0;
            UserBufferManagement(out, in);
        }
        CHECK(in[0] == 0, "mic gated: %d", (int32_t) in[0]);
        dsp_set_mic_opts(MIC_HPF_DEFAULT, MIC_GATE_DEFAULT, MIC_AGC_DEFAULT, -20);
        UserBufferManagementInit(44100);
    }
}

void test_34(int *pass, int *fail);
void test_35(int *pass, int *fail);

int main(void)
{
    test_profile();
    test_buttons();
    test_display();
    test_hostvol();
    test_store();
    test_devcon();
    test_midi();
    test_headset();
#ifndef NO_T34
    test_34(&s_pass, &s_fail);
#endif
    test_35(&s_pass, &s_fail);
    test_audio();
    printf("%d passed, %d failed\n", s_pass, s_fail);
    return s_fail ? 1 : 0;
}
