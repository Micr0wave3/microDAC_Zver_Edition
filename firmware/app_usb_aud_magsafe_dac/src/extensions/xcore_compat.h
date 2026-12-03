// MagSafe hi-fi DAC, firmware 2.5: the few lib_xcore and lib_audio_dsp headers the C code uses.
// On a PC (host tests in firmware/test) a stand-in header provides the same names.
#ifndef XCORE_COMPAT_H_
#define XCORE_COMPAT_H_

#if defined(__xcore__)
#include <xcore/chanend.h>
#include <xcore/channel_streaming.h>
#include <xcore/hwtimer.h>
#include "dsp/adsp.h"
#include "control/adsp_control.h"
#define DSP_ALIGN8      __attribute__((aligned(8)))
#else
#include "host_shim.h"
#endif

#endif
