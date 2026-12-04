# lib_xua patches (firmware 3.2, 3.3)

## The audio hub (firmware 3.2)

`lib_xua_5.5.0/src/core/audiohub/xua_audiohub.xc` is lib_xua 5.5.0's audio hub with the hooks the
board's upsampler needs. `lib_xua_5.5.0_upsampling.patch` is the same change as a diff against the
released file. Every changed line is marked `MSDAC`.

What changes:

- The I²S side runs at the stream rate times a ratio of 1, 2, 4 or 8 that the board picks before
  every clock set-up (`UserUpsRatio()` in `src/extensions/dsp_ups.c`). The hub keeps the stream
  rate and the I²S rate apart: `UserBufferManagementInit()` and the DFU check get the stream rate,
  the clock dividers and `AudioHwConfig()` the I²S rate.
- The sample transfer to and from USB (and `UserBufferManagement()`) happens once every `ratio`
  I²S frames, as lib_xua already does for its fixed ×3 voice converter (`AUD_TO_USB_RATIO`, which
  must stay 1 here).
- After every I²S frame the hub calls `UserUpsFrame()`, which hands it the next interpolated
  frame and averages the ADC's samples back down to the stream rate.
- Between two transfers the board can ask for a restart (`UserUpsRestart()`); the hub then leaves
  its loop with a command of its own (`XUA_AUDCTL_UPS_RESTART`) that is not a decouple command, so
  no handshake goes back to decouple, and sets the clocks up again with the new ratio.

With the ratio at 1 (upsampling off, the default) the hub does what the released file does.

## The MIDI task (firmware 3.3)

`lib_xua_5.5.0/src/midi/usb_midi.xc` replaces lib_xua's `usb_midi()`, which drives a 31250-baud
MIDI UART, with a call to the board's MIDI thread (`src/extensions/board_midi.xc`): the board has
no MIDI jacks, and its USB MIDI port carries the control console as SysEx instead
(`src/extensions/midi_sysex.h`). The channel handshake with lib_xua's endpoint buffer is
unchanged. lib_xua's `main()` still declares the MIDI ports and clock block; the board file gives
it two ports with no pins on the QF60 package (X0D12, X0D13), and the thread never touches them.
`lib_xua_5.5.0_midi.patch` is the same change as a diff.

## Applying them

`firmware/app_usb_aud_magsafe_dac/CMakeLists.txt` copies both files over the fetched lib_xua at
configure time, and stops with an error if the fetched lib_xua is not 5.5.0. To move to a newer
lib_xua, apply the diffs by hand and update the version check.

Both files stay under the XMOS Public Licence (see their headers).
