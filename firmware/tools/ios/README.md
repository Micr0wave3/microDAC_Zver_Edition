# DAC Control: the iPhone app

Everything the control page (`firmware/tools/webusb`) does, on an iPhone: live status, sound
settings, the ten-band custom EQ with AutoEQ import, the hearing test and personal EQ, the
self-measurement with its plots, display, mic and generator settings, and housekeeping; with
firmware 3.4 also tape, tube and vinyl character, the convolution engine's four impulse-response
slots (headphone correction designed on the phone from AutoEQ files, or rooms from WAV files), noise
suppression, conversation awareness and sidetone for calls, and the games.

iPhone apps can't send USB vendor requests, which is what the control page uses. So firmware 3.3
gives the DAC a standard USB MIDI port (no driver on any system), and the app sends the same
console requests through it as SysEx messages (`app_usb_aud_magsafe_dac/src/extensions/midi_sysex.h`).
Music keeps playing from any app while this one is open; the MIDI port sits beside the audio.

**Needs:** the DAC on firmware 3.3 or later (3.4 for Effects, Calls and Games, 3.5 for DSD to PCM), and an iPhone on iOS 16
or later.

## Get the app without a Mac

GitHub builds the app on one of its Macs, and you install it from Windows with Sideloadly and your
own (free) Apple ID.

### 1. Build it on GitHub (once, then after any change)

1. Make a GitHub account if you don't have one, then a new repository (**+** → *New repository*).
   Public is simplest: GitHub's Macs are free for public repositories. A private one works too, but
   Mac minutes count ten-fold against its free monthly allowance (a build takes about 5–10 minutes).
2. Upload this folder's contents so that `project.yml` sits at the top of the repository: on the
   new repository's page, *uploading an existing file*, then drag everything in this folder into
   the browser window, **including the `.github` folder** (Windows shows it like any other folder),
   and *Commit changes*.
   If you would rather keep the whole project in one repository, that works too: the same workflow
   is at the project's top level in `.github/workflows/build-ios.yml` and finds this folder itself.
3. Open the **Actions** tab. The *Build the iPhone app* run starts by itself (or click *Run
   workflow*). It first checks the app's SysEx code against the firmware's own, then builds.
4. When it shows a green tick, open the run and download **DacControl-ipa** under *Artifacts*.
   Unzip it: inside is `DacControl.ipa`.

If the run goes red, open the failed step, copy the lines that say `error:` (the full log is in the
*build-log* artifact) and send them to me.

### 2. Install it with Sideloadly (Windows)

1. Install iTunes and iCloud **from Apple's website**, not the Microsoft Store versions (Sideloadly
   needs the web versions; uninstall the Store ones first if you have them).
2. Install Sideloadly from [sideloadly.io](https://sideloadly.io).
3. Plug the iPhone into the PC with a cable, unlock it, and tap *Trust* if it asks.
4. In Sideloadly: drag `DacControl.ipa` in, type your Apple ID, click *Start*, and give your password
   (and the two-factor code) when asked. Sideloadly signs the app with a free developer certificate
   tied to your Apple ID. If it complains about the bundle ID, tick *Advanced options* → change the
   bundle ID to something of your own, such as `you.dac.control`.
5. On the iPhone:
   - **Developer Mode** (iOS 16 and later): *Settings → Privacy & Security → Developer Mode* → on;
     the iPhone restarts and asks once more.
   - **Trust your certificate**: *Settings → General → VPN & Device Management* → your Apple ID
     under *Developer App* → *Trust*.
6. Open *DAC Control* with the DAC plugged in.

With a free Apple ID the app stops opening after **7 days**; drag the same `.ipa` into Sideloadly
again to renew it (its *auto-refresh* can do this when the iPhone and PC share a Wi-Fi network).
A free Apple ID can keep three such apps at a time. A paid developer account ($99 a year) makes it
last a year.

**AltStore** works the same way (it also needs the web versions of iTunes and iCloud, plus AltServer
on the PC) and can renew the app over Wi-Fi.

## Using it

Plug the DAC in and open the app: it looks for the DAC on every MIDI device, and the dot at the top
right turns green when it's talking to it. Pull down on *Overview* to look again.

- **Overview**: rate, bit depth, level, volume, crossfeed, EQ, status, and the DSP, listening and
  headset details.
- **Sound**: crossfeed (including the speakers simulation), loudness, mono, balance, compressor, DAC
  filter, upsampling, DSD to PCM (firmware 3.5), trim, swap and polarity, limits, sensitivity, power
  behaviour.
- **EQ**: pick a preset or the custom bands; edit the ten bands (tap one); paste or choose an AutoEQ
  `ParametricEQ.txt`; send. Changes stay in the app until you send them.
- **Hearing**: the beep test, per ear, and the personal EQ worked out from it (strength and balance),
  sent with one tap. Your thresholds stay on the phone.
- **More → Effects** (firmware 3.4): tape, tube or vinyl with drive, noise and wow; the four IR slots
  (use one, delete one, the engine's state and load). *Headphone correction* takes an AutoEQ
  `ParametricEQ.txt`, `GraphicEQ.txt` or results CSV from Files, designs the filter on the phone
  (minimum or linear phase, the same taps the control page and `magsafe_ctl.py` make) and uploads
  it; *Room or IR* takes a WAV (1, 2 or 4 channels). An upload takes a few seconds over MIDI.
- **More → Calls** (firmware 3.4): noise suppression on or off (and whether it's running), awareness
  (off, duck, duck and talk-through) with its depth and talk-through level, and the sidetone level.
- **More → Games** (firmware 3.4): start snake, tetris, pong or rhythm on the display, best scores,
  the sound level and the beat the DAC hears; then play with the DAC's own keys.
- **More → Measure**: the loopback-plug self-measurement, with frequency response and THD+N plots.
- **More → Display, Mic, Device**: display mode and overlays; mic, remote keys and call clean-up;
  test generator, housekeeping, firmware details and raw telemetry.

Settings the DAC doesn't report back (the DC high-pass, bit-exact mode, the amplifier timeout, pause
when unplugged, auto gain, generator level) show what this app last sent.

## For developers

- `MagSafeDAC/Core`: plain Swift (no Apple frameworks): the SysEx codec and Universal MIDI Packet
  conversion, the console's numbers and telemetry decoding, EQ maths, the hearing test, measurement
  decoding, and (`IrDesign.swift`) the AutoEQ parsing and FIR design for the convolution engine.
- `MagSafeDAC/MidiLink.swift`: CoreMIDI (event lists, MIDI 1.0 protocol; SysEx as UMP SysEx7).
- `MagSafeDAC/DacModel.swift`: requests (one at a time, matched by sequence number, retried while the
  DAC's queue is full), polling twice a second, and the EQ, hearing-test and measurement flows.
- `MagSafeDAC/Views`: SwiftUI, iOS 16.
- `project.yml`: the XcodeGen spec; on a Mac, `brew install xcodegen && xcodegen generate`, then open
  `DacControl.xcodeproj`.
- `test_core.sh`: builds `Tests/fw_sim` from the firmware's own `midi_sysex.c`, `devcon.c` and
  `profile.c` and runs the core tests against it (61 checks; macOS or Linux with a Swift toolchain),
  among them the IR designer against reference taps from the Python one.
  `Tests/firmware` holds copies of those sources for when this folder is a repository on its own.
