// Globals shared between lib_xua's main() and this board's extensions (firmware 2.5, see
// src/extensions/audiohw.xc, board_ctrl.xc and dsp.c)
#ifndef XUA_CONF_GLOBALS_H_
#define XUA_CONF_GLOBALS_H_

#include "i2c.h"
#include "hid_buttons.h"
#include "board_if.h"
#include "dsp.h"
#include "conv.h"
#include "ns.h"

/* I2C client used by AudioHwInit()/AudioHwConfig() and dac_ctrl_task() on the audio tile */
extern unsafe client interface i2c_master_if i_i2c_client;

/* I2C master task, runs on tile 0 where the I2C lines are */
extern void board_i2c_master(server interface i2c_master_if i2c[2]);

/* tile 0: buttons, phone volume, settings store, dev console, USB-C PD controller, LED */
extern void board_ctrl_task(client interface i2c_master_if i2c, client interface dac_if i_dac);

/* tile 1: DAC controller */
extern void dac_ctrl_task(server interface dac_if i_dac);

/* Two I2C clients, the tile 0 <-> tile 1 interface, and the DSP pipeline channels on tile 1:
 * hub -> EQ left / right, EQ -> stereo core, stereo core -> hub; firmware 3.4: the left EQ core
 * (tile 1) <-> the noise suppressor (tile 0) */
#if NS_ENABLE
#define NS_CHAN_DECLARATION     streaming chan c_ns;
#else
#define NS_CHAN_DECLARATION
#endif
#define USER_MAIN_DECLARATIONS  interface i2c_master_if i2c[2]; interface dac_if i_dac; \
                                streaming chan c_dsp_l, c_dsp_r, c_dsp_mid_l, c_dsp_mid_r, c_dsp_ret; \
                                NS_CHAN_DECLARATION

#endif
