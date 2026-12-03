// Placeholder: no TPS25751 configuration compiled in.
// Export the patch bundle from TI's TPS25751 web tool (settings in firmware/docs/tps25751_config.md)
// and run   python3 tools/bin2h.py <file>.bin   to replace this file.
// Without it the board works from the phone as before (U14 boots in AlwaysEnableSink, the
// sink path powers the board) but cannot pass a charger on J4 through to the phone; the LED
// flashes red three times at power-up as a reminder.
#ifndef TPS25751_PATCH_H_
#define TPS25751_PATCH_H_

#define TPS25751_PATCH_SIZE (0)
static const unsigned char tps25751_patch[1] = { 0 };

#endif
