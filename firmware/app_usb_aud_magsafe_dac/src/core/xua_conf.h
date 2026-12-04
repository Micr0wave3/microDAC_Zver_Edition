// MagSafe hi-fi DAC, firmware 3.3 (rev 3.0 board and later): lib_xua configuration (board options are in
// src/extensions/board.h).
// Anything not set here takes the lib_xua default (lib_xua/api/xua_conf_default.h).
#ifndef _XUA_CONF_H_
#define _XUA_CONF_H_

/*** Function ***/
#define AUDIO_CLASS             (2)         /* USB Audio Class 2.0: iOS, macOS, Android, Linux, Windows 10+ */
#define XUA_SYNCMODE            (XUA_SYNCMODE_ASYNC)   /* the DAC clock is the board oscillator, never the USB bus */
#define XUA_USE_SW_PLL          (0)         /* MCLK comes from the two oscillators, not the XU316 app PLL */
#define CODEC_MASTER            (0)         /* XU316 drives BCLK and LRCK */
#define XUA_PCM_FORMAT          (XUA_PCM_FORMAT_I2S)
#define XUA_I2S_N_BITS          (32)

/* Firmware 3.3: a class-compliant USB MIDI port (one in, one out) that carries the control console
 * as SysEx (src/extensions/midi_sysex.h). The iPhone app needs it: iOS apps can't send USB vendor
 * requests. Build with -DMIDI_CONTROL=0 to leave it out. */
#ifndef MIDI_CONTROL
#define MIDI_CONTROL            (1)
#endif
#if MIDI_CONTROL
#define MIDI                    (1)
#else
#define MIDI                    (0)
#endif
#define XUA_SPDIF_TX_EN         (0)
#define XUA_SPDIF_RX_EN         (0)
#define XUA_ADAT_TX_EN          (0)
#define XUA_ADAT_RX_EN          (0)
#define MIXER                   (0)
#define MAX_MIX_COUNT           (0)
#define HID_CONTROLS            (1)         /* five media buttons as USB HID consumer keys:
                                               src/extensions/board_ctrl.xc, hid_buttons.*,
                                               src/core/hid_report_descriptor.h */
#define DSD_CHANS_DAC           (0)         /* lib_xua stays PCM: DSD arrives as DoP in 24-bit PCM at
                                               176.4 / 352.8 kHz and the CS43131 decodes it (dsp.c
                                               detects the markers, audiohw.xc switches the DAC) */

/*** Volume: the phone's volume control is applied by the CS43131, not by lib_xua (firmware 2.5).
 *** With no mixer, XUA_OUT_VOLUME_IN_MIXER = 1 means lib_xua still answers the host's volume and
 *** mute requests but never scales the samples; src/extensions/hostvol.c reads the values and
 *** the DAC controller writes them to the DAC's volume registers. ***/
#ifndef VOLUME_IN_DAC
#define VOLUME_IN_DAC           (1)
#endif
#if VOLUME_IN_DAC
#define XUA_OUT_VOLUME_IN_MIXER (1)
#endif
#define MIN_VOLUME              (0xA000)    /* -96 dB */
#define MAX_VOLUME              (0x0000)    /* 0 dB */
#define VOLUME_RES              (0x0080)    /* 0.5 dB, the DAC's step */

/*** Channels: one stereo output, and (rev 3.0, MIC_IN) one USB input channel carrying the headset
 *** mic for calls. The TLV320ADC3120 sends two I2S channels: slot 0 the mic, slot 1 the remote's
 *** DC sense, which only the firmware reads (dsp.c). LOOPBACK_IN (experimental) instead makes a
 *** 2-channel input carrying exactly what goes to the DAC, for measurements. Keep these two
 *** defaults in step with board.h. ***/
#ifndef LOOPBACK_IN
#define LOOPBACK_IN             (0)
#endif
#ifndef MIC_IN
#if LOOPBACK_IN
#define MIC_IN                  (0)
#else
#define MIC_IN                  (1)
#endif
#endif
#define I2S_CHANS_DAC           (2)
#if MIC_IN
#define I2S_CHANS_ADC           (2)
#define NUM_USB_CHAN_IN         (1)
#elif LOOPBACK_IN
#define I2S_CHANS_ADC           (0)
#define NUM_USB_CHAN_IN         (2)
#else
#define I2S_CHANS_ADC           (0)
#define NUM_USB_CHAN_IN         (0)
#endif
#define NUM_USB_CHAN_OUT        (2)

/*** Formats: lib_xua defaults for alternates 1-3 are 24, 16 and 32 bit; offer all three so the
 *** host never has to requantise (16- and 24-bit FLAC are sent bit-exact) ***/
#define OUTPUT_FORMAT_COUNT     (3)

/*** Clocks ***/
#define MCLK_441                (512 * 44100)   /* 22.5792 MHz oscillator */
#define MCLK_48                 (512 * 48000)   /* 24.576 MHz oscillator */
#define MIN_FREQ                (44100)
#define MAX_FREQ                (384000)
#define DEFAULT_FREQ            (44100)

/*** Tiles ***/
#define XUA_XUD_TILE_NUM        (0)
#define XUA_AUDIO_IO_TILE_NUM   (1)
#define XUA_MIDI_TILE_NUM       (0)         /* next to endpoint 0 and the dev console (devcon.c) */

/*** USB identity ***/
/* XMOS VID with an XMOS evaluation PID: fine for your own use. Get your own VID/PID
 * (or an XMOS-allocated PID) before making more than a handful of these. */
#define VENDOR_ID               (0x20B1)
#define PID_AUDIO_2             (0x0016)
#define PID_AUDIO_1             (0x0017)
#define DFU_PID                 (0xD000 + PID_AUDIO_2)
#define VENDOR_STR              "DIY Audio"
#define PRODUCT_STR_A2          "MagSafe Hi-Fi DAC"
#define PRODUCT_STR_A1          "MagSafe Hi-Fi DAC (UAC1)"

/*** Power: bus powered from the phone ***/
#define XUA_POWERMODE           (XUA_POWERMODE_BUS)
#define XUA_BMAX_POWER          (125)       /* 250 mA in 2 mA units; measured draw is well below this.
                                               With a charger on J4 the board runs from the charger. */

/*** DFU: firmware updates over USB, flash is a Winbond W25Q32JW (1.8 V, 4 MB) ***/
#define XUA_DFU_EN              (1)

#define FL_QUADDEVICE_W25Q32JW \
{ \
    0,                      /* UNKNOWN */ \
    256,                    /* page size */ \
    16384,                  /* num pages (4 MB) */ \
    3,                      /* address size */ \
    3,                      /* log2 clock divider */ \
    0x9F,                   /* QSPI_RDID */ \
    0,                      /* id dummy bytes */ \
    3,                      /* id size in bytes */ \
    0xEF6016,               /* JEDEC ID: Winbond, W25Q32JW (1.8 V) */ \
    0x20,                   /* QSPI_SE: 4 KB sector erase */ \
    4096,                   /* sector erase size */ \
    0x06,                   /* QSPI_WREN */ \
    0x04,                   /* QSPI_WRDI */ \
    PROT_TYPE_NONE,         /* never rewrite the status registers (keeps the QE bit intact) */ \
    {{0,0},{0,0}},          /* QSPI_SP, QSPI_SU (unused) */ \
    0x02,                   /* QSPI_PP */ \
    0xEB,                   /* QSPI_READ_FAST: quad I/O read */ \
    1,                      /* 1 read dummy byte */ \
    SECTOR_LAYOUT_REGULAR,  /* sector layout */ \
    {4096,{0,{0}}},         /* regular sector sizes */ \
    0x05,                   /* QSPI_RDSR */ \
    0x01,                   /* QSPI_WRSR */ \
    0x01,                   /* QSPI_WIP_BIT_MASK */ \
}

/* lib_dfu 2.x (used by lib_xua 5.5) reads DFU_USER_FLASH_DEVICE; DFU_FLASH_DEVICE is the older
 * name, kept for lib_xua versions before 5.3. Firmware 2.4 only set the old one, so lib_dfu fell
 * back to SFDP discovery (which the W25Q32JW supports). The settings store uses the same spec. */
#define DFU_USER_FLASH_DEVICE   FL_QUADDEVICE_W25Q32JW
#define DFU_FLASH_DEVICE        FL_QUADDEVICE_W25Q32JW

#endif
