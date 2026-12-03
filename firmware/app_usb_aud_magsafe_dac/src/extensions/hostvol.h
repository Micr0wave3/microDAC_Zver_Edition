// MagSafe hi-fi DAC, firmware 2.5: the phone's volume (hostvol.c, tile 0). C and XC.
#ifndef HOSTVOL_H_
#define HOSTVOL_H_

/* v[0], v[1] = left / right attenuation in 0.5 dB (254 = off), v[2] = mute.
 * Returns 1 when something changed since the last call. */
int hostvol_poll(unsigned v[3]);

#endif
