# Pinned releases (latest tags on github.com/xmos as of November 2026)
#   lib_audio_dsp 1.5.1 brings lib_xcore_math 2.4.1 with it; lib_xua brings lib_xud, lib_dfu,
#   lib_locks and the rest.
set(APP_DEPENDENT_MODULES "lib_xua(5.5.0)"
                          "lib_i2c(6.4.1)"
                          "lib_i2s(6.0.1)"
                          "lib_audio_dsp(1.5.1)")
