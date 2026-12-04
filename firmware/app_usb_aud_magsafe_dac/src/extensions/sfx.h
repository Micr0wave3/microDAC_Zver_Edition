// MagSafe hi-fi DAC, firmware 3.4: game sounds (sfx.c), synthesised in the stereo core. C only.
//
// Each sound (board.h SFX_*) is up to four short notes: a sine or a soft square (a sine pushed
// through a saturator, so it has no aliasing to speak of), optionally gliding in pitch, with a
// 2 ms attack and an exponential decay. A new sound replaces the one playing.
#ifndef SFX_H_
#define SFX_H_

#include <stdint.h>

typedef struct {
    float    fs, level;
    int      id, note;
    unsigned n, len;                        /* samples into the note, its length */
    float    ph, inc, dinc, env, dec, att;
    int      wave;
} sfx_t;

void  sfx_init(sfx_t *s, float fs);
void  sfx_set_level(sfx_t *s, float dbfs);
void  sfx_start(sfx_t *s, int id);
float sfx_next(sfx_t *s);                   /* one sample, full scale = 1 (0 when quiet) */
int   sfx_active(const sfx_t *s);

#endif
