// MagSafe hi-fi DAC, firmware 3.2: settings that survive power-off (tile 0, settings_store.c).
//
// Up to STORE_PROFILES headphone profiles, keyed by the DC resistance the DAC measures at
// plug-in, plus the custom EQ, the listening dose and a boot counter. Callable from C and XC.
#ifndef SETTINGS_STORE_H_
#define SETTINGS_STORE_H_

#include "profile.h"

#define STORE_PAGE_BYTES        (256)
#define STORE_PROFILES          (8)         /* slot 0 = default / unknown load */
#define STORE_FIRST_SECTOR      (1)         /* data-partition sectors used: 1 ... 4 */
#define STORE_SECTORS           (4)
#define STORE_SAVE_DELAY_MS     (5000)      /* settle time after a change before writing */
#define STORE_DOSE_DELAY_MS     (600000)    /* the dose alone is written at most every 10 min */

void     store_init(void);                                      /* reads the flash; call first */

/* profiles */
int      store_boot_profile(unsigned w[PROFILE_WORDS]);         /* the one in use at power-off */
int      store_profile_for(int ohm, unsigned w[PROFILE_WORDS]); /* 1 = known headphone, 0 = new */
void     store_update_current(const unsigned w[PROFILE_WORDS]); /* settings changed on tile 1 */
void     store_forget_profiles(void);

/* custom EQ */
unsigned store_custom_count(void);
int      store_custom_preamp(void);                             /* 0.1 dB */
int      store_custom_band(unsigned idx, unsigned b[4]);        /* type, freq, gain (0.1 dB), Q x 1000 */
void     store_set_custom_band(unsigned idx, unsigned type, unsigned freq, int gain_ddb, unsigned q_milli);
void     store_set_custom_preamp(int ddb);
void     store_set_custom_count(unsigned n);

/* spectrum display settings (display.h ui word) */
unsigned store_ui(void);
void     store_set_ui(unsigned w);

/* firmware 3.2 global options (board_ctrl.xc OPT_* bits; 0 = every default) and the personal EQ
 * (profile.h packing) */
unsigned store_opts(void);
void     store_set_opts(unsigned w);
void     store_pers(unsigned w[PERS_WORDS]);
void     store_set_pers(const unsigned w[PERS_WORDS]);

/* firmware 3.4: the newer global settings and the games' best scores, in their own small ring
 * (sectors 5-6, the same scheme as the main image). Keys SX_*; store_ext_key() maps a P_* key to
 * its SX_* key (-1 if it isn't one of them). Values start at their build defaults. */
#define SX_CHAR                 (0)
#define SX_CHAR_DRIVE           (1)
#define SX_CHAR_NOISE           (2)
#define SX_CHAR_WOW             (3)
#define SX_CONV                 (4)         /* IR slot, -1 none */
#define SX_NS                   (5)
#define SX_AWARE                (6)
#define SX_DUCK_DB              (7)
#define SX_TALK_DB              (8)
#define SX_SIDETONE             (9)
#define SX_SFX_DB               (10)
#define SX_BEST0                (11)        /* best score, game 1 (GAME_SNAKE) ... game 4 */
#define SX_N                    (24)        /* the rest is spare */
#define EXT_FIRST_SECTOR        (5)
#define EXT_SECTORS             (2)

int      store_ext(unsigned sx);
void     store_set_ext(unsigned sx, int v);
int      store_ext_key(unsigned p_key);

/* listening dose */
unsigned store_dose(void);                                      /* mPa2s */
unsigned store_play_s(void);
void     store_set_dose(unsigned mpa2s, unsigned play_s);

/* housekeeping, every few ms from the board controller; returns 1 when it wrote the flash */
int      store_tick(unsigned ms);
void     store_save_now(void);
void     store_stats(unsigned s[6]);    /* boot count, sequence, writes, write errors, busy skips, profiles */

/* flash access (flash_port.c) */
#ifndef __XC__
#include <stdint.h>
int      fp_open(void);
void     fp_close(void);
unsigned fp_num_sectors(void);
unsigned fp_pages_per_sector(unsigned sector);
int      fp_read_page(unsigned page, uint8_t buf[STORE_PAGE_BYTES]);
int      fp_write_page(unsigned page, const uint8_t buf[STORE_PAGE_BYTES]);
int      fp_erase_sector(unsigned sector);
#endif

#endif
