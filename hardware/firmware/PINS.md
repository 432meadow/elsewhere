# elsewhere firmware: pin map

Daisy Seed, physical pin numbers as in the datasheet (v1.0.5) and in
`../PARTS.md`. The two files agree; if they ever differ, PARTS.md is what
was soldered and `daisy/main.cpp` is what must change.

| Seed pin | libDaisy name | Direction | What |
|---|---|---|---|
| 22 | `seed::A0` (ADC 0) | analog in, 0–3.3 V | volume pot (its switch cuts the 5 V line, so the firmware never sees "off") |
| 23 | `seed::A1` (ADC 1) | analog in | density pot |
| 24 | `seed::A2` (ADC 2) | analog in | latitude pot |
| 25 | `seed::A3` (ADC 3) | analog in | longitude pot |
| 26 | `seed::A4` (ADC 4) | analog in | season pot |
| 27 | `seed::A5` (ADC 5) | analog in | time-of-day pot |
| 8 | `seed::D7` | in, pull-up | dub button, latching, other leg to ground: low = dub on |
| 9 | `seed::D8` | in, **no pull** | jack sense, through 100 kΩ from the jack's ring switch, 1 MΩ to 3V3, 100 nF to ground: about 0.3 V (low) = no plug, 3.3 V (high) = headphones in |
| 10 | `seed::D9` | — | not connected, not configured (the amplifier's SD stays on its own pull-up) |
| 18, 19 | audio out L, R | — | TDA1308 headphone amplifier, then the jack; the speaker amplifier is fed from the jack's tip switch (left channel) |
| 21 | 3V3A | — | top lug of all six pots |
| 20, 40 | AGND, DGND | — | tied together |
| 36, 37 | D29, D30 (USB D−, D+) | — | the enclosure's USB-C socket, for updates |

All six ADC channels are read by libDaisy's DMA scan in that order (channel
index = knob index in `daisy/knobs.h`).

## The knobs

Six ordinary 10 kΩ pots with end stops. Each is calibrated to its travel,
smoothed (40 ms), and given a dead band of 0.35 % of travel so ADC noise
cannot flip a scene; `make check` holds every knob on a grid-cell boundary
in noise for a simulated minute and counts zero scene changes.

What the ends mean are named constants in `KnobConfig` (`daisy/knobs.h`):

| knob | fully left | centre | fully right | constants |
|---|---|---|---|---|
| volume | silent | | full | `volumeCurve = 2` (volume = travel²) |
| density | 0 | | 1 | |
| latitude | 90° S | equator | 90° N | `latLeft`, `latRight`; `latPole`: the last 2 % of travel at each end is the pole |
| longitude | 180° W | Greenwich | 180° E | `lonLeft`, `lonRight` |
| season | 1 January | early July | 31 December | `seasonLeft`, `seasonRight` (fractions of the year) |
| time of day | midnight | noon | midnight | `timeLeft = 0.0`, `timeRight = 1.0` (fractions of a day) |

`lo` / `hi` (0.02 / 0.98): the last 2 % of travel at each end counts as the
end. A pot keeps some resistance at its stops, and midnight, 31 December,
silence and density 0 have to be reachable on any pot (`make check` tries
pots that stop 1.5 % short).

## Headphones and speaker

The jack is a Same Sky SJ1-3515. Its tip switch feeds the speaker amplifier
through the 10 kΩ / shunt divider, so the speaker hears the **left channel**
and is cut off, in analog, whenever a plug is in. Its ring switch is the
sense line on D8 (wiring in `../PARTS.md`).

**Default build (`SPEAKER_SENSE 1`).** `daisy/speaker.h` ends the master chain:

- **no plug** (D8 low): the speaker voicing. Left and right are summed to
  one signal and written to both outputs, so the left channel the speaker
  gets is the whole mix; 12 dB/octave highpass at 280 Hz; a limiter.
- **headphones in** (D8 high): the normal stereo mix, untouched.
- a change fades to silence in 12 ms, switches inside 40 ms of silence, and
  fades back. D8 is read once a millisecond in the audio callback. "Plug"
  needs 60 ms of unbroken high. "No plug" needs 60 ms of low in all, not
  unbroken: while the stereo mix is still playing, bass on the ring can
  lift the line over the threshold for part of each cycle.

D8 is configured with **no internal pull-up or pull-down**: the pin's own
~40 kΩ would swamp the 1 MΩ that makes its high level.

**The fallback is the stereo mix.** It plays from power-on until D8 has
read low for the whole debounce time, and it is what a sense line that
floats or sticks high gives. In that state the speaker still plays, the
left channel only and without the highpass.

**What protects the cone.** Power: the hardware shunt, sized so digital
full scale is about 0.25 W; the firmware cannot exceed full scale. Bass:
only the firmware's 280 Hz highpass, and only while the speaker voicing is
the one playing. With the stereo fallback, or a `SPEAKER_SENSE=0` build,
the dub's 38–62 Hz sub pulse reaches the speaker at up to the shunt's
ceiling.

Constants at the top of `daisy/main.cpp`: `JACK_HIGH_MEANS_PLUG` (true),
`JACK_DEBOUNCE_MS` (60), `SPEAKER_CEILING` (0.9 of full scale: the shunt
sets the power, this only shapes the sound), `SPEAKER_HIGHPASS_HZ` (280),
`DRIVE_AMP_SD_ON_D9` (false).

`make clean && make SPEAKER_SENSE=0` builds without any of it: D8 is not
configured and the output is always stereo. Both builds compile. The
voicing on a desk: `build/elsewhere --speaker 1 --ceiling 0.9 …` (and
`--unplug 5`).

## Flash, memory, updating

- The app is 1.66 MB (1,657,228 bytes as built). `BOOT_SRAM` holds at most 480 KB, so
  `daisy/Makefile` builds `APP_TYPE = BOOT_QSPI`: the app lives in the
  Seed's 8 MB QSPI flash and the Daisy bootloader starts it.
- **Updating through the enclosure's USB-C** (wired to D29/D30, pins 36/37)
  needs the bootloader's **extdfu** build, which listens on that second USB
  port instead of the Seed's own micro-USB. Flash it once through the
  micro-USB before the box is closed: hold BOOT, tap RESET, then
  `make program-boot`. `daisy/Makefile` sets `BOOT_BIN` to libDaisy's
  `core/dsy_bootloader_v6_4-extdfu-2000ms.bin` (the name changes with the
  libDaisy version). This is from the documentation; nothing has been
  flashed here.
- **Updating a closed box**, either way:
  1. Plug the USB-C cable in, run `make update`, *then* switch the box on.
     `make update` waits for the box to appear (the bootloader listens for
     2 s after power-on); `make program-dfu` is the same without the wait.
  2. Or: **dub button pushed IN, density knob fully LEFT, then switch on.**
     The box goes into its bootloader and stays there, silent, until it is
     sent something (`make update`). To leave without updating: switch
     off, turn density up or release the dub button, switch on. The gesture
     is read once, in the first 80 ms after power-on (`wantsBootloader()`
     in `daisy/main.cpp`; "fully left" is under 3 % of the ADC's range).
- **A crash or a hang restarts the box.** Any processor fault stops the
  sound and resets (libDaisy's own handlers would halt with the last
  millisecond of audio repeating for ever). The hardware watchdog (32.8 s)
  is fed from the audio callback, and only while the main loop has come
  round within `MAIN_LOOP_LIMIT_S` (60 s): a dead callback restarts the
  box within 33 s, a hung main loop within 93 s. After any restart the
  bootloader's 2 s pass, then the sound returns.
- **The processor runs at 480 MHz** (`hw.Init(true)`).
- **Load.** The Seed's own LED is steady while all is well and blinks for
  two seconds after any audio block that took over 90 % of its
  millisecond. `make clean && make LOG=1` builds a bench version that also
  prints, every 2 s on the Seed's micro-USB serial port: callback load now
  and worst, overloads, the main loop's longest pass in ms (the longest
  render), voices, phrases, dropped, half-rate renders, audio resets.
- 62 MB of the 64 MB SDRAM is handed to the engine as one block
  (`DSY_SDRAM_BSS`): about 2 MB of delay lines, 21 MB of 16-bit phrase pool,
  39 MB of render arena.
