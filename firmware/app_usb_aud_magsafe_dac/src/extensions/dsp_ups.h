// MagSafe hi-fi DAC, firmware 3.2: switchable upsampling to 352.8 / 384 kHz (dsp_ups.c).
//
// lib_xua runs the DAC at the USB stream rate. With the patch in firmware/patches the audio hub
// can run its I2S side 2, 4 or 8 times faster: UserUpsRatio() picks the ratio before every clock
// set-up, UserBufferManagement() (dsp.c) hands each processed stereo frame to the upsampler
// thread, and UserUpsFrame() feeds the hub one interpolated frame per I2S frame (and averages the
// headset ADC's samples back down to the stream rate). A change of setting restarts the hub's
// I2S side (about 50 ms of silence). DoP and the self-measurement always run at the stream rate.
//
// The upsampler is a 96-tap-per-phase linear-phase polyphase FIR (tools/gen_ups_fir.py: pass
// band flat to 0.4535 fs within 0.00001 dB, 135 dB down from 0.5465 fs), on the VPU.
#ifndef DSP_UPS_H_
#define DSP_UPS_H_

#define UPS_TARGET_441          (352800)
#define UPS_TARGET_48           (384000)
#define UPS_MAX_RATIO           (8)

/* reasons the DAC is held at the stream rate (ups_hold) */
#define UPS_HOLD_DOP            (1u << 0)
#define UPS_HOLD_MEAS           (1u << 1)
#define UPS_HOLD_OVERLOAD       (1u << 2)

/* ---- lib_xua audio hub hooks (patched xua_audiohub.xc), C and XC */
unsigned UserUpsRatio(unsigned usbFreq);
void     UserUpsFrame(unsigned counter, unsigned samplesOut[], unsigned samplesIn[]);
unsigned UserUpsRestart(void);

/* ---- DAC controller (dac_logic.c, tile 1) */
void     ups_set_enable(int on);
int      ups_enabled(void);
void     ups_hold(unsigned bits, int on);
unsigned ups_hold_bits(void);
unsigned ups_ratio(void);                   /* I2S frames per stream frame now */
unsigned ups_i2s_fs(void);                  /* rate the DAC runs at (0 before the first stream) */
unsigned ups_wanted(unsigned fs);           /* the ratio the settings ask for at stream rate fs */
void     ups_tick(unsigned fs);             /* asks the hub to restart when wanted != running */
unsigned ups_misses(void);
unsigned ups_read_ticks(void);              /* worst ticks per input frame since the last read */

#ifndef __XC__
#include <stdint.h>
/* ---- audio hub (dsp.c, UserBufferManagement / Init) */
void     ups_hub_init(unsigned usb_fs);
int      ups_hub_active(void);              /* ratio > 1 */
/* hand one processed frame to the upsampler; out[] gets the first interpolated frame to play */
void     ups_hub_frame(int32_t l, int32_t r, unsigned out[2]);
#endif

#endif
