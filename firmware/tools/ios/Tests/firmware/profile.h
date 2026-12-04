// MagSafe hi-fi DAC, firmware 3.2: per-headphone settings (a "profile"), the custom EQ and the
// personal (hearing-test) EQ. A profile travels between the tiles as four 32-bit words and lives in
// flash as 16 bytes; the personal EQ travels as five words and lives in flash as 18 bytes.
#ifndef PROFILE_H_
#define PROFILE_H_

#define PROFILE_WORDS           (4)
#define PROFILE_BYTES           (16)
#define PROFILE_MAGIC           (0xA5u)

/* profile flags */
#define PF_MONO                 (1u << 0)
#define PF_SWAP                 (1u << 1)
#define PF_INV_L                (1u << 2)
#define PF_INV_R                (1u << 3)
#define PF_LIMIT                (1u << 4)
#define PF_AGC                  (1u << 5)
#define PF_COMP                 (1u << 6)

/* custom EQ band types (match the AutoEQ "ParametricEQ.txt" filter names) */
#define BAND_OFF                (0)
#define BAND_PK                 (1)         /* peaking */
#define BAND_LSC                (2)         /* low shelf */
#define BAND_HSC                (3)         /* high shelf */
#define BAND_LP                 (4)
#define BAND_HP                 (5)

#define PROFILE_N_EQ            (6)         /* EQ choices: five presets and the custom bands (DSP_N_EQ) */
#define CUSTOM_BANDS            (10)        /* AutoEQ's usual ten; firmware 3.1 and older kept six */

/* personal EQ: a gain per ear at eight audiometric frequencies (profile.c pers_freq[]) */
#define PERS_BANDS              (8)
#define PERS_WORDS              (5)
#define PERS_BYTES              (18)
#define PERS_MAGIC              (0x5Eu)
#define PERS_GAIN_MAX           (24)        /* 0.5 dB: +-12 dB */
#define PERS_BAL_MAX            (12)        /* 0.5 dB: +-6 dB */

#ifndef __XC__
#include <stdint.h>

typedef struct {
    unsigned ohm;           /* measured DC load the profile belongs to; 0 = default / unknown */
    unsigned trim;          /* 0.5 dB attenuation */
    unsigned eq;            /* preset, DSP_EQ_CUSTOM = custom bands */
    unsigned xfeed;         /* 0 off, 1 bs2b, 2 head model, 3 speakers in a room */
    unsigned loud;          /* loudness compensation on */
    int      balance;       /* 0.5 dB, + = right louder (left attenuated) */
    unsigned flags;         /* PF_* */
    unsigned filter;        /* DAC filter mode */
    unsigned sens;          /* dB SPL per Vrms, 0 = assume from the load */
    unsigned lim_db;        /* peak limit, dB SPL */
    unsigned agc_db;        /* average limit, dB SPL */
    unsigned age;           /* use stamp for the least-recently-used replacement (tile 0) */
} profile_t;

typedef struct {
    uint8_t  type;          /* BAND_* */
    uint8_t  q20;           /* Q x 20 (0.05 - 12.75) */
    uint16_t freq;          /* Hz */
    int16_t  gain_ddb;      /* 0.1 dB */
} custom_band_t;

typedef struct {
    int16_t       preamp_ddb;               /* 0.1 dB, <= 0 */
    uint8_t       count;
    custom_band_t band[CUSTOM_BANDS];
} custom_eq_t;

typedef struct {
    uint8_t  on;
    int8_t   bal;                           /* 0.5 dB, + = right ear louder (the left is turned down) */
    int8_t   gain[2][PERS_BANDS];           /* 0.5 dB, [0] = left ear */
} pers_eq_t;

extern const unsigned short pers_freq[PERS_BANDS];

void profile_default(profile_t *p);
int  profile_valid(const unsigned w[PROFILE_WORDS]);
void profile_pack(const profile_t *p, unsigned w[PROFILE_WORDS]);
void profile_unpack(profile_t *p, const unsigned w[PROFILE_WORDS]);
void profile_to_bytes(const profile_t *p, uint8_t b[PROFILE_BYTES]);
int  profile_from_bytes(profile_t *p, const uint8_t b[PROFILE_BYTES]);   /* 0 if empty / invalid */
void profile_clamp(profile_t *p);
int  profile_ohm_match(unsigned stored, unsigned measured);              /* same headphone? */
void custom_eq_default(custom_eq_t *c);
void pers_default(pers_eq_t *e);
void pers_clamp(pers_eq_t *e);
void pers_pack(const pers_eq_t *e, unsigned w[PERS_WORDS]);
int  pers_unpack(pers_eq_t *e, const unsigned w[PERS_WORDS]);              /* 0 if not a personal EQ */
void pers_to_bytes(const pers_eq_t *e, uint8_t b[PERS_BYTES]);
void pers_from_bytes(pers_eq_t *e, const uint8_t b[PERS_BYTES]);
int  pers_flat(const pers_eq_t *e);                                         /* no gain, no balance */
#endif

#endif
