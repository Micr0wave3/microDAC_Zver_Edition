// MagSafe hi-fi DAC, firmware 3.4 (rev 3.2 board): board controller on tile 0.
//
// One task, polled every 5 ms, client of the DAC controller on tile 1 (board_if.h):
//   - the five media buttons (port 8D), sent to the phone as USB HID consumer keys, with PLAY
//     doubling as a modifier for the on-board settings (buttons.c)
//   - the phone's volume from lib_xua's endpoint-0 state, forwarded to the DAC (hostvol.c)
//   - the settings store in flash: per-headphone profiles, custom EQ, listening dose
//     (settings_store.c)
//   - the USB dev console's command queue and telemetry snapshot (devcon.c)
//   - the TPS25751 USB-C PD controller (U14): configuration (patch bundle) at power-up, then the
//     phone port kept a USB device (UFP) and, with a charger on J4, a power-role swap so the
//     board sources 5 V to the phone (charge-through)
//   - the status LEDs (D7 red, D89 green, D90 blue; one RGB LED before rev 3.2) through the TCA6408A I/O expander (U15)
//   - rev 2.5: the spectrum display (U16; IS31FL3737B since rev 3.2), 40 frames a second from the analyser's
//     octave bands on tile 1 (display.c); NEXT + PREV held 5 s turns it on or off
//   - rev 3.0: the headset remote's keys (EV_REMOTE from tile 1, headset.c) join the board's
//     own keys in the HID report; the mic settings are kept in flash next to the display's
//   - firmware 3.2: the options word (upsampling, mic clean-up, display mode and overlays) and
//     the personal EQ in flash; the display's modes and overlays (volume, EQ curve, charging,
//     clipping); the self-measurement's results for the console
//   - firmware 3.4: the impulse responses in flash (ir_store.c), uploaded through the console and
//     streamed to tile 1's convolution engine; the newer settings in the store's second ring
//     (character, awareness, sidetone, game sounds, the IR in use, best scores); when the mic goes
//     through the noise suppressor (ns.c, its own thread here); the games (games.c): VOL+ and
//     VOL- held 2 s, the display shows them and the keys play them
//
// Buttons (10k pull-ups, switches to GND; rev 3.0 order, the keys moved to the top-left cross):
//   8D bit 3  X0D39  pin 47  play/pause  8D bit 6  X0D42  pin 48  next
//   8D bit 4  X0D40  pin 46  vol+        8D bit 7  X0D43  pin 51  previous
//   8D bit 5  X0D41  pin 50  vol-
// Bits 0-2 of 8D share pins with 1M (unused) and with 1N/1O, the I2C lines declared in
// audiohw.xc. A narrower port always wins its pin, so I2C keeps working; those bits are masked.
//
// LED: green = playing up to 48 kHz, blue = hi-res PCM, magenta = DSD (DoP), cyan = test
// generator, off = idle or no plug. Yellow blip every 4 s = charging the phone through J4; red
// blip every 8 s = this week's listening dose is used up. Flashes acknowledge settings (README).

#include <xs1.h>
#include <platform.h>
#include <stdint.h>
#include <stddef.h>
#include <timer.h>
#include "i2c.h"
#include "board.h"
#include "board_if.h"
#include "hid_buttons.h"
#include "buttons.h"
#include "hostvol.h"
#include "profile.h"
#include "settings_store.h"
#include "devcon.h"
#include "midi_sysex.h"
#include "tps25751_patch.h"
#include "display.h"
#include "ir_store.h"
#include "ns.h"
#include "games.h"

on tile[0]: in port p_buttons = XS1_PORT_8D;

#define POLL_TICKS          (BTN_POLL_MS * XS1_TIMER_KHZ)
#define P_PLAY              (1u << HID_BIT_PLAY)

/* Headset settings share the display's word in the settings store (display.c uses bits 0-1,
 * 8-11, 16-27): bits 2-7 mic gain + 1 (0 = build default), bit 12 mic off, bit 13 remote off */
#define UI_MIC_GAIN_SHIFT   (2)
#define UI_MIC_GAIN_MASK    (0x3Fu << UI_MIC_GAIN_SHIFT)
#define UI_MIC_OFF          (1u << 12)
#define UI_REMOTE_OFF       (1u << 13)
#define UI_HEADSET_BITS     (UI_MIC_GAIN_MASK | UI_MIC_OFF | UI_REMOTE_OFF)

static unsigned s_hs_ui = 0;

/* firmware 3.2 options word in the settings store: each bit (or field) says how a setting differs
 * from the build default, so an empty word is every default. Bits 16-23: the display (display.h). */
#define OPT_UPSAMPLE        (1u << 0)
#define OPT_MIC_HPF         (1u << 1)
#define OPT_MIC_GATE        (1u << 2)
#define OPT_MIC_AGC         (1u << 3)
#define OPT_MIC_TARGET_SHIFT (4)        /* 0 = -20 dBFS, n = -(9 + n) dBFS */
#define OPT_MIC_TARGET_MASK (0x1Fu << OPT_MIC_TARGET_SHIFT)
#define OPT_DSD_PCM         (1u << 9)   /* firmware 3.5 */
#define OPT_DISP_SHIFT      (16)
static unsigned s_opts = 0;

static int opt_flag(unsigned bit, int def)
{
    return (s_opts & bit) ? !def : def;
}

static int opt_target(void)
{
    unsigned n = (s_opts & OPT_MIC_TARGET_MASK) >> OPT_MIC_TARGET_SHIFT;
    return n ? -(9 + (int) n) : -20;
}

static unsigned opts_word(void)
{
    return (s_opts & ~(0xFFu << OPT_DISP_SHIFT)) | (disp_opts() << OPT_DISP_SHIFT);
}

/* one tile-1 option into the word; 1 if the key is one of them */
static int opt_set(unsigned key, int v)
{
    unsigned bit;
    int def;
    switch (key)
    {
        case P_UPSAMPLE:    bit = OPT_UPSAMPLE; def = UPSAMPLE_DEFAULT; break;
        case P_MIC_HPF:     bit = OPT_MIC_HPF;  def = MIC_HPF_DEFAULT; break;
        case P_MIC_GATE:    bit = OPT_MIC_GATE; def = MIC_GATE_DEFAULT; break;
        case P_MIC_AGC:     bit = OPT_MIC_AGC;  def = MIC_AGC_DEFAULT; break;
        case P_DSD_PCM:     bit = OPT_DSD_PCM;  def = DSD_PCM_DEFAULT; break;
        case P_MIC_TARGET:
        {
            int t = (v > -10) ? -10 : (v < -30) ? -30 : v;
            s_opts &= ~OPT_MIC_TARGET_MASK;
            if (t != -20)
                s_opts |= (unsigned)(-t - 9) << OPT_MIC_TARGET_SHIFT;
            return 1;
        }
        default:
            return 0;
    }
    if ((v != 0) != (def != 0))
        s_opts |= bit;
    else
        s_opts &= ~bit;
    return 1;
}

/* the personal EQ for tile 1 and the console */
static void send_pers(client interface dac_if i_dac)
{
    unsigned w[PERS_WORDS];
    store_pers(w);
    i_dac.set_pers(w, PERS_WORDS);
    devcon_publish_block(BLK_PERS, w, PERS_WORDS);
}

static unsigned ui_word(void)
{
    return (disp_ui() & ~UI_HEADSET_BITS) | s_hs_ui;
}

/* one headset parameter into the stored bits */
static void hs_ui_set(unsigned key, int v)
{
    if (key == P_MIC_GAIN)
    {
        unsigned g = (v < 0) ? 0 : (v > 42) ? 42 : (unsigned) v;
        s_hs_ui = (s_hs_ui & ~UI_MIC_GAIN_MASK) | ((g + 1) << UI_MIC_GAIN_SHIFT);
    }
    else if (key == P_MIC)
        s_hs_ui = v ? (s_hs_ui & ~UI_MIC_OFF) : (s_hs_ui | UI_MIC_OFF);
    else if (key == P_REMOTE)
        s_hs_ui = v ? (s_hs_ui & ~UI_REMOTE_OFF) : (s_hs_ui | UI_REMOTE_OFF);
}

/* port 8D pin state (1 = pressed) -> HID report bits */
static unsigned pins_to_hid(unsigned down)
{
    unsigned h = 0;
    if (down & (1 << 3)) h |= 1 << HID_BIT_PLAY;
    if (down & (1 << 4)) h |= 1 << HID_BIT_VOLUP;
    if (down & (1 << 5)) h |= 1 << HID_BIT_VOLDN;
    if (down & (1 << 6)) h |= 1 << HID_BIT_NEXT;
    if (down & (1 << 7)) h |= 1 << HID_BIT_PREV;
    return h;
}

/* ---------------------------------------------------------------- TPS25751 (I2C target port)
 * Register write: [reg][byte count][data, little-endian]. Read: [reg], repeated start, then the
 * byte count followed by the data. 4CC tasks: input data to DATA1 (0x09), the four ASCII
 * characters to CMD1 (0x08); CMD1 reads 0 when done, '!CMD' if unknown; result in DATA1[0]. */
#define PD_REG_MODE         (0x03)
#define PD_REG_CMD1         (0x08)
#define PD_REG_DATA1        (0x09)
#define PD_REG_STATUS       (0x1A)  /* [0] plug present  [6] data role, 1 = DFP */
#define PD_REG_PD_STATUS    (0x40)  /* [6] present PD power role, 1 = source */
#define PD_REG_GPIO_STATUS  (0x72)  /* [1] GPIO1 = CHG_DET, charger on J4 */

static int pd_write(client interface i2c_master_if i2c, unsigned reg, const uint8_t data[], unsigned n)
{
    uint8_t buf[2 + 16];
    size_t sent = 0;
    if (n > 16)
        return -1;
    buf[0] = reg;
    buf[1] = n;
    for (unsigned i = 0; i < n; i++)
        buf[2 + i] = data[i];
    if (i2c.write(I2C_ADDR_TPS25751, buf, n + 2, sent, 1) != I2C_ACK || sent != n + 2)
        return -1;
    return 0;
}

static int pd_read(client interface i2c_master_if i2c, unsigned reg, uint8_t data[], unsigned n)
{
    uint8_t r[1];
    uint8_t buf[1 + 16];
    size_t sent = 0;
    if (n > 16)
        return -1;
    r[0] = reg;
    if (i2c.write(I2C_ADDR_TPS25751, r, 1, sent, 0) != I2C_ACK)
    {
        i2c.send_stop_bit();                    /* without a stop the master stays locked to us */
        return -1;
    }
    if (i2c.read(I2C_ADDR_TPS25751, buf, n + 1, 1) != I2C_ACK)
        return -1;
    for (unsigned i = 0; i < n; i++)
        data[i] = buf[1 + i];
    return 0;
}

static int pd_mode_is(client interface i2c_master_if i2c, const char m[])
{
    uint8_t d[4];
    if (pd_read(i2c, PD_REG_MODE, d, 4) != 0)
        return 0;
    return d[0] == m[0] && d[1] == m[1] && d[2] == m[2] && d[3] == m[3];
}

/* Run a 4CC task. Returns DATA1[0] (0 = success), or -1 on a bus error, -2 unknown, -3 timeout */
static int pd_cmd(client interface i2c_master_if i2c, const char cmd[], const uint8_t in[], unsigned n_in,
                  unsigned timeout_ms)
{
    uint8_t c[4];
    uint8_t out[1];
    unsigned t;
    if (n_in && pd_write(i2c, PD_REG_DATA1, in, n_in) != 0)
        return -1;
    c[0] = cmd[0]; c[1] = cmd[1]; c[2] = cmd[2]; c[3] = cmd[3];
    if (pd_write(i2c, PD_REG_CMD1, c, 4) != 0)
        return -1;
    for (t = 0; t < timeout_ms; t += 5)
    {
        delay_milliseconds(5);
        if (pd_read(i2c, PD_REG_CMD1, c, 4) != 0)
            continue;
        if (c[0] == 0 && c[1] == 0 && c[2] == 0 && c[3] == 0)
            break;
        if (c[0] == '!' && c[1] == 'C' && c[2] == 'M' && c[3] == 'D')
            return -2;
    }
    if (t >= timeout_ms)
        return -3;
    if (pd_read(i2c, PD_REG_DATA1, out, 1) != 0)
        return -1;
    return out[0];
}

/* Patch-bundle burst load ('PBMs', raw writes to a burst address, 'PBMc').
 * Returns 0 when the controller reports 'APP ', 1 if no bundle is compiled in, < 0 on errors. */
static int pd_load_patch(client interface i2c_master_if i2c)
{
    uint8_t in[6];
    uint8_t buf[64];
    size_t sent;
    unsigned size = TPS25751_PATCH_SIZE;
    int r;

    if (pd_mode_is(i2c, "APP "))
        return 0;                                   /* already configured (warm restart) */
    if (size == 0)
        return 1;
    in[0] = size & 0xFF;
    in[1] = (size >> 8) & 0xFF;
    in[2] = (size >> 16) & 0xFF;
    in[3] = (size >> 24) & 0xFF;
    in[4] = I2C_ADDR_PD_BURST;                      /* burst target address */
    in[5] = 0x32;                                   /* 5 s timeout, 100 ms units */
    r = pd_cmd(i2c, "PBMs", in, 6, 1000);
    if (r != 0)
        return -10 - r;
    for (unsigned off = 0; off < size; off += 64)
    {
        unsigned n = size - off;
        if (n > 64) n = 64;
        for (unsigned i = 0; i < n; i++)
            buf[i] = tps25751_patch[off + i];
        sent = 0;
        if (i2c.write(I2C_ADDR_PD_BURST, buf, n, sent, 1) != I2C_ACK || sent != n)
        {
            (void) pd_cmd(i2c, "PBMe", in, 0, 500);  /* abandon: the controller stays in PTCH */
            return -20;
        }
    }
    delay_milliseconds(1);
    r = pd_cmd(i2c, "PBMc", in, 0, 2000);
    if (r != 0)
        return -30 - r;
    for (int i = 0; i < 20; i++)
    {
        if (pd_mode_is(i2c, "APP "))
            return 0;
        delay_milliseconds(10);
    }
    return -40;
}

/* ---------------------------------------------------------------- LED (TCA6408A) */
#define LED_R               (1)
#define LED_G               (2)
#define LED_B               (4)
#define LED_Y               (LED_R | LED_G)
#define LED_C               (LED_G | LED_B)
#define LED_M               (LED_R | LED_B)
#define LED_W               (LED_R | LED_G | LED_B)

static void exp_write(client interface i2c_master_if i2c, unsigned reg, unsigned val)
{
    uint8_t b[2];
    size_t sent = 0;
    b[0] = reg;
    b[1] = val;
    (void) i2c.write(I2C_ADDR_TCA6408A, b, 2, sent, 1);
}

/* P0-P2 drive the LED cathodes (low = on). P3-P7 are not connected: they are driven high as
 * outputs too, so no input floats. Rewritten every second so the expander is right even if
 * its two supplies came up in an awkward order. */
static void led_init(client interface i2c_master_if i2c, unsigned color)
{
    exp_write(i2c, 0x01, 0xFF & ~color);            /* output register before the direction */
    exp_write(i2c, 0x02, 0x00);                     /* no input inversion */
    exp_write(i2c, 0x03, 0x00);                     /* all eight pins outputs */
}

/* Flash queue: each entry = color, on time, off time (in 5 ms ticks) */
#define FQ_LEN              (12)
typedef struct { unsigned color[FQ_LEN], on[FQ_LEN], off[FQ_LEN]; unsigned head, n, phase, left; } flashq_t;

static void fq_add(flashq_t &q, unsigned color, unsigned count, unsigned on_ms, unsigned off_ms)
{
    for (unsigned i = 0; i < count && q.n < FQ_LEN; i++)
    {
        unsigned k = (q.head + q.n) % FQ_LEN;
        q.color[k] = color;
        q.on[k] = on_ms / 5;
        q.off[k] = off_ms / 5;
        q.n++;
    }
}

/* Color the queue wants now, or -1 if it is empty. Advances one tick. */
static int fq_tick(flashq_t &q)
{
    int c;
    if (q.n == 0)
        return -1;
    if (q.left == 0)
    {
        if (q.phase == 0) { q.phase = 1; q.left = q.on[q.head]; }
        else if (q.phase == 1) { q.phase = 2; q.left = q.off[q.head]; }
        else
        {
            q.phase = 0;
            q.head = (q.head + 1) % FQ_LEN;
            q.n--;
            return (q.n == 0) ? -1 : 0;
        }
    }
    c = (q.phase == 1) ? (int) q.color[q.head] : 0;
    q.left--;
    return c;
}

static void feedback(flashq_t &fq, unsigned code, unsigned n)
{
    switch (code)
    {
        case FB_EQ:
            if (n == 0) fq_add(fq, LED_R, 1, 200, 200);
            else fq_add(fq, LED_W, n, 120, 180);
            break;
        case FB_XFEED:
            if (n == 0) fq_add(fq, LED_R, 1, 200, 200);
            else fq_add(fq, LED_C, n + 1, 150, 150);    /* bs2b: 2, head model: 3, speakers: 4 */
            break;
        case FB_TRIM:
            if (n) fq_add(fq, LED_R, 1, 200, 100);
            else fq_add(fq, LED_W, 1, 60, 60);
            break;
        case FB_LOAD:
            fq_add(fq, LED_C, n + 1, 150, 200);
            break;
        case FB_LOUD:
            if (n) fq_add(fq, LED_Y, 2, 150, 150);
            else fq_add(fq, LED_R, 1, 200, 200);
            break;
        case FB_COMP:
            if (n) fq_add(fq, LED_M, 2, 150, 150);
            else fq_add(fq, LED_R, 1, 200, 200);
            break;
        case FB_DOSE_RESET:
            fq_add(fq, LED_W, 1, 800, 200);
            break;
        case FB_OVERLOAD:
            fq_add(fq, LED_R, 2, 80, 80);
            break;
        case FB_PROFILE:
            if (n == 1) fq_add(fq, LED_G, 2, 120, 120);   /* known headphone */
            else fq_add(fq, LED_W, 1, 300, 200);          /* new headphone, defaults */
            break;
        case FB_MEAS:
            if (n == 1) fq_add(fq, LED_B, 2, 150, 150);         /* started */
            else if (n == 0) fq_add(fq, LED_G, 3, 150, 150);    /* done */
            else fq_add(fq, LED_R, 3, 150, 150);                /* failed */
            break;
        case FB_GAME:
            if (n) fq_add(fq, LED_G, 3, 60, 60);          /* game menu */
            else fq_add(fq, LED_W, 1, 150, 100);
            break;
        case FB_DISPLAY:
            if (n == 2) fq_add(fq, LED_R, 3, 80, 120);    /* no display driver on this board */
            else if (n == 0) fq_add(fq, LED_R, 1, 200, 200);
            break;                                      /* on: the display's own sweep says so */
        default:
            break;
    }
}

/* ---------------------------------------------------------------- spectrum display (IS31FL3737B) */
static int is31_write(client interface i2c_master_if i2c, unsigned reg, const uint8_t d[], unsigned n)
{
    uint8_t buf[1 + 16];
    size_t sent = 0;
    if (n > 16)
        return -1;
    buf[0] = reg;
    for (unsigned i = 0; i < n; i++)
        buf[1 + i] = d[i];
    if (i2c.write(I2C_ADDR_IS31FL3737, buf, n + 1, sent, 1) != I2C_ACK || sent != n + 1)
        return -1;
    return 0;
}

static int is31_reg(client interface i2c_master_if i2c, unsigned reg, unsigned v)
{
    uint8_t b[1];
    b[0] = v;
    return is31_write(i2c, reg, b, 1);
}

static int is31_page(client interface i2c_master_if i2c, unsigned page)
{
    if (is31_reg(i2c, IS31_REG_UNLOCK, IS31_UNLOCK_KEY))
        return -1;
    return is31_reg(i2c, IS31_REG_PAGE, page);
}

/* full set-up, shut down while the pages are written; leaves page 0 (on / off) selected */
static int is31_start(client interface i2c_master_if i2c)
{
    uint8_t pwm[DISP_PWM_BYTES], z[DISP_CTRL_BYTES];
    int e = 0;
    e |= is31_page(i2c, IS31_PAGE_FUNCTION);
    e |= is31_reg(i2c, IS31_FN_CONFIG, disp_config(0));
    if (e)
        return -1;                              /* nobody at 0x50: a rev 2.4 board */
    e |= is31_reg(i2c, IS31_FN_GCC, disp_gcc());
    e |= is31_reg(i2c, IS31_FN_SW_PULLUP, 0x07);    /* 32k de-ghosting on both sides */
    e |= is31_reg(i2c, IS31_FN_CS_PULLDOWN, 0x07);
    e |= is31_page(i2c, IS31_PAGE_PWM);
    disp_pwm(pwm);
    for (unsigned a = 0; a < DISP_PWM_BYTES; a += 16)
    {
        uint8_t c[16];
        for (unsigned i = 0; i < 16; i++)
            c[i] = pwm[a + i];
        e |= is31_write(i2c, a, c, 16);
    }
    for (unsigned i = 0; i < DISP_CTRL_BYTES; i++)
        z[i] = 0;
    e |= is31_page(i2c, IS31_PAGE_LEDS);
    e |= is31_write(i2c, 0x00, z, DISP_CTRL_BYTES);
    e |= is31_write(i2c, 0x10, z, 8);           /* SW9-SW12: nothing wired */
    e |= is31_page(i2c, IS31_PAGE_FUNCTION);
    e |= is31_reg(i2c, IS31_FN_CONFIG, disp_config(1));
    e |= is31_page(i2c, IS31_PAGE_LEDS);
    return e ? -1 : 0;
}

static void is31_stop(client interface i2c_master_if i2c)
{
    if (is31_page(i2c, IS31_PAGE_FUNCTION) == 0)
        (void) is31_reg(i2c, IS31_FN_CONFIG, disp_config(0));   /* software shutdown, about 3 uA */
}

static int is31_gcc(client interface i2c_master_if i2c)
{
    int e = is31_page(i2c, IS31_PAGE_FUNCTION);
    e |= is31_reg(i2c, IS31_FN_GCC, disp_gcc());
    e |= is31_page(i2c, IS31_PAGE_LEDS);
    return e;
}

/* ---------------------------------------------------------------- settings to tile 1 */
static void send_custom_eq(client interface dac_if i_dac)
{
    unsigned b[4], bands[4 * CUSTOM_BANDS];
    i_dac.set_param(P_CUSTOM_PREAMP, store_custom_preamp());
    for (unsigned i = 0; i < CUSTOM_BANDS; i++)
    {
        if (store_custom_band(i, b))
            i_dac.set_band(i, b[0], b[1], (int) b[2], b[3]);
        for (unsigned k = 0; k < 4; k++)
            bands[4 * i + k] = b[k];
    }
    i_dac.set_param(P_CUSTOM_COUNT, store_custom_count());
    devcon_publish_eq(store_custom_count(), store_custom_preamp(), bands);
}

static void publish_eq(void)
{
    unsigned b[4], bands[4 * CUSTOM_BANDS];
    for (unsigned i = 0; i < CUSTOM_BANDS; i++)
    {
        (void) store_custom_band(i, b);
        for (unsigned k = 0; k < 4; k++)
            bands[4 * i + k] = b[k];
    }
    devcon_publish_eq(store_custom_count(), store_custom_preamp(), bands);
}

/* ---------------------------------------------------------------- firmware 3.4 */
/* the IR in use to tile 1 (or nothing): conv_load() says how many taps it wants at its rate */
static void ir_stream(client interface dac_if i_dac)
{
    unsigned h[5], w[64];
    int slot = ir_selected();
    if (slot < 0 || !ir_header((unsigned) slot, h))
    {
        i_dac.conv_off();
        return;
    }
    {
        unsigned send = i_dac.conv_load(h[0], h[1], h[2], h[3], (int) h[4]);
        unsigned total = send * h[1];
        for (unsigned first = 0; first < total; first += 128)
        {
            unsigned want = (total - first + 1) / 2, n;
            if (want > 64)
                want = 64;
            n = ir_read((unsigned) slot, first, w, want);
            if (n == 0)
                break;                          /* a firmware update has the flash: it stays dry */
            i_dac.conv_data(w, n);
        }
        i_dac.conv_done();
    }
}

static void publish_ir(void)
{
    unsigned b[IR_BLOCK_WORDS];
    unsigned n = ir_block(b);
    devcon_publish_block(BLK_IR, b, n);
}

/* the 3.4 settings tile 1 keeps (the rest stay here) */
static void send_ext(client interface dac_if i_dac)
{
    i_dac.set_param(P_CHAR, store_ext(SX_CHAR));
    i_dac.set_param(P_CHAR_DRIVE, store_ext(SX_CHAR_DRIVE));
    i_dac.set_param(P_CHAR_NOISE, store_ext(SX_CHAR_NOISE));
    i_dac.set_param(P_CHAR_WOW, store_ext(SX_CHAR_WOW));
    i_dac.set_param(P_AWARE, store_ext(SX_AWARE));
    i_dac.set_param(P_DUCK_DB, store_ext(SX_DUCK_DB));
    i_dac.set_param(P_TALK_DB, store_ext(SX_TALK_DB));
    i_dac.set_param(P_SIDETONE, store_ext(SX_SIDETONE));
    i_dac.set_param(P_SFX_DB, store_ext(SX_SFX_DB));
}

/* ---------------------------------------------------------------- the task */
void board_ctrl_task(client interface i2c_master_if i2c, client interface dac_if i_dac)
{
    timer t;
    unsigned time;
    unsigned bo[BTN_OUT_N];
    /* PD controller */
    int pd_ok = 0, pd_res;
    unsigned pd_div = 0, swap_tries = 0, dr_tries = 0, retry_wait = 0, pd_flags = 0;
    int charging = 0;
    /* LED */
    flashq_t fq;
    unsigned status = 0, led_now = 0xFF, led_div = 0, blink = 0, dose_blink = 0;
    /* bookkeeping */
    unsigned tel_div = 0, uptime_ms = 0, profile_result = 0, hid_presses = 0, events = 0;
    unsigned rem_held = 0, rem_went = 0;            /* headset remote (tile 1) */
    unsigned w[PROFILE_WORDS];
    unsigned st[6];
    /* spectrum display */
    int disp_ok = 0;
    unsigned disp_div = 0, disp_frames = 0, disp_errors = 0, disp_seq = 0;
    /* self-measurement results */
    unsigned meas_word = 0xFFFFFFFFu;
    /* firmware 3.4: the stream rate (from EV_STATUS), the suppressor's route, the games */
    unsigned fs_now = 0, ns_state = 0, ns_gave_up = 0, in_call = 0, ns_div = 0;
    unsigned keys_prev = 0, game_disp = 0, beat_seq = 0;
    int game_was = 0;

    fq.head = fq.n = fq.phase = fq.left = 0;
    led_init(i2c, 0);
    btn_init();
    {
        unsigned seed;
        t :> seed;
        disp_seed(seed);
        game_init(seed | 1);
    }

    /* Settings from flash, then to the DAC controller: custom EQ, dose, the last profile */
    store_init();
    store_stats(st);
    if (st[4] & 0x80000000u)
        fq_add(fq, LED_R, 2, 400, 200);             /* no data partition: settings are not kept */
    send_custom_eq(i_dac);
    i_dac.set_param(P_DOSE_BASE, (int) store_dose());
    i_dac.set_param(P_PLAY_BASE, (int) store_play_s());
    (void) store_boot_profile(w);
    i_dac.load_profile(w, PROFILE_WORDS);
    disp_init(store_ui());
    s_opts = store_opts();
    disp_init_opts((s_opts >> OPT_DISP_SHIFT) & 0xFF);
    {
        unsigned ui = store_ui(), g = (ui & UI_MIC_GAIN_MASK) >> UI_MIC_GAIN_SHIFT;
        s_hs_ui = ui & UI_HEADSET_BITS;
        i_dac.set_param(P_MIC_GAIN, g ? (int) g - 1 : MIC_GAIN_DEFAULT_DB);
        i_dac.set_param(P_MIC, !(ui & UI_MIC_OFF));
        i_dac.set_param(P_REMOTE, (ui & UI_REMOTE_OFF) ? 0 : REMOTE_DEFAULT);
    }
    i_dac.set_param(P_UPSAMPLE, opt_flag(OPT_UPSAMPLE, UPSAMPLE_DEFAULT));
    i_dac.set_param(P_MIC_HPF, opt_flag(OPT_MIC_HPF, MIC_HPF_DEFAULT));
    i_dac.set_param(P_MIC_GATE, opt_flag(OPT_MIC_GATE, MIC_GATE_DEFAULT));
    i_dac.set_param(P_MIC_AGC, opt_flag(OPT_MIC_AGC, MIC_AGC_DEFAULT));
    i_dac.set_param(P_MIC_TARGET, opt_target());
    i_dac.set_param(P_DSD_PCM, opt_flag(OPT_DSD_PCM, DSD_PCM_DEFAULT));
    send_pers(i_dac);
    send_ext(i_dac);
    ir_set_selected(store_ext(SX_CONV));
    ir_init();
    publish_ir();
    ir_stream(i_dac);                           /* built once tile 1 has a stream rate */
    for (unsigned g = 1; g <= GAME_COUNT; g++)
        game_set_best(g, (unsigned) store_ext(SX_BEST0 + g - 1));
    if (disp_on())
    {
        disp_ok = (is31_start(i2c) == 0);
        if (!disp_ok)
            disp_set(0);                            /* no driver (rev 2.4 board): stay off */
    }
    i_dac.set_param(P_DISPLAY, disp_on());

    /* Configure the PD controller; the phone keeps powering the board through the sink path
     * (AlwaysEnableSink) while this runs. */
    pd_res = pd_load_patch(i2c);
    pd_ok = (pd_res == 0);
    if (pd_res == 1)
        fq_add(fq, LED_R, 3, 150, 150);             /* no configuration compiled in */
    else if (pd_res < 0)
        fq_add(fq, LED_R, 5, 80, 120);              /* configuration load failed */

    t :> time;
    while (1)
    {
        select
        {
            case i_dac.event_ready():
            {
                unsigned d[EV_WORDS];
                unsigned type = i_dac.pop_event(d, EV_WORDS);
                events++;
                switch (type)
                {
                    case EV_STATUS:
                        status = d[0];
                        fs_now = d[1];
                        break;
                    case EV_CONV_RELOAD:
                        ir_stream(i_dac);       /* a new rate: tile 1 builds it again */
                        break;
                    case EV_PAUSE:
                        hid_buttons_publish(0, P_PLAY);     /* one Play/Pause tap */
                        break;
                    case EV_FEEDBACK:
                        feedback(fq, d[0], d[1]);
                        break;
                    case EV_LOAD:
                    {
                        int ohm = (int) d[0];
                        int known = store_profile_for(ohm, w);
                        i_dac.load_profile(w, PROFILE_WORDS);
                        profile_result = (ohm <= 0) ? 2 : (unsigned) known;
                        if (ohm > 0)
                            feedback(fq, FB_PROFILE, (unsigned) known);
                        break;
                    }
                    case EV_PROFILE:
                        store_update_current(d);
                        break;
                    case EV_DOSE:
                        store_set_dose(d[0], d[1]);
                        break;
                    case EV_REMOTE:
                        rem_held = d[0];
                        rem_went |= d[1];
                        break;
                    case EV_EQ_CURVE:
                    {
                        int h[DISP_BANDS];
                        for (unsigned k = 0; k < DISP_BANDS; k++)
                        {
                            int v = (int)((d[k / 4] >> (8 * (k % 4))) & 0xFF);
                            h[k] = (v & 0x80) ? v - 256 : v;
                        }
                        disp_show_eq(h);
                        break;
                    }
                    default:
                        break;
                }
                break;
            }

            case t when timerafter(time + POLL_TICKS) :> time:
            {
                unsigned pins, hv[3], cq[6];
                int c;

                uptime_ms += BTN_POLL_MS;

                /* ---- buttons */
                p_buttons :> pins;
                btn_step(pins_to_hid(~pins & 0xF8), bo);
                if (game_active())
                {
                    /* the board's keys play the game; the headset remote still talks to the phone */
                    unsigned k = game_keys(bo[BTN_OUT_DOWN]);
                    hid_buttons_publish(rem_held, rem_went);
                    if (bo[BTN_OUT_CMD] != CMD_GAME)
                        bo[BTN_OUT_CMD] = 0;
                    bo[BTN_OUT_CUE] = 0;
                    {
                        unsigned bt = 0, ago = 0xFFFF;
                        int fresh = 0;
                        if (disp_on())
                        {
                            int din[DISP_IN_WORDS];
                            unsigned sq = i_dac.get_bands(din, DISP_IN_WORDS);
                            bt = (unsigned) din[DI_BEAT];
                            ago = (unsigned) din[DI_BEAT_AGO];
                            fresh = (sq != beat_seq);
                            beat_seq = sq;
                        }
                        game_tick(BTN_POLL_MS, k & ~keys_prev, k, bt, ago, fresh);
                    }
                    keys_prev = k;
                    {
                        int fx = game_take_sfx();
                        while (fx != 0)
                        {
                            i_dac.set_param(P_SFX, fx);
                            fx = game_take_sfx();
                        }
                    }
                    {
                        unsigned b[2];
                        if (game_take_best(b) && b[0] >= 1 && b[0] <= GAME_COUNT)
                            store_set_ext(SX_BEST0 + b[0] - 1, (int) b[1]);
                    }
                }
                else
                    hid_buttons_publish(bo[BTN_OUT_HELD] | rem_held, bo[BTN_OUT_WENT] | rem_went);
                if (bo[BTN_OUT_WENT] | rem_went) hid_presses++;
                rem_went = 0;
                if (bo[BTN_OUT_CMD] == CMD_GAME)
                    game_toggle();
                if (game_active() != game_was)
                {
                    /* into a game: the display on (just for it, if it was off), the amplifier awake,
                     * the beat tracker running; out of it: as it was */
                    game_was = game_active();
                    if (game_was && !disp_on())
                    {
                        disp_ok = (is31_start(i2c) == 0);
                        disp_set(disp_ok);
                        game_disp = disp_ok;
                    }
                    else if (!game_was && game_disp)
                    {
                        is31_stop(i2c);
                        disp_set(0);
                        game_disp = 0;
                    }
                    i_dac.set_param(P_DISPLAY, disp_on());
                    i_dac.set_param(P_GAME_ON, game_was);
                    keys_prev = game_keys(bo[BTN_OUT_DOWN]);
                    feedback(fq, FB_GAME, (unsigned) game_was);
                }
                if (bo[BTN_OUT_CMD] == CMD_DISP_TOGGLE)
                {
                    int want = !disp_on();
                    if (want)
                        disp_ok = (is31_start(i2c) == 0);
                    else
                        is31_stop(i2c);
                    disp_set(want && disp_ok);
                    feedback(fq, FB_DISPLAY, (want && !disp_ok) ? 2 : (unsigned) disp_on());
                    store_set_ui(ui_word());
                    i_dac.set_param(P_DISPLAY, disp_on());
                }
                else if (bo[BTN_OUT_CMD] == CMD_DISP_MODE)
                {
                    disp_next_mode();
                    store_set_opts(opts_word());
                }
                else if (bo[BTN_OUT_CMD] && bo[BTN_OUT_CMD] != CMD_GAME)
                    i_dac.cmd(bo[BTN_OUT_CMD]);
                switch (bo[BTN_OUT_CUE])
                {
                    case 1: fq_add(fq, LED_C, 1, 80, 20); break;
                    case 2: fq_add(fq, LED_Y, 1, 80, 20); break;
                    case 3: fq_add(fq, LED_M, 1, 80, 20); break;
                    case 4: fq_add(fq, LED_W, 1, 80, 20); break;
                    default: break;                     /* 5, 6: the display answers itself */
                }

                /* ---- the phone's volume (applied by the DAC, see xua_conf.h) */
#if VOLUME_IN_DAC
                if (hostvol_poll(hv))
                {
                    i_dac.host_volume(hv[0], hv[1], hv[2]);
                    if (uptime_ms > 3000)               /* not the first report at power-up */
                        disp_show_volume(hv[0] < hv[1] ? hv[0] : hv[1], hv[2]);
                }
#endif

                /* ---- dev console */
                while (devcon_pop(cq))
                {
                    switch (cq[0])
                    {
                        case DCQ_PARAM:
                            if (cq[1] == P_CUSTOM_PREAMP)
                            {
                                store_set_custom_preamp((int) cq[2]);
                                publish_eq();
                            }
                            else if (cq[1] == P_CUSTOM_COUNT)
                            {
                                store_set_custom_count(cq[2]);
                                publish_eq();
                            }
                            else if (cq[1] == P_DISPLAY)
                            {
                                if (cq[2] && !disp_on())
                                    disp_ok = (is31_start(i2c) == 0);
                                else if (!cq[2] && disp_on())
                                    is31_stop(i2c);
                                disp_set(cq[2] && disp_ok);
                                store_set_ui(ui_word());
                                i_dac.set_param(P_DISPLAY, disp_on());
                                break;
                            }
                            else if (disp_param(cq[1], (int) cq[2]))
                            {
                                if (cq[1] == P_DISP_BRIGHT && disp_on())
                                    (void) is31_gcc(i2c);
                                store_set_ui(ui_word());
                                store_set_opts(opts_word());
                                break;
                            }
                            else if (cq[1] == P_MIC_GAIN || cq[1] == P_MIC || cq[1] == P_REMOTE)
                            {
                                hs_ui_set(cq[1], (int) cq[2]);
                                store_set_ui(ui_word());
                            }
                            else if (opt_set(cq[1], (int) cq[2]))
                                store_set_opts(opts_word());
                            else if (cq[1] == P_CONV)
                            {
                                int v = (int) cq[2];
                                unsigned char none[64] = {0};
                                unsigned ch = ir_cmd(DIR_SELECT, (v < 0) ? 0xFFFFu : (unsigned) v, none, 0);
                                if (ch & IR_CH_SELECT)
                                {
                                    store_set_ext(SX_CONV, ir_selected());
                                    ir_stream(i_dac);
                                }
                                break;
                            }
                            else if (cq[1] == P_NS)
                            {
                                store_set_ext(SX_NS, cq[2] ? 1 : 0);
                                break;                  /* the route below follows it */
                            }
                            else if (cq[1] == P_GAME)
                            {
                                game_open(cq[2]);
                                break;
                            }
                            else if (store_ext_key(cq[1]) >= 0)
                                store_set_ext((unsigned) store_ext_key(cq[1]), (int) cq[2]);
                            else if (cq[1] == P_PERS)
                            {
                                unsigned pw[PERS_WORDS];
                                store_pers(pw);
                                pw[0] = (pw[0] & ~1u) | (cq[2] ? 1u : 0u);
                                store_set_pers(pw);
                                store_pers(pw);
                                devcon_publish_block(BLK_PERS, pw, PERS_WORDS);
                            }
                            i_dac.set_param(cq[1], (int) cq[2]);
                            break;
                        case DCQ_BAND:
                            store_set_custom_band(cq[1], cq[2], cq[3], (int) cq[4], cq[5]);
                            i_dac.set_band(cq[1], cq[2], cq[3], (int) cq[4], cq[5]);
                            publish_eq();
                            break;
                        case DCQ_ACTION:
                            if (cq[1] == DA_SAVE_NOW)
                                store_save_now();
                            else if (cq[1] == DA_FORGET_PROFILES)
                                store_forget_profiles();
                            else if (cq[1] == DA_DOSE_RESET)
                                i_dac.cmd(CMD_DOSE_RESET);
                            else if (cq[1] == DA_MEASURE)
                                i_dac.cmd(cq[2] ? CMD_MEAS_FORCE : CMD_MEAS_START);
                            else if (cq[1] == DA_MEASURE_ABORT)
                                i_dac.cmd(CMD_MEAS_ABORT);
                            break;
                        case DCQ_PERS:
                        {
                            unsigned pw[PERS_WORDS];
                            for (unsigned k = 0; k < PERS_WORDS; k++)
                                pw[k] = cq[1 + k];
                            store_set_pers(pw);
                            send_pers(i_dac);
                            break;
                        }
                        case DCQ_IR:
                        {
                            unsigned char ib[64];
                            unsigned ch;
                            devcon_ir_bytes(ib);
                            ch = ir_cmd(cq[1], cq[2], ib, cq[3]);
                            if (ch & IR_CH_UPLOAD_SEL)
                                i_dac.conv_off();       /* its slot is being written over */
                            if (ch & IR_CH_SELECT)
                            {
                                store_set_ext(SX_CONV, ir_selected());
                                ir_stream(i_dac);
                            }
                            if (ch & IR_CH_SLOTS)
                                publish_ir();
                            break;
                        }
                        default:
                            break;
                    }
                }

                /* ---- spectrum display, every 25 ms */
                if (++disp_div >= DISP_FRAME_MS / BTN_POLL_MS)
                {
                    disp_div = 0;
                    if (disp_on() && game_active())
                    {
                        uint8_t rows[DISP_BANDS], ctrl[DISP_CTRL_BYTES];
                        game_rows(rows);
                        if (disp_frame_rows(rows, ctrl))
                        {
                            if (is31_write(i2c, 0x00, ctrl, DISP_CTRL_BYTES) == 0)
                                disp_frames++;
                            else
                                disp_errors++;
                        }
                    }
                    else if (disp_on())
                    {
                        int din[DISP_IN_WORDS];
                        uint8_t ctrl[DISP_CTRL_BYTES];
                        disp_seq = i_dac.get_bands(din, DISP_IN_WORDS);
                        if (disp_frame_in(din, DISP_FRAME_MS, ctrl))
                        {
                            if (is31_write(i2c, 0x00, ctrl, DISP_CTRL_BYTES) == 0)
                                disp_frames++;
                            else
                                disp_errors++;
                        }
                    }
                }

                /* ---- the mic through the noise suppressor, every 50 ms: on with the setting, a
                 * headset mic, an app recording it and 44.1 / 48 kHz; tile 1 routes it only once
                 * the suppressor is running, and stops routing before it stops */
                if (++ns_div >= 10)
                {
                    int now_call = ns_call_active();
                    int want;
                    ns_div = 0;
                    if ((unsigned) now_call != in_call)
                    {
                        in_call = (unsigned) now_call;
                        i_dac.set_param(P_CALL, now_call);
                        if (!now_call)
                            ns_gave_up = 0;             /* the next call gets a fresh try */
                    }
                    want = NS_ENABLE && store_ext(SX_NS) && now_call && (status & ST_HEADSET) && !ns_gave_up
                        && (fs_now == 44100 || fs_now == 48000);
                    if (ns_state == 2 && ns_overloaded())
                    {
                        ns_gave_up = 1;
                        want = 0;
                    }
                    if (want && ns_state == 0)
                    {
                        ns_request(1);
                        ns_state = 1;
                    }
                    else if (want && ns_state == 1 && ns_ready())
                    {
                        i_dac.set_param(P_NS_ROUTE, 1);
                        ns_state = 2;
                    }
                    else if (!want && ns_state)
                    {
                        if (ns_state == 2)
                            i_dac.set_param(P_NS_ROUTE, 0);
                        ns_request(0);
                        ns_state = 0;
                    }
                }

                /* ---- settings store */
                (void) store_tick(BTN_POLL_MS);

                /* ---- telemetry for the dev console, every 250 ms */
                if (++tel_div >= 50)
                {
                    unsigned t1[T_WORDS], t0[TEL0_WORDS];
                    tel_div = 0;
                    i_dac.get_telemetry(t1, T_WORDS);
                    for (unsigned k = 0; k < TEL0_WORDS; k++)
                        t0[k] = 0;
                    t0[T0_PD_RESULT] = (unsigned) pd_res;
                    t0[T0_PD_FLAGS] = pd_flags | (charging ? 0x10 : 0);
                    t0[T0_PD_TRIES] = swap_tries | (dr_tries << 8);
                    store_stats(st);
                    for (unsigned k = 0; k < 6; k++)
                        t0[T0_STORE + k] = st[k];
                    t0[T0_CONSOLE_CMDS] = devcon_cmd_count();
                    t0[T0_PROFILE_RESULT] = profile_result;
                    t0[T0_HID_PRESSES] = hid_presses;
                    t0[T0_UPTIME_S] = uptime_ms / 1000;
                    t0[T0_EVENTS] = events;
                    t0[T0_DISPLAY] = (disp_on() ? 1u : 0u) | (disp_ok ? 2u : 0u) | ((disp_errors > 255 ? 255 : disp_errors) << 8)
                                   | (disp_frames << 16);
                    t0[T0_DISPLAY_UI] = disp_ui();
                    t0[T0_OPTS] = opts_word();
                    {
                        unsigned pw[PERS_WORDS];
                        store_pers(pw);
                        t0[T0_PERS] = pw[0];
                    }
                    t0[T0_MIDI] = msx_stats();
                    t0[T0_NS] = ns_status_word(store_ext(SX_NS), ns_state == 2);
                    t0[T0_GAME] = game_status_word();
                    t0[T0_IR] = ir_status_word();
                    devcon_publish(t1, t0);
                    /* the self-measurement's results: while it runs, and once when it ends */
                    if (t1[T_MEAS] != meas_word)
                    {
                        unsigned mb[BLK_MAX_WORDS];
                        unsigned nw = i_dac.get_block(BLK_MEAS, mb, BLK_MAX_WORDS);
                        devcon_publish_block(BLK_MEAS, mb, nw);
                        meas_word = t1[T_MEAS];
                    }
                }

                /* ---- PD controller, every 200 ms */
                if (++pd_div >= 40)
                {
                    uint8_t s0[4], pds[4], gp[4];
                    pd_div = 0;
                    if (retry_wait) retry_wait--;
                    if (pd_ok && pd_read(i2c, PD_REG_STATUS, s0, 4) == 0 && pd_read(i2c, PD_REG_PD_STATUS, pds, 4) == 0
                        && pd_read(i2c, PD_REG_GPIO_STATUS, gp, 4) == 0)
                    {
                        int plug = s0[0] & 0x01;
                        int dfp = (s0[0] >> 6) & 0x01;
                        int source = (pds[0] >> 6) & 0x01;
                        int charger = (gp[0] >> 1) & 0x01;
                        pd_flags = plug | (dfp << 1) | (source << 2) | (charger << 3);
                        if (!plug)
                        {
                            swap_tries = dr_tries = 0;
                        }
                        else if (retry_wait == 0)
                        {
                            if (dfp && dr_tries < 3)
                            {
                                (void) pd_cmd(i2c, "SWUF", s0, 0, 1000);    /* the phone stays USB host */
                                dr_tries++;
                                retry_wait = 10;
                            }
                            else if (charger && !source && swap_tries < 3)
                            {
                                (void) pd_cmd(i2c, "SWSr", s0, 0, 1000);    /* we source, phone sinks */
                                swap_tries++;
                                retry_wait = 15;
                            }
                            else if (!charger && source)
                            {
                                (void) pd_cmd(i2c, "SWSk", s0, 0, 1000);    /* charger gone: back to sink */
                                swap_tries = 0;
                                retry_wait = 15;
                            }
                        }
                        charging = plug && charger && source;
                        disp_charging(charging);
                    }
                }

                /* ---- LED */
                c = fq_tick(fq);
                if (c < 0)
                {
                    unsigned base = 0;
                    if (status & ST_GEN)
                        base = LED_C;
                    else if ((status & ST_PLUGGED) && (status & ST_PLAYING))
                        base = (status & ST_DOP) ? LED_M : (status & ST_HIRES) ? LED_B : LED_G;
                    if (++blink >= 800) blink = 0;                  /* 4 s */
                    if (++dose_blink >= 1600) dose_blink = 0;       /* 8 s */
                    if (charging && blink < 40)
                        base = LED_Y;
                    else if ((status & ST_DOSE_HIGH) && dose_blink < 30)
                        base = LED_R;
                    c = base;
                }
                if (++led_div >= 200)
                {
                    led_div = 0;
                    led_init(i2c, c);
                    led_now = c;
                }
                else if ((unsigned) c != led_now)
                {
                    exp_write(i2c, 0x01, 0xFF & ~c);
                    led_now = c;
                }
                break;
            }
        }
    }
}
