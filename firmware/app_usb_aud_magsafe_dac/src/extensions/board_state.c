// MagSafe hi-fi DAC firmware 2.5: state shared between threads on the same tile, and the lock that
// keeps CS43131 register sequences from the audio thread (rate changes) and the DAC controller
// task (plug, load, trim, DoP, idle) from interleaving on the one I2C client.
//
// Kept in C on purpose: XC refuses globals that two parallel tasks touch; word reads and writes
// are atomic on xcore, and every multi-register DAC sequence runs under dac_lock().
#include "swlock.h"                  /* lib_locks, which lib_xua already depends on */
#include "board_state.h"

static volatile unsigned s_val[BS_N_KEYS];
static swlock_t s_dac_lock = SWLOCK_INITIAL_VALUE;

unsigned bs_get(unsigned key)
{
    return (key < BS_N_KEYS) ? s_val[key] : 0;
}

void bs_set(unsigned key, unsigned v)
{
    if (key < BS_N_KEYS)
        s_val[key] = v;
}

void bs_add(unsigned key, unsigned v)
{
    if (key < BS_N_KEYS)
        s_val[key] = s_val[key] + v;
}

/* Kept for the call in AudioHwInit(); the software lock needs no set-up */
void dac_lock_init(void)
{
}

void dac_lock(void)
{
    swlock_acquire(&s_dac_lock);
}

void dac_unlock(void)
{
    swlock_release(&s_dac_lock);
}
