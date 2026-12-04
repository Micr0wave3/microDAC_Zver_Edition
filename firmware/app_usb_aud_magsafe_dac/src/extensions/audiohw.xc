// MagSafe hi-fi DAC, firmware 3.2 (rev 3.2 board): CS43131 control, master clock selection, the
// TLV320ADC3120 headset ADC, and the DAC controller task on tile 1.
//
// Clocking: two audio oscillators (24.576 MHz and 22.5792 MHz). MCLK_SEL picks one
// through a 74LVC1G157 and, via a 74LVC1G04, turns the other oscillator's output off so only one
// clock is on the board's lines at a time (rev 3.2 SCTF parts: output enable, the idle one keeps
// running; the Kyocera parts up to rev 3.1 were stopped in standby).
// The selected clock feeds the CS43131 XTI/MCLK pin and both XU316 tiles
// (X0D11 for the USB feedback counter, X1D11 for the I2S clock block). The XU316 is I2S master,
// the CS43131 is I2S slave. The XU316 application PLL is not used (XUA_USE_SW_PLL = 0).
//
// lib_xua calls AudioHwInit() once and AudioHwConfig() on every rate change, from the audio
// thread on tile 1. dac_ctrl_task() (also tile 1) serves the board controller on tile 0
// (board_if.h) and runs a 20 ms tick:
//   - jack plug / unplug from the CS43131 HP_DETECT input (J2's tip switch, R41 pull-up), with
//     Play/Pause sent to the phone when the plug is pulled during playback
//   - headphone load measurement on plug-in; the full scale and that headphone's saved settings
//     follow (the amplifier waits up to 300 ms for the profile from tile 0)
//   - the phone's volume, trim, balance and the DSP giveback in the DAC volume registers
//     (dac_logic.c decides, this file writes)
//   - DoP: the DAC's DSD decoder takes over when dsp.c sees DoP markers and DSD conversion is off
//     (firmware 3.5: with it on, dsd2pcm.c makes PCM of it and the DAC stays in PCM mode)
//   - idle power: headphone amp off after a stretch of digital silence, back on with audio
//   - status, settings changes and the listening dose to tile 0 as events
//   - rev 3.0: the headset on J2 (headset.c): 3-pole / 4-pole, the remote's keys to tile 0 as
//     EV_REMOTE, the mic gate, and the MICBIAS calibration while the jack is empty
//   - firmware 3.2: the personal EQ from tile 0, the display's meters, EQ-curve events, the
//     self-measurement's mic gain (meas.c), and the generator keeping the amplifier awake
// With upsampling (dsp_ups.c) lib_xua calls AudioHwConfig() with the DAC's rate, which can be 2,
// 4 or 8 times the stream rate; the ADC follows the same clocks.
// Every CS43131 / ADC register sequence runs under dac_lock() (board_state.c).
//
// TLV320ADC3120 (U17): I2S target on the DAC's BCLK / LRCK, its PLL locked to BCLK (no MCLK),
// SDOUT into X1D34 (PORT_I2S_ADC0). Channel 2 = headset mic, AC-coupled, pseudo-differential,
// into slot 0 (left) = the one USB input channel. Channel 1 = remote sense, DC-coupled single-
// ended through R46, -6 dB so the contact's DC stays inside full scale, into slot 1 (right). The
// ADC's high-pass stays all-pass so the DC gets through; dsp.c removes it from the mic. Register
// fields: TLV320ADC3120 data sheet SBASA91A, section 8.6.2 (page 0).
//
// The CS43131 sequences follow Cirrus Logic's Linux driver (sound/soc/codecs/cs43130.c) and a
// hardware-tested XU316 + CS43131 board support file; register names are in cs43131.h.

#include <xs1.h>
#include <platform.h>
#include <stdint.h>
#include <stddef.h>
#include <timer.h>
#include "xua.h"
#include "i2c.h"
#include "cs43131.h"
#include "board.h"
#include "board_if.h"
#include "board_state.h"
#include "dsp.h"
#include "profile.h"
#include "dac_logic.h"
#include "headset.h"
#include "meas.h"
#include "display.h"

/* ---------------------------------------------------------------- board I/O */
/* Tile 1 (audio tile). Pin numbers are XU316-1024-QF60A package pins. */
on tile[1]: out port p_dac_rst_n = XS1_PORT_1F;   /* X1D13, pin 32: CS43131 RESET (100k pull-down) */
on tile[1]: out port p_mclk_sel  = XS1_PORT_1G;   /* X1D22, pin 39: 0 = 24.576 MHz, 1 = 22.5792 MHz (100k pull-down) */

/* Tile 0. 4.7k pull-ups to +1V8_D on the board. */
on tile[0]: port p_i2c_scl = XS1_PORT_1N;          /* X0D37, pin 44 */
on tile[0]: port p_i2c_sda = XS1_PORT_1O;          /* X0D38, pin 45 */

/* Set on tile 1 from xua_conf_tasks.h; the I2C master task runs on tile 0.
 * Client 0 is the CS43131 (this file), client 1 the board controller on tile 0. */
unsafe client interface i2c_master_if i_i2c_client;

/* Runs on tile 0, started from xua_conf_tasks.h */
void board_i2c_master(server interface i2c_master_if i2c[2])
{
    i2c_master(i2c, 2, p_i2c_scl, p_i2c_sda, 100);
}

/* ---------------------------------------------------------------- CS43131 register access
 * I2C frame: device address, 24-bit register address, one pad byte, then data. */
static void cs_write(client interface i2c_master_if i2c, unsigned reg, unsigned val)
{
    uint8_t buf[5];
    size_t sent = 0;
    i2c_res_t res;

    buf[0] = (reg >> 16) & 0xFF;
    buf[1] = (reg >> 8) & 0xFF;
    buf[2] = reg & 0xFF;
    buf[3] = 0x00;
    buf[4] = val & 0xFF;
    res = i2c.write(I2C_ADDR_CS43131, buf, 5, sent, 1);
    if ((res != I2C_ACK) || (sent != 5))
        bs_add(BS_I2C_ERR, 1);
}

static unsigned cs_read(client interface i2c_master_if i2c, unsigned reg)
{
    uint8_t buf[4];
    uint8_t rx[1];
    size_t sent = 0;
    i2c_res_t res;

    buf[0] = (reg >> 16) & 0xFF;
    buf[1] = (reg >> 8) & 0xFF;
    buf[2] = reg & 0xFF;
    buf[3] = 0x00;
    rx[0] = 0;
    res = i2c.write(I2C_ADDR_CS43131, buf, 4, sent, 0);    /* repeated start follows */
    if (res != I2C_ACK)
    {
        i2c.send_stop_bit();                    /* without a stop the master stays locked to us */
        bs_add(BS_I2C_ERR, 1);
        return 0;
    }
    res = i2c.read(I2C_ADDR_CS43131, rx, 1, 1);
    if (res != I2C_ACK)
        bs_add(BS_I2C_ERR, 1);
    return rx[0];
}

static void WR(unsigned reg, unsigned val)
{
    unsafe { cs_write((client interface i2c_master_if)i_i2c_client, reg, val); }
}

static unsigned RD(unsigned reg)
{
    unsigned v;
    unsafe { v = cs_read((client interface i2c_master_if)i_i2c_client, reg); }
    return v;
}

static void UPD(unsigned reg, unsigned mask, unsigned val)
{
    unsigned v = RD(reg);
    WR(reg, (v & ~mask) | (val & mask));
}

/* ---------------------------------------------------------------- helpers (caller holds dac_lock) */
static unsigned srate_code(unsigned fs)
{
    switch (fs)
    {
        case 32000:  return 0;
        case 44100:  return 1;
        case 48000:  return 2;
        case 88200:  return 3;
        case 96000:  return 4;
        case 176400: return 5;
        case 192000: return 6;
        case 352800: return 7;
        case 384000: return 8;
        default:     return 1;
    }
}

/* Poll the sticky PDN_DONE flag (bit 0 of INT_STATUS_1, clears on read); never hangs */
static void wait_pdn_done(void)
{
    int i;
    for (i = 0; i < 100; i++)
    {
        if (RD(CS43131_INT_STATUS_1) & 0x01)
            return;
        delay_milliseconds(1);
    }
}

static void dac_mute(void)
{
    UPD(CS43131_PCM_PATH_CTL_1, PCM_MUTE_AB, PCM_MUTE_AB);
    UPD(CS43131_DSD_PATH_CTL_1, DSD_MUTE_AB, DSD_MUTE_AB);
}

/* Unmute whichever path is in use, unless the phone has muted us or lib_xua is mid rate change */
static void dac_unmute(void)
{
    if (bs_get(BS_HOST_MUTE) || bs_get(BS_XUA_MUTE))
        return;
    if (bs_get(BS_DOP))
        UPD(CS43131_DSD_PATH_CTL_1, DSD_MUTE_AB, 0);
    else
        UPD(CS43131_PCM_PATH_CTL_1, PCM_MUTE_AB, 0);
}

/* Headphone amplifier off (PCM power-down sequence) */
static void amp_off(void)
{
    unsigned pdn = RD(CS43131_PWDN_CTL);
    if (!(pdn & PDN_HP))
    {
        (void) RD(CS43131_INT_STATUS_1);             /* clear stale flags */
        WR(CS43131_PWDN_CTL, pdn | PDN_HP);
        wait_pdn_done();
    }
    bs_set(BS_AMP_ON, 0);
}

/* Headphone amplifier on, with the Cirrus pop-free sequence for the CS43131 */
static void amp_on(void)
{
    WR(CS43131_DXD1, 0x99);
    WR(CS43131_DXD13, 0x20);
    WR(CS43131_DXD1, 0x00);

    UPD(CS43131_PWDN_CTL, PDN_HP, 0);
    delay_milliseconds(10);

    WR(CS43131_DXD1, 0x99);
    delay_milliseconds(12);
    WR(CS43131_DXD13, 0x00);
    WR(CS43131_DXD1, 0x00);
    bs_set(BS_AMP_ON, 1);
}

/* DoP on the audio serial port: the DAC's DSD decoder takes the 24-bit DoP words (MSB-aligned
 * in the 32-bit slots), DSD64 at 176.4 kHz or DSD128 at 352.8 kHz. Amp must be off. */
static void set_dop(int on, unsigned fs)
{
    if (on)
    {
        UPD(CS43131_PCM_PATH_CTL_1, PCM_MUTE_AB, PCM_MUTE_AB);
        WR(CS43131_ASP_CH_1_SZ_EN, ASP_CH1_24);
        WR(CS43131_ASP_CH_2_SZ_EN, ASP_CH2_24);
        WR(CS43131_DSD_INT_CFG, 0x00);                           /* DSD interface slave */
        WR(CS43131_DSD_PATH_CTL_2, (2 << 5) | (1 << 4) | ((fs >= 352800) ? (1 << 2) : 0) | 0x02);
        UPD(CS43131_PWDN_CTL, PDN_DSDIF, 0);
        if (!bs_get(BS_HOST_MUTE))
            UPD(CS43131_DSD_PATH_CTL_1, DSD_MUTE_AB, 0);
    }
    else
    {
        UPD(CS43131_DSD_PATH_CTL_1, DSD_MUTE_AB, DSD_MUTE_AB);
        WR(CS43131_DSD_PATH_CTL_2, 0x02);                        /* reset value: DSD off */
        UPD(CS43131_PWDN_CTL, PDN_DSDIF, PDN_DSDIF);
        WR(CS43131_ASP_CH_1_SZ_EN, ASP_CH1_32);
        WR(CS43131_ASP_CH_2_SZ_EN, ASP_CH2_32);
        if (!bs_get(BS_HOST_MUTE))
            UPD(CS43131_PCM_PATH_CTL_1, PCM_MUTE_AB, 0);
    }
    bs_set(BS_DOP, on ? 1 : 0);
}

/* Wait for any of 'want' in the sticky INT_STATUS_4; -1 on a failure flag or after 500 ms */
static int wait_load_flag(unsigned want)
{
    int i;
    for (i = 0; i < 250; i++)
    {
        unsigned s = RD(CS43131_INT_STATUS_4);
        if (s & 0xD0)                       /* no DC, unplugged, out of range */
            return -1;
        if (s & want)
            return 0;
        delay_milliseconds(2);
    }
    return -1;
}

/* DC load of channel A in ohm, -1 if the measurement fails. Amp must be off, MCLK running.
 * Sequence as cs43130_imp_meas() for the CS43131 (hp_en_cal_seq2, hp_dc_ch_l_seq2, ...). */
static int measure_load(void)
{
    int ohm = -1;
    WR(CS43131_INT_MASK_4, 0xFF);
    WR(CS43131_HP_MEAS_LOAD_1, 0);
    WR(CS43131_HP_MEAS_LOAD_2, 0);
    WR(CS43131_INT_MASK_4, 0x00);
    (void) RD(CS43131_INT_STATUS_4);
    WR(CS43131_HP_LOAD_1, 0x80);                                 /* enable, channel A */
    if (wait_load_flag(0x01) == 0)
    {
        WR(CS43131_HP_LOAD_1, 0x80);
        WR(CS43131_HP_LOAD_1, 0x81);                             /* DC measurement */
        if (wait_load_flag(0x04) == 0)
            ohm = (RD(CS43131_HP_DC_STAT_1) >> 3) | (RD(CS43131_HP_DC_STAT_2) << 5);
    }
    WR(CS43131_HP_LOAD_1, 0x80);
    WR(CS43131_HP_LOAD_1, 0x00);
    (void) wait_load_flag(0x02);
    WR(CS43131_INT_MASK_4, 0xFF);
    WR(CS43131_HP_MEAS_LOAD_1, 0);
    WR(CS43131_HP_MEAS_LOAD_2, 0);
    return ohm;
}

/* Full-scale output (amp off): 0 = 1 V, 1 = 1.41 V, 2 = 1.73 V */
static void apply_gain(unsigned code)
{
    if (code > 2) code = 2;
    bs_set(BS_CLASSH, code ? 0x1E : 0x1C);                       /* Class H adaptive, HV rail above 1 V */
    bs_set(BS_HP_CTL, 0x10 * (code + 1));                        /* OUT_FS = 1 V / 1.41 V / 1.73 V */
    WR(CS43131_CLASS_H_CTL, bs_get(BS_CLASSH));
    WR(CS43131_HP_OUT_CTL_1, bs_get(BS_HP_CTL));
}

/* Select the oscillator for a sample-rate family. The DAC is parked on its internal RC
 * oscillator while the external clock changes, then switched back to XTI/MCLK. */
static unsigned g_mclk_sel = 0xFF;                 /* audio thread only */
static void select_mclk(unsigned mClk)
{
    unsigned sel = ((mClk % 11025) == 0) ? 1 : 0;   /* 22.5792 MHz for 44.1 kHz multiples */

    if (sel == g_mclk_sel)
        return;

    WR(CS43131_SYS_CLK_CTL_1, MCLK_SRC_RCO | MCLK_INT_22M5792);
    delay_microseconds(200);

    p_mclk_sel <: sel;
    g_mclk_sel = sel;
    delay_milliseconds(15);                         /* covers a start-up from standby (rev 3.1 parts: 10 ms max) */

    WR(CS43131_SYS_CLK_CTL_1, MCLK_SRC_EXT | (sel ? MCLK_INT_22M5792 : MCLK_INT_24M576));
    delay_microseconds(200);
}

/* ---------------------------------------------------------------- TLV320ADC3120 (rev 3.0) */
#define ADC_PAGE_CFG        (0x00)
#define ADC_SW_RESET        (0x01)
#define ADC_SLEEP_CFG       (0x02)          /* 0x81: internal AREG (AVDD 3.3 V), awake */
#define ADC_ASI_CFG0        (0x07)          /* 0x70: I2S, 32-bit words */
#define ADC_ASI_CH1         (0x0B)          /* slot: 0-31 left, 32-63 right */
#define ADC_ASI_CH2         (0x0C)
#define ADC_CM_TOL_CFG      (0x3A)          /* 0x80: channel 1 DC-coupled, 0 V to AVDD */
#define ADC_BIAS_CFG        (0x3B)          /* MICBIAS 0x00 = VREF 2.75 V, 0x10 = VREF x 1.096; full scale 2.75 V */
#define ADC_CH1_CFG0        (0x3C)
#define ADC_CH1_CFG1        (0x3D)          /* gain: [7:1] 0.5 dB steps, [0] sign (10k / 20k inputs) */
#define ADC_CH2_CFG0        (0x41)
#define ADC_CH2_CFG1        (0x42)
#define ADC_DSP_CFG0        (0x6B)          /* 0x00: linear-phase decimation, programmable HPF = all-pass */
#define ADC_IN_CH_EN        (0x73)
#define ADC_ASI_OUT_CH_EN   (0x74)
#define ADC_PWR_CFG         (0x75)          /* 0xE0: MICBIAS, ADC, PLL on */

#define CH1_CFG0_SENSE      (0x80 | 0x20 | 0x10 | 0x08)    /* line, single-ended, DC, 20k */
#define CH1_CFG1_SENSE      ((12 << 1) | 1)                 /* -6 dB */
#define CH2_CFG0_MIC        (0x04)                          /* mic, differential, AC, 10k: 16 Hz with C80 */

static unsigned s_adc = 0;                  /* 7-bit address, 0 = no ADC (rev 2.x board) */
static unsigned s_mic_gain_db = MIC_GAIN_DEFAULT_DB;
static int s_mic_on = 1, s_remote_on = REMOTE_DEFAULT;

static int adc_xfer(client interface i2c_master_if i2c, unsigned addr, unsigned reg, unsigned val)
{
    uint8_t b[2];
    size_t sent;
    b[0] = (uint8_t) reg;
    b[1] = (uint8_t) val;
    if (i2c.write(addr, b, 2, sent, 1) != I2C_ACK || sent != 2)
        return -1;
    return 0;
}

/* caller holds dac_lock */
static void adc_set(unsigned reg, unsigned val)
{
    int r;
    if (!s_adc)
        return;
    unsafe { r = adc_xfer((client interface i2c_master_if) i_i2c_client, s_adc, reg, val); }
    if (r)
        bs_add(BS_I2C_ERR, 1);
}

static unsigned mic_gain_reg(unsigned db)
{
    return ((db > 42 ? 42 : db) * 2) << 1;
}

/* find and set up the ADC; caller holds dac_lock. Clocks come later (the ADC waits for them). */
static void adc_init(void)
{
    for (unsigned a = I2C_ADDR_ADC_FIRST; a <= I2C_ADDR_ADC_LAST && !s_adc; a++)
    {
        int r;
        unsafe { r = adc_xfer((client interface i2c_master_if) i_i2c_client, a, ADC_PAGE_CFG, 0x00); }
        if (r == 0)
            s_adc = a;
    }
    if (!s_adc)
        return;                                     /* rev 2.x board: no headset ADC */
    adc_set(ADC_SW_RESET, 0x01);
    delay_milliseconds(2);
    adc_set(ADC_SLEEP_CFG, 0x81);
    delay_milliseconds(2);
    adc_set(ADC_ASI_CFG0, 0x70);
    adc_set(ADC_ASI_CH1, 32);                           /* remote sense -> right slot */
    adc_set(ADC_ASI_CH2, 0);                            /* mic -> left slot = USB input channel */
    adc_set(ADC_CM_TOL_CFG, 0x80);
    adc_set(ADC_BIAS_CFG, 0x00);
    adc_set(ADC_CH1_CFG0, CH1_CFG0_SENSE);
    adc_set(ADC_CH1_CFG1, CH1_CFG1_SENSE);
    adc_set(ADC_CH2_CFG0, CH2_CFG0_MIC);
    adc_set(ADC_CH2_CFG1, mic_gain_reg(s_mic_gain_db));
    adc_set(ADC_DSP_CFG0, 0x00);
    adc_set(ADC_IN_CH_EN, 0xC0);
    adc_set(ADC_ASI_OUT_CH_EN, 0xC0);
    adc_set(ADC_PWR_CFG, 0xE0);
}

/* the mic gain the ADC should have: the user's, or the self-measurement's while it runs */
static void mic_gain_apply(void)
{
    int o = dl_mic_gain_override();
    dac_lock();
    adc_set(ADC_CH2_CFG1, mic_gain_reg(o >= 0 ? (unsigned) o : s_mic_gain_db));
    dac_unlock();
}

/* headset parameters from tile 0 (dev console, flash) */
static void mic_param(unsigned key, int v)
{
    if (key == P_MIC_GAIN)
    {
        s_mic_gain_db = (v < 0) ? 0 : (v > 42) ? 42 : (unsigned) v;
        mic_gain_apply();
    }
    else if (key == P_MIC)
        s_mic_on = (v != 0);
    else
        s_remote_on = (v != 0);
    hs_set_option(s_mic_on, s_remote_on);
}

/* ---------------------------------------------------------------- lib_xua callbacks */

/* Called once on the audio tile at startup */
void AudioHwInit()
{
    unsigned id_ab, id_cd, id_e;
    int tries;

    unsafe
    {
        while (!(unsigned) i_i2c_client);           /* wait for tile 0 to hand over the I2C client */
    }
    dac_lock_init();
    dac_lock();

    /* Hold the DAC in reset while the oscillators settle on the default rate family */
    p_dac_rst_n <: 0;
    p_mclk_sel <: (((DEFAULT_FREQ % 11025) == 0) ? 1 : 0);
    g_mclk_sel = ((DEFAULT_FREQ % 11025) == 0) ? 1 : 0;
    delay_milliseconds(20);
    p_dac_rst_n <: 1;
    delay_milliseconds(5);                          /* Cirrus: 2 ms after RESET before I2C */

    for (tries = 0; tries < 10; tries++)
    {
        id_ab = RD(CS43131_DEVID_AB);
        id_cd = RD(CS43131_DEVID_CD);
        id_e  = RD(CS43131_DEVID_E);
        if ((id_ab == 0x43) && (id_cd == 0x13) && ((id_e >> 4) == 0x1))
            break;
        delay_milliseconds(10);
    }
    (void) RD(CS43131_INT_STATUS_1);

    /* Everything off. The crystal driver stays off: XTI/MCLK is driven by an oscillator. */
    WR(CS43131_PWDN_CTL, PDN_XSP | PDN_ASP | PDN_DSDIF | PDN_HP | PDN_XTAL | PDN_PLL | PDN_CLKOUT);
    bs_set(BS_AMP_ON, 0);

    /* Run from the external MCLK */
    WR(CS43131_SYS_CLK_CTL_1, MCLK_SRC_EXT | (g_mclk_sel ? MCLK_INT_22M5792 : MCLK_INT_24M576));
    delay_microseconds(200);

    /* Audio serial port: I2S slave, 64 SCLK per frame, 32-bit slots, 32-bit samples */
    WR(CS43131_SP_BITSIZE, 0x00);
    WR(CS43131_PAD_INT_CFG, 0x02);                 /* ASP outputs enabled, XSP tri-stated */
    WR(CS43131_ASP_NUM_1, 0x01);
    WR(CS43131_ASP_NUM_2, 0x00);
    WR(CS43131_ASP_DEN_1, 0x08);
    WR(CS43131_ASP_DEN_2, 0x00);
    WR(CS43131_ASP_LRCK_HI_1, 0x1F);               /* LRCK high for 32 SCLK */
    WR(CS43131_ASP_LRCK_HI_2, 0x00);
    WR(CS43131_ASP_LRCK_PER_1, 0x3F);              /* frame = 64 SCLK */
    WR(CS43131_ASP_LRCK_PER_2, 0x00);
    WR(CS43131_ASP_CLOCK_CONF, 0x0C);              /* slave, sample on SCLK rising edge */
    WR(CS43131_ASP_FRAME_CONF, 0x0A);              /* I2S: 1-SCLK delay, 50/50 LRCK */
    WR(CS43131_ASP_CH_1_LOC, 0x00);
    WR(CS43131_ASP_CH_2_LOC, 0x00);
    WR(CS43131_ASP_CH_1_SZ_EN, ASP_CH1_32);        /* enabled, 32-bit, LRCK low phase */
    WR(CS43131_ASP_CH_2_SZ_EN, ASP_CH2_32);        /* enabled, 32-bit, LRCK high phase */

    /* PCM path (the controller task sets filter, volume and swap / invert from the profile);
     * DSD path off and muted until DoP is seen */
    WR(CS43131_PCM_FILT_OPT, DAC_HPF_ENABLE ? 0x02 : 0x00);
    WR(CS43131_PCM_VOL_A, TRIM_DEFAULT_HALF_DB);
    WR(CS43131_PCM_VOL_B, TRIM_DEFAULT_HALF_DB);
    WR(CS43131_DSD_VOL_A, TRIM_DEFAULT_HALF_DB);
    WR(CS43131_DSD_VOL_B, TRIM_DEFAULT_HALF_DB);
    /* soft ramp, ramp down on filter changes, auto-mute on 8192 zero samples (both channels);
     * PCM_VOL_BEQA off so the two channels can differ (balance) */
    WR(CS43131_PCM_PATH_CTL_1, PCM_PATH1_BASE | PCM_MUTE_AB);
    WR(CS43131_PCM_PATH_CTL_2, 0x00);
    WR(CS43131_DSD_PATH_CTL_2, 0x02);
    UPD(CS43131_DSD_PATH_CTL_1, DSD_MUTE_AB, DSD_MUTE_AB);
    bs_set(BS_DOP, 0);

    /* Headphone output: lowest full scale until a load has been measured */
    apply_gain(0);

    /* Jack detect from J2's tip switch: on, 250 ms plug debounce, no unplug debounce
     * (dac_ctrl_task adds 40 ms of its own) */
    WR(CS43131_HP_DETECT, 0xC0 | (HP_DETECT_INVERT ? 0x20 : 0x00) | 0x08);

    WR(CS43131_SP_SRATE, srate_code(DEFAULT_FREQ));
    UPD(CS43131_PWDN_CTL, PDN_ASP, 0);              /* serial port on; the amp follows the plug */
    bs_set(BS_FS, DEFAULT_FREQ);
#if MIC_IN
    adc_init();
#endif
    dac_unlock();
    bs_set(BS_READY, 1);
}

/* Called before AudioHwConfig() on every sample-rate change */
void AudioHwConfig_Mute()
{
    dac_lock();
    bs_set(BS_XUA_MUTE, 1);
    dac_mute();
    dac_unlock();
    delay_milliseconds(2);
}

/* Configure the clocks and the DAC for a new stream format */
void AudioHwConfig(unsigned samFreq, unsigned mClk, unsigned dsdMode, unsigned sampRes_DAC, unsigned sampRes_ADC)
{
    dac_lock();
    amp_off();
    if (bs_get(BS_DOP))
        set_dop(0, samFreq);                        /* back to PCM; dsp.c re-detects DoP */
    UPD(CS43131_PWDN_CTL, PDN_ASP, PDN_ASP);
    select_mclk(mClk);
    WR(CS43131_SP_SRATE, srate_code(samFreq));
    UPD(CS43131_PWDN_CTL, PDN_ASP, 0);
    bs_set(BS_FS, samFreq);
    if (bs_get(BS_WANT_AMP))
        amp_on();
    dac_unlock();

    (void) dsdMode;         /* lib_xua runs PCM only; DoP is decoded by the DAC (see set_dop) */
    (void) sampRes_DAC;     /* the I2S slot is always 32 bits; shorter words arrive MSB-aligned */
    (void) sampRes_ADC;
}

/* Called after AudioHwConfig(); the DAC's soft ramp brings the level back up */
void AudioHwConfig_UnMute()
{
    dac_lock();
    bs_set(BS_XUA_MUTE, 0);
    dac_unmute();
    dac_unlock();
}

/* ---------------------------------------------------------------- DAC controller task (tile 1) */
#define TICK_MS             (20)
#define EVQ_LEN             (16)
#define AMP_WAIT_TICKS      (15)        /* up to 300 ms for tile 0 to send the headphone's profile */

typedef struct {
    unsigned type[EVQ_LEN];
    unsigned d[EVQ_LEN][EV_WORDS];
    unsigned head, n;
} evq_t;

static unsigned s_reg_cache[DL_NREGS];
static int s_reg_cache_valid = 0;

/* Write what dac_logic.c changed. Caller does not hold dac_lock. */
static void apply_changes(unsigned m)
{
    unsigned r[DL_NREGS];
#if MIC_IN
    if (m & CH_MIC)
        mic_gain_apply();
#endif
    if (!(m & (CH_VOL | CH_FILTER | CH_PATH | CH_GAIN)))
        return;
    dl_dac_regs(r);
    dac_lock();
    if (!s_reg_cache_valid || (m & CH_VOL))
    {
        if (!s_reg_cache_valid || r[DL_VOL_A] != s_reg_cache[DL_VOL_A]) WR(CS43131_PCM_VOL_A, r[DL_VOL_A]);
        if (!s_reg_cache_valid || r[DL_VOL_B] != s_reg_cache[DL_VOL_B]) WR(CS43131_PCM_VOL_B, r[DL_VOL_B]);
        if (!s_reg_cache_valid || r[DL_DSD_A] != s_reg_cache[DL_DSD_A]) WR(CS43131_DSD_VOL_A, r[DL_DSD_A]);
        if (!s_reg_cache_valid || r[DL_DSD_B] != s_reg_cache[DL_DSD_B]) WR(CS43131_DSD_VOL_B, r[DL_DSD_B]);
        if (!s_reg_cache_valid || r[DL_MUTE] != s_reg_cache[DL_MUTE])
        {
            bs_set(BS_HOST_MUTE, r[DL_MUTE]);
            if (r[DL_MUTE])
                dac_mute();
            else
                dac_unmute();
        }
    }
    if (!s_reg_cache_valid || ((m & CH_FILTER) && r[DL_FILT] != s_reg_cache[DL_FILT]))
        WR(CS43131_PCM_FILT_OPT, r[DL_FILT]);
    if (!s_reg_cache_valid || ((m & CH_PATH) && r[DL_PATH2] != s_reg_cache[DL_PATH2]))
        WR(CS43131_PCM_PATH_CTL_2, r[DL_PATH2]);
    if (m & CH_GAIN)
    {
        /* OUT_FS may only change with the amplifier powered down */
        int amp = bs_get(BS_AMP_ON);
        if (amp) amp_off();
        apply_gain(dl_range_code());
        if (amp) amp_on();
    }
    dac_unlock();
    for (int i = 0; i < DL_NREGS; i++)
        s_reg_cache[i] = r[i];
    s_reg_cache_valid = 1;
}

void dac_ctrl_task(server interface dac_if i_dac)
{
    timer t;
    unsigned time;
    int plugged = 0, raw_last = -1, idle = 0, ohm = -1, playing = 0;
    unsigned amp_wait = 0, profile_in = 0;
    unsigned last_status = 0, ticks = 0;
    evq_t q;
    unsigned fb[2];
    unsigned rem_seq = 0, bias_now = 0;

    q.head = q.n = 0;
    while (!bs_get(BS_READY))
        delay_milliseconds(1);
    dl_init();
    hs_init();
    hs_set_option(s_mic_on, s_remote_on);
    apply_changes(CH_VOL | CH_FILTER | CH_PATH);

/* XC has no closures: queue helpers as macros on the local queue */
#define EV_PUSH4(t_, a_, b_, c_, d_)                                    \
    do {                                                                \
        if (q.n < EVQ_LEN)                                              \
        {                                                               \
            unsigned k_ = (q.head + q.n) % EVQ_LEN;                     \
            q.type[k_] = (t_);                                          \
            q.d[k_][0] = (a_); q.d[k_][1] = (b_);                       \
            q.d[k_][2] = (c_); q.d[k_][3] = (d_);                       \
            if (q.n++ == 0)                                             \
                i_dac.event_ready();                                    \
        }                                                               \
    } while (0)
#define EV_FB()                                                         \
    do { if (fb[0]) EV_PUSH4(EV_FEEDBACK, fb[0], fb[1], 0, 0); } while (0)
#define EV_PROFILE_NOW()                                                \
    do {                                                                \
        unsigned w_[PROFILE_WORDS];                                     \
        dl_get_profile(w_);                                             \
        EV_PUSH4(EV_PROFILE, w_[0], w_[1], w_[2], w_[3]);               \
    } while (0)
#define EV_CURVE()                                                      \
    do {                                                                \
        unsigned c_[3];                                                 \
        if (dl_take_eq_curve(c_))                                       \
            EV_PUSH4(EV_EQ_CURVE, c_[0], c_[1], c_[2], 0);              \
    } while (0)

    t :> time;
    while (1)
    {
        select
        {
            case i_dac.cmd(unsigned c):
            {
                unsigned m = dl_cmd(c, fb);
                apply_changes(m);
                EV_FB();
                EV_CURVE();
                if (m & CH_PROFILE)
                    EV_PROFILE_NOW();
                if (c == CMD_DOSE_RESET)
                {
                    unsigned d[2];
                    if (dl_take_dose_event(d))
                        EV_PUSH4(EV_DOSE, d[0], d[1], 0, 0);
                }
                break;
            }

            case i_dac.host_volume(unsigned l_half, unsigned r_half, unsigned mute):
                apply_changes(dl_host_volume(l_half, r_half, mute));
                break;

            case i_dac.set_param(unsigned key, int value):
            {
                if (key == P_MIC_GAIN || key == P_MIC || key == P_REMOTE)
                    mic_param(key, value);
                else
                {
                    unsigned m = dl_set_param(key, value, fb);
                    apply_changes(m);
                    EV_FB();
                    EV_CURVE();
                    if (m & CH_PROFILE)
                        EV_PROFILE_NOW();
                }
                break;
            }

            case i_dac.set_pers(unsigned w[n], unsigned n):
            {
                unsigned p[PERS_WORDS];
                for (unsigned k = 0; k < PERS_WORDS; k++)
                    p[k] = (k < n) ? w[k] : 0;
                apply_changes(dl_set_pers(p));
                break;
            }

            case i_dac.get_block(unsigned id, unsigned d[n], unsigned n) -> unsigned words:
            {
                unsigned b[MEAS_BLOCK_WORDS];
                words = dl_block(id, b, MEAS_BLOCK_WORDS);
                for (unsigned k = 0; k < n && k < words; k++)
                    d[k] = b[k];
                break;
            }

            case i_dac.conv_load(unsigned kind, unsigned paths, unsigned taps, unsigned fs_ir, int gain_cdb) -> unsigned send:
                send = dl_conv_load(kind, paths, taps, fs_ir, gain_cdb);
                break;

            case i_dac.conv_data(unsigned w[n], unsigned n):
            {
                unsigned b[64];
                unsigned k = (n > 64) ? 64 : n;
                for (unsigned j = 0; j < k; j++)
                    b[j] = w[j];
                dl_conv_data(b, k);
                break;
            }

            case i_dac.conv_done():
                dl_conv_done();
                break;

            case i_dac.conv_off():
                dl_conv_off();
                break;

            case i_dac.set_band(unsigned idx, unsigned type, unsigned freq_hz, int gain_ddb, unsigned q_milli):
                apply_changes(dl_set_band(idx, type, freq_hz, gain_ddb, q_milli));
                break;

            case i_dac.load_profile(unsigned w[n], unsigned n):
            {
                unsigned p[PROFILE_WORDS];
                for (unsigned k = 0; k < PROFILE_WORDS; k++)
                    p[k] = (k < n) ? w[k] : 0;
                apply_changes(dl_load_profile(p));
                profile_in = 1;
                break;
            }

            case i_dac.get_telemetry(unsigned tl[n], unsigned n):
            {
                unsigned tt[T_WORDS];
                dl_telemetry(tt);
                tt[T_STATUS] |= last_status;
                tt[T_I2C_ERR] = bs_get(BS_I2C_ERR);
                tt[T_HEADSET] = (unsigned) hs_state() | ((unsigned) hs_calibrated() << 4)
                              | ((unsigned) hs_mic_live() << 5) | (s_adc << 8) | (hs_presses() << 16);
                tt[T_MIC_MV] = (unsigned) hs_last_mv();
                tt[T_MIC] = s_mic_gain_db | ((unsigned) s_mic_on << 8) | ((unsigned) s_remote_on << 9)
                          | (hs_peak_ddb(dsp_mic_peak()) << 16);
                for (unsigned k = 0; k < n && k < T_WORDS; k++)
                    tl[k] = tt[k];
                break;
            }

            case i_dac.get_bands(int bd[n], unsigned n) -> unsigned seq:
            {
                int tb[DISP_IN_WORDS], bnd[DSP_N_OCTAVES], lv[4];
                seq = dsp_read_bands(bnd);
                for (unsigned k = 0; k < DSP_N_OCTAVES; k++)
                    tb[DI_BAND0 + k] = bnd[k];
                tb[DI_CLIPS] = (int) dsp_read_levels(lv);
                for (unsigned k = 0; k < 4; k++)
                    tb[DI_RMS_L + k] = lv[k];
                tb[DI_FLAGS] = (int) last_status;
                {
                    unsigned bn[2];
                    dsp_beat_now(bn);
                    tb[DI_BEAT] = (int) bn[0];
                    tb[DI_BEAT_AGO] = (int) bn[1];
                }
                for (unsigned k = 0; k < n && k < DISP_IN_WORDS; k++)
                    bd[k] = tb[k];
                break;
            }

            case i_dac.pop_event(unsigned d[n], unsigned n) -> unsigned type:
                if (q.n == 0)
                {
                    type = EV_NONE;
                    break;
                }
                type = q.type[q.head];
                for (unsigned k = 0; k < n && k < EV_WORDS; k++)
                    d[k] = q.d[q.head][k];
                q.head = (q.head + 1) % EVQ_LEN;
                q.n--;
                if (q.n)
                    i_dac.event_ready();
                break;

            case t when timerafter(time + TICK_MS * XS1_TIMER_KHZ) :> time:
            {
                unsigned fs = dsp_fs();
                unsigned silent = dsp_silent_frames();
                int raw;
                unsigned st, m;

                playing = (fs != 0) && (silent < fs * 3 / 10);
                dl_set_fs(fs);

                /* jack: debounced level from the DAC, two equal reads in a row */
                dac_lock();
                raw = (RD(CS43131_HP_STATUS) & 0x40) ? 1 : 0;
                dac_unlock();
                if (raw == raw_last && raw != plugged)
                {
                    plugged = raw;
                    if (plugged)
                    {
                        dac_lock();
                        amp_off();
                        ohm = measure_load();
                        dac_unlock();
                        idle = 0;
                        profile_in = 0;
                        apply_changes(dl_load_result(ohm));         /* full scale from the load */
                        EV_PUSH4(EV_LOAD, (unsigned) ohm, dl_range_code(), 0, 0);
                        EV_PUSH4(EV_FEEDBACK, FB_LOAD, dl_range_code(), 0, 0);
                        amp_wait = AMP_WAIT_TICKS;                  /* amp on once the profile is in */
                    }
                    else
                    {
                        if (dl_option(OPT_PAUSE_UNPLUG) && playing)
                            EV_PUSH4(EV_PAUSE, 0, 0, 0, 0);
                        bs_set(BS_WANT_AMP, 0);
                        amp_wait = 0;
                        dac_lock();
                        amp_off();
                        dac_unlock();
                        (void) dl_unplugged();
                        ohm = -1;
                    }
                }
                raw_last = raw;

                if (amp_wait && plugged && (profile_in || --amp_wait == 0))
                {
                    amp_wait = 0;
                    bs_set(BS_WANT_AMP, 1);
                    dac_lock();
                    amp_on();             /* mute state stays with lib_xua's rate-change callbacks */
                    dac_unlock();
                }

                /* idle power: amp off after a stretch of digital silence, back on with audio
                 * (the test generator and the self-measurement count as audio) */
                if (dl_generator_on())
                    silent = 0;
                if (plugged && fs && !amp_wait)
                {
                    if (!idle && silent > fs * (unsigned) dl_option(OPT_IDLE_S))
                    {
                        idle = 1;
                        bs_set(BS_WANT_AMP, 0);
                        dac_lock();
                        amp_off();
                        dac_unlock();
                    }
                    else if (idle && silent == 0)
                    {
                        idle = 0;
                        bs_set(BS_WANT_AMP, 1);
                        dac_lock();
                        amp_on();
                        dac_unlock();
                    }
                }

#if MIC_IN
                /* headset: remote keys, 3-pole / 4-pole, mic gate, MICBIAS calibration */
                if (s_adc)
                {
                    int lv[1];
                    unsigned ho[HS_OUT_N];
                    unsigned sq = dsp_remote_level(lv);
                    int fresh = (sq != rem_seq);
                    rem_seq = sq;
                    if (hs_tick(plugged, lv[0], fresh, ho))
                        EV_PUSH4(EV_REMOTE, ho[HS_OUT_HELD], ho[HS_OUT_WENT], 0, 0);
                    if (ho[HS_OUT_BIAS] != bias_now)
                    {
                        bias_now = ho[HS_OUT_BIAS];
                        dac_lock();
                        adc_set(ADC_BIAS_CFG, bias_now ? 0x10 : 0x00);
                        dac_unlock();
                    }
                    dsp_set_mic(hs_mic_live());
                    dl_set_headset(hs_state() == HS_MIC);
                }
#endif

                /* DoP: follow what the audio thread sees (rate changes reset the DAC to PCM) */
                if (dsp_dop_active() != (int) bs_get(BS_DOP) && (fs == 176400 || fs == 352800 || bs_get(BS_DOP)))
                {
                    int amp = bs_get(BS_AMP_ON);
                    dac_lock();
                    if (amp) amp_off();
                    set_dop(dsp_dop_active(), fs);
                    if (amp) amp_on();
                    dac_unlock();
                }

                /* DSP, loudness, safety limits, DAC volume giveback, dose */
                m = dl_tick(TICK_MS, playing, fb);
                apply_changes(m);
                EV_FB();
                EV_CURVE();
                {
                    unsigned d[2];
                    if (dl_take_dose_event(d))
                        EV_PUSH4(EV_DOSE, d[0], d[1], 0, 0);
                }
                if (dl_take_conv_reload())
                    EV_PUSH4(EV_CONV_RELOAD, 0, 0, 0, 0);

                /* status for the LED: on change, and every second */
                st = dl_status_flags();
                if (plugged)                    st |= ST_PLUGGED;
                if (playing)                    st |= ST_PLAYING;
                if (fs > 48000)                 st |= ST_HIRES;
                if (bs_get(BS_DOP) || (st & ST_DSD_PCM)) st |= ST_DOP;   /* DSD either way: magenta */
                if (fs && (fs % 11025) == 0)    st |= ST_FAM441;
                if (bs_get(BS_AMP_ON))          st |= ST_AMP_ON;
                if (hs_state() == HS_MIC)       st |= ST_HEADSET;
                if (st != last_status || ++ticks >= 1000 / TICK_MS)
                {
                    EV_PUSH4(EV_STATUS, st, fs, (unsigned) ohm, 0);
                    last_status = st;
                    ticks = 0;
                }
                break;
            }
        }
    }
}
