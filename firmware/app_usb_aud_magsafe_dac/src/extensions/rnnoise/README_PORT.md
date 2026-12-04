# RNNoise in the MagSafe DAC

The headset mic's noise suppression (firmware 3.4, `../ns.c`) is RNNoise by Jean-Marc Valin
(Xiph.Org / Mozilla), release **v0.1.1**, the last version with the classic 87k-weight model
built in (`rnn_data.c`). Licence: BSD 3-clause, in `COPYING` (authors in `AUTHORS`); it must
stay with these files.

Taken unchanged: `rnn.c`, `rnn.h`, `rnn_data.c`, `rnn_data.h`, `pitch.c`, `pitch.h`,
`celt_lpc.c`, `celt_lpc.h`, `_kiss_fft_guts.h`, `arch.h`, `opus_types.h`, `tansig_table.h`.
Left out: `rnn_reader.c` (model files), `compile.sh`, `rnn_train.py`, the training `main()`
(it stays behind `#if TRAINING` in `denoise.c`).

Changed, each marked `MagSafe DAC port` in the source, so the DAC needs no heap:

- `kiss_fft.h`, `kiss_fft.c`: `opus_alloc()` takes from a 12 KB static pool (the one 960-point
  FFT set-up); `opus_free()` does nothing.
- `denoise.c`: the three GRU states sit in `DenoiseState` instead of three `calloc()`s;
  `rnnoise_create()` / `rnnoise_destroy()` are gone (the DAC calls `rnnoise_init()` on a static
  state); the shared `common` tables are `static`.
- `common.h`: `M_PI` if the C library doesn't define it.
- `rnnoise.h`: a note.
- every `.c` file: wrapped in `#if !defined(NS_ENABLE) || NS_ENABLE`, so a build made with
  `-DNS_ENABLE=0` leaves RNNoise out.

The arithmetic is untouched: the host tests (`firmware/test`) run upstream v0.1.1 and this copy
on the same noisy speech and require the same output, bit for bit.
