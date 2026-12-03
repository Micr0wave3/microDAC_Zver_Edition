// MagSafe hi-fi DAC, firmware 3.0 (rev 3.0 board): the 4-pole headset on J2 (headset.c).
//
// Hardware: the jack's sleeve (CTIA mic contact) is biased from the TLV320ADC3120's MICBIAS
// (2.75 V) through R45 (2.2k). The ADC's channel 2 records the mic (AC-coupled, C80 / C81);
// channel 1 watches the same contact DC-coupled through R46 (22k), so the remote's keys show up
// as voltage steps (CTIA / Android headset spec: 0 ohm play, 135 ohm assistant, 240 ohm vol+,
// 470 ohm vol-, an idle mic sits at 1-2.2 V). A 3-pole plug shorts the contact to ground.
//
// Everything here runs in the DAC controller task (tile 1) every HS_TICK_MS; it is plain C so the
// host tests can drive it. The audio hub (dsp.c) supplies the averaged channel-1 level.
#ifndef HEADSET_H_
#define HEADSET_H_

#define HS_TICK_MS              (20)        /* = TICK_MS in audiohw.xc */

/* hs_tick() out[] */
#define HS_OUT_HELD             (0)         /* HID keys held now (HID_BIT_* mask) */
#define HS_OUT_WENT             (1)         /* HID keys that went down this tick (taps) */
#define HS_OUT_BIAS             (2)         /* MICBIAS wanted: 0 = VREF 2.75 V, 1 = VREF x 1.096 */
#define HS_OUT_N                (3)

/* hs_state() */
#define HS_NONE                 (0)         /* nothing plugged */
#define HS_SETTLE               (1)         /* plug just went in */
#define HS_3POLE                (2)         /* no mic: sleeve shorts the mic contact */
#define HS_MIC                  (3)         /* 4-pole with a mic: mic and remote live */

/* calibration with the jack empty: the contact then sits at MICBIAS (through R45, loaded by the
 * 42k of R46 + the ADC input), at two MICBIAS settings the ADC makes itself */
#define HS_CAL_LO_MV            (2750)
#define HS_CAL_HI_MV            (3014)
#define HS_BIAS_MV              (2750)      /* MICBIAS while a headset is in */

void hs_init(void);
/* options (dev console / flash): mic to USB on, remote keys on */
void hs_set_option(int mic_on, int remote_on);
/* level -> millivolts at the mic contact (nominal scale until calibrated) */
int  hs_level_mv(int lvl);
/* 0 = calibration accepted, -1 = implausible (the previous scale stays) */
int  hs_calibrate(int lvl_lo, int lvl_hi);
/* every HS_TICK_MS: jack state, the hub's latest averaged channel-1 level (24-bit counts), and
 * whether a new level arrived since the last tick. Returns 1 when out[] has keys for the phone. */
int  hs_tick(int plugged, int lvl, int fresh, unsigned out[HS_OUT_N]);

int  hs_state(void);
int  hs_mic_live(void);                     /* the hub should send the mic (not gated) */
int  hs_last_mv(void);                      /* latest contact voltage, mV */
int  hs_calibrated(void);                   /* 1 once a calibration was accepted */
unsigned hs_presses(void);                  /* remote key presses since boot */
/* a 31-bit |sample| peak as 0.1 dB below full scale (0 = full scale, 0xFFFF = silence) */
unsigned hs_peak_ddb(unsigned peak);

#endif
