// MagSafe hi-fi DAC firmware 2.5: per-tile shared state and the DAC register-sequence lock (board_state.c).
#ifndef BOARD_STATE_H_
#define BOARD_STATE_H_

/* Keys (tile 1 uses all of them; each tile has its own copy) */
#define BS_READY        (0)     /* AudioHwInit() finished */
#define BS_AMP_ON       (1)     /* CS43131 headphone amplifier powered */
#define BS_WANT_AMP     (2)     /* plugged and not idle: rate changes power the amp back up */
#define BS_DOP          (3)     /* DAC switched to DoP decoding */
#define BS_FS           (4)     /* sample rate the DAC is configured for */
#define BS_TRIM         (5)     /* DAC attenuation, 0.5 dB units */
#define BS_I2C_ERR      (6)     /* I2C transactions that failed */
#define BS_HP_CTL       (7)     /* HP_OUT_CTL_1 value chosen from the load */
#define BS_CLASSH       (8)     /* CLASS_H_CTL value chosen from the load */
#define BS_HOST_MUTE    (9)     /* the phone muted the output (firmware 2.5: volume in the DAC) */
#define BS_XUA_MUTE     (10)    /* lib_xua's rate-change mute is in force */
#define BS_N_KEYS       (11)

unsigned bs_get(unsigned key);
void bs_set(unsigned key, unsigned v);
void bs_add(unsigned key, unsigned v);

void dac_lock_init(void);
void dac_lock(void);
void dac_unlock(void);

#endif
