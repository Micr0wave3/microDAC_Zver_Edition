// MagSafe hi-fi DAC, firmware 3.4: neural noise suppression for the headset mic (ns.c), on its
// own thread on tile 0. C and XC.
//
// RNNoise (rnnoise/, v0.1.1, BSD) cleans the mic during calls: the left EQ core on tile 1 sends
// each high-passed mic sample over a streaming channel and takes back the cleaned sample from
// NS_LAT frames before, which then gets the automatic level as before (the noise gate is left
// out: this replaces it). The samples are swapped in an interrupt, so the EQ core never waits on
// the network; the thread's own loop runs one 480-sample frame (10 ms at 48 kHz) at a time.
//
// The board controller decides when it runs: the setting on, a headset mic in, an app
// recording the mic (lib_xua's input stream), and 44.1 or 48 kHz. It asks for a start, waits
// for ns_ready() and only then has tile 1 route the mic (P_NS_ROUTE); to stop, the route goes
// first. If the frames ever fall behind (the cleaned samples run out), the suppressor gives up
// until the next call (ns_overloaded()) and the mic goes back to the gate.
#ifndef NS_H_
#define NS_H_

#define NS_FRAME                (480)
#define NS_PREFILL              (2 * NS_FRAME)
#define NS_LAT                  (NS_PREFILL + NS_FRAME)     /* frames: 30 ms at 48 kHz */
#define NS_FIFO                 (2048)

#ifdef __XC__
void     ns_task(streaming chanend c);      /* the thread (never returns) */
#else
#include <stdint.h>
#include "xcore_compat.h"
void     ns_task(chanend_t c);
/* the thread's pieces, for the host tests */
uint32_t ns_isr_word(uint32_t in);          /* one sample in, one out (the interrupt) */
int      ns_poll(void);                     /* one frame if there is one; 1 = did one */
#endif

/* board controller */
void     ns_request(int on);                /* start (fresh state, the FIFO primed) or stop */
int      ns_ready(void);                    /* started and taking samples */
int      ns_overloaded(void);               /* fell behind since the last start */
int      ns_call_active(void);              /* an app records the mic (USB input stream on) */
/* T0_NS: enabled | route << 1 | ready << 2 | overloaded << 3 | not in this build << 4
 * | load % of a frame << 8 | speech probability % << 16 | underruns << 24 (saturates) */
#define NS_ST_ABSENT            (1u << 4)   /* built with NS_ENABLE 0: the rest reads 0 */
unsigned ns_status_word(int enabled, int route);

#endif
