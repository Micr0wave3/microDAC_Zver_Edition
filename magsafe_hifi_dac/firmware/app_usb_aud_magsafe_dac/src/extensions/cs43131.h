// CS43131 register map (subset used by this board, firmware 2.5).
// Addresses and bit fields follow the Linux cs43130 driver (sound/soc/codecs/cs43130.h),
// which Cirrus Logic maintains for the CS43130/CS43131/CS43198/CS4399 family.
#ifndef CS43131_H_
#define CS43131_H_

#define CS43131_I2C_ADDR        (0x30)      // 7-bit address

// I2C framing: 24-bit register address + 1 pad byte, then 8-bit data
#define CS43131_DEVID_AB        (0x010000)  // reads 0x43
#define CS43131_DEVID_CD        (0x010001)  // reads 0x13
#define CS43131_DEVID_E         (0x010002)  // upper nibble 0x1
#define CS43131_REV_ID          (0x010004)
#define CS43131_SYS_CLK_CTL_1   (0x010006)  // [2] MCLK_INT (0: 24.576, 1: 22.5792)  [1:0] MCLK_SRC_SEL
#define CS43131_SP_SRATE        (0x01000B)
#define CS43131_SP_BITSIZE      (0x01000C)  // [1:0] ASP size: 0=32, 1=24, 2=16, 3=8 bit
#define CS43131_PAD_INT_CFG     (0x01000D)  // [1] XSP tri-state  [0] ASP tri-state
#define CS43131_DXD1            (0x010010)  // test-key register used in Cirrus power sequences
#define CS43131_PWDN_CTL        (0x020000)
#define CS43131_ASP_NUM_1       (0x040010)
#define CS43131_ASP_NUM_2       (0x040011)
#define CS43131_ASP_DEN_1       (0x040012)
#define CS43131_ASP_DEN_2       (0x040013)
#define CS43131_ASP_LRCK_HI_1   (0x040014)
#define CS43131_ASP_LRCK_HI_2   (0x040015)
#define CS43131_ASP_LRCK_PER_1  (0x040016)
#define CS43131_ASP_LRCK_PER_2  (0x040017)
#define CS43131_ASP_CLOCK_CONF  (0x040018)
#define CS43131_ASP_FRAME_CONF  (0x040019)
#define CS43131_ASP_CH_1_LOC    (0x050000)
#define CS43131_ASP_CH_2_LOC    (0x050001)
#define CS43131_ASP_CH_1_SZ_EN  (0x05000A)
#define CS43131_ASP_CH_2_SZ_EN  (0x05000B)
#define CS43131_DSD_VOL_B       (0x070000)  // 0x00 = 0 dB, 0.5 dB steps down
#define CS43131_DSD_VOL_A       (0x070001)
#define CS43131_DSD_PATH_CTL_1  (0x070002)  // [1:0] mute B/A (reset 0xA8: unmuted)
#define CS43131_DSD_INT_CFG     (0x070003)  // [2] DSD master
#define CS43131_DSD_PATH_CTL_2  (0x070004)  // [6:5] DSD source (2 = ASP, i.e. DoP)  [4] DSD_EN
                                            // [2] speed (0 = 64 Fs / DoP 176.4k, 1 = 128 Fs / 352.8k)
                                            // [1] MIX_PCM_PREP (reset 1)
#define CS43131_HP_OUT_CTL_1    (0x080000)  // [5:4] OUT_FS 0.5/1/1.41/1.73 V; change only with PDN_HP set
#define CS43131_DXD13           (0x080032)  // pop-free headphone power-up
#define CS43131_PCM_FILT_OPT    (0x090000)  // [7] FILTER_SLOW_FASTB  [6] PHCOMP_LOWLATB (1 = linear phase,
                                            // 0 = low latency / minimum phase)  [5] NOS  [2] PCM_WBF_EN
                                            // [1] HIGH_PASS  [0] DEEMP_ON   (reset 0x02)
#define CS43131_PCM_VOL_B       (0x090001)  // 0x00 = 0 dB, 0.5 dB steps down to 0xFE = -127 dB
#define CS43131_PCM_VOL_A       (0x090002)
#define CS43131_PCM_PATH_CTL_1  (0x090003)  // [7] RAMP_DOWN  [6] VOL_BEQA  [5:4] SZC (2 = soft ramp)
                                            // [3] AMUTE  [2] AMUTEBEQA  [1] MUTE_A  [0] MUTE_B (reset 0xA8)
#define CS43131_PCM_PATH_CTL_2  (0x090004)  // [3] INV_A  [2] INV_B  [1] SWAP_CHAN  [0] COPY_CHAN
#define CS43131_CLASS_H_CTL     (0x0B0000)
#define CS43131_HP_DETECT       (0x0D0000)  // [7:6] CTRL (3 = on)  [5] INV  [4:3] plug debounce  [2:1] unplug debounce
#define CS43131_HP_STATUS       (0x0D0001)  // [6] plugged (debounced)  [5] unplugged (debounced)
#define CS43131_HP_LOAD_1       (0x0E0000)  // [7] EN  [4] channel (0 = A)  [1] AC start  [0] DC start
#define CS43131_HP_MEAS_LOAD_1  (0x0E0003)
#define CS43131_HP_MEAS_LOAD_2  (0x0E0004)
#define CS43131_HP_DC_STAT_1    (0x0E000D)  // load in ohm = (STAT_1 >> 3) | (STAT_2 << 5)
#define CS43131_HP_DC_STAT_2    (0x0E000E)
#define CS43131_INT_STATUS_1    (0x0F0000)  // [0] PDN_DONE (sticky, clears on read)
#define CS43131_INT_STATUS_4    (0x0F0003)  // load measurement: [7] no DC [6] unplug [4] out of range
                                            // [2] DC done [1] off done [0] on done (sticky)
#define CS43131_INT_MASK_1      (0x0F0010)
#define CS43131_INT_MASK_4      (0x0F0013)

// PWDN_CTL bits (1 = powered down)
#define PDN_XSP                 (1 << 7)
#define PDN_ASP                 (1 << 6)
#define PDN_DSDIF               (1 << 5)
#define PDN_HP                  (1 << 4)
#define PDN_XTAL                (1 << 3)
#define PDN_PLL                 (1 << 2)
#define PDN_CLKOUT              (1 << 1)

// SYS_CLK_CTL_1 values
#define MCLK_SRC_EXT            (0x00)      // XTI/MCLK pin (driven by the board oscillators)
#define MCLK_SRC_RCO            (0x02)      // internal RC oscillator, used while MCLK changes
#define MCLK_INT_22M5792        (0x04)
#define MCLK_INT_24M576         (0x00)

#define PCM_MUTE_AB             (0x03)
#define PCM_PATH1_BASE          (0xAC)      // ramp down, soft ramp, auto-mute on both channels, B != A
#define DSD_MUTE_AB             (0x03)

// ASP_CH_x_SZ_EN: [3] LRCK phase  [2] enable  [1:0] resolution (2 = 24 bit, 3 = 32 bit)
#define ASP_CH1_32              (0x07)
#define ASP_CH2_32              (0x0F)
#define ASP_CH1_24              (0x06)
#define ASP_CH2_24              (0x0E)

#endif
