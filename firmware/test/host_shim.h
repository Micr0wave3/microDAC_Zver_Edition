// Host (PC) stand-ins for the lib_xcore and lib_audio_dsp pieces the firmware's C files use, so
// the DSP, DAC policy, settings store, buttons and console code can be tested with gcc.
// Channels are pthread queues; the lib_audio_dsp functions that are xcore assembly are modelled
// in C after the library's Python reference (python/audio_dsp/dsp). Test builds only.
#ifndef HOST_SHIM_H_
#define HOST_SHIM_H_

#include <stdint.h>
#include "dsp/adsp.h"
#include "control/adsp_control.h"

#define DSP_ALIGN8      __attribute__((aligned(8)))

typedef unsigned chanend_t;
typedef unsigned hwtimer_t;

void     s_chan_out_word(chanend_t c, uint32_t w);
uint32_t s_chan_in_word(chanend_t c);
uint32_t get_reference_time(void);
hwtimer_t hwtimer_alloc(void);
uint32_t hwtimer_get_time(hwtimer_t t);
uint32_t hwtimer_wait_until(hwtimer_t t, uint32_t until);

/* test helpers */
void     shim_chan_pair(chanend_t *a, chanend_t *b);   /* a streaming channel: two ends */

#endif
