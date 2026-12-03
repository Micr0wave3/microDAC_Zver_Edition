# TPS25751 configuration (U14, rev 2.4)

U14 is TI's TPS25751S USB-C PD controller on the phone port (J1). It has no flash of its own:
at every power-up the XMOS loads a configuration image ("patch bundle") into it over I²C
(`board_ctrl.xc`, 4CC tasks `PBMs` → burst write → `PBMc`). That image is made once with TI's
free web tool for the TPS25751 (*TPS25751 Application Customization Tool* on ti.com / dev.ti.com).

Without an image the board still works as before: U14 boots in **AlwaysEnableSink**
(set in hardware by the ADCIN1 divider R32/R33), the phone powers the board through Q1/Q2,
and audio plays. Only charge-through needs the image. The status LED flashes red three times
at power-up while no image is compiled in.

## What the image has to do

| Setting | Value | Why |
|---|---|---|
| Port type | Dual-role power (DRP), sink at attach | Without a charger the board is an ordinary bus-powered USB device. |
| Data role | UFP (USB device) | The phone must stay USB host. The firmware asks for a DR_Swap to UFP (`SWUF`) if the port ever comes up as DFP. |
| Power role swap | Initiate and accept PR_Swap | With a charger on J4 the firmware asks U14 to become source (`SWSr`), and back to sink (`SWSk`) when the charger goes. |
| Source capability (PDO 1) | 5 V, 1.5 A (use 3 A only with a charger that gives 3.5 A or more) | J4 is a plain 5 V port (5.1 kΩ Rd, no PD), so only 5 V is available. The board itself takes about 0.2–0.3 A from the same charger through D2. |
| Sink capability | 5 V, 0.9 A | An iPhone sources up to 4.5 W. |
| GPIO1 | Input, *barrel jack* / unconstrained-power event, active high | R35/R36 put 3.0 V on it when a charger is on J4. The firmware also reads it (GPIO Status, 0x72) to decide when to swap. |
| Other GPIOs, I²C controller port | Unused (tied to GND on the board) | Nothing on I2Cc. |
| I²C target address | 0x22 | Fixed by ADCIN1 = 2 / ADCIN2 = 0 (R32 82k / R33 10k, ADCIN2 at GND). |
| Dead-battery behaviour | AlwaysEnableSink | Fixed by the same ADCIN1 code; the image should not change it. |

Export the image as the **binary for I²C host loading (patch bundle)**, not the full-flash
image for an external EEPROM. Then:

```sh
cd firmware
python3 tools/bin2h.py path/to/tps25751_patch_bundle.bin   # writes src/extensions/tps25751_patch.h
```

and rebuild the firmware. After a successful load U14's MODE register reads `APP `.

## Limits worth knowing

- **Unplugging the charger while it is charging the phone resets the board.** The board then
  runs from the charger only, so when the charger goes the phone port briefly loses VBUS; the
  phone reconnects the DAC within a second or two. There is no fast role swap.
- **Role swaps depend on the phone.** USB PD lets a phone refuse a PR_Swap or DR_Swap. iPhones
  with USB-C and most recent Android phones accept a PR_Swap from an accessory with external
  power; if a phone refuses, the board simply keeps running from the phone and does not charge it.
- The charger must be a plain 5 V USB-C or USB-A-to-C charger. A PD charger also works but only
  its 5 V default is used.
- Register bit positions used by the firmware (Status 0x1A bit 0 plug, bit 6 data role;
  PD Status 0x40 bit 6 power role; GPIO Status 0x72 bit 1) follow TI's host-interface technical
  reference for the TPS25750/TPS25751. Check them against the current TRM revision before the
  first build.
