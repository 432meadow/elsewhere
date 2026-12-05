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
| 9 | `seed::D8` | in, pull-up | headphone-jack switch contact, other side to ground: low = no plug, high = headphones in |
| 10 | `seed::D9` | out | PAM8302 speaker amplifier SD: high = speaker on. Held low from the first line of `main()` |
| 18, 19 | audio out L, R | — | TDA1308 headphone amplifier; also summed through resistors into the speaker amplifier |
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
| time of day | noon | midnight | noon | `timeLeft = 0.5`, `timeRight = 1.5` (fractions of a day) |

`lo` / `hi` are what the ADC reads at a pot's two ends (0.004 / 0.996 until
measured on the built box).

## Headphones and speaker

One stereo codec output feeds both amplifiers. `daisy/speaker.h` is the end
of the master chain:

- **headphones in** (D8 high): stereo passes untouched, D9 low.
- **headphones out** (D8 low): the speaker voicing, D9 high. Left and right
  are summed to one channel and written to both outputs, so the analog sum
  cannot cancel anything; 12 dB/octave highpass at 280 Hz; a limiter with a
  ceiling.

Constants at the top of `daisy/main.cpp`: `JACK_HIGH_MEANS_PLUG` (the jack
part is not final; flip it if the switch closes on insertion),
`JACK_DEBOUNCE_MS` (60), `SPEAKER_CEILING` (0.5 of full scale; **set this
on the built box**, it depends on the resistor divider and the PAM8302's
gain, and it is what keeps the 0.5 W speaker safe), `SPEAKER_HIGHPASS_HZ`.

A switch fades the output to silence in 12 ms, changes voicing and D9
inside 40 ms of silence, and fades back. The jack is polled in the audio
callback, once a millisecond, so it answers even while the main loop is
busy rendering.

To hear the speaker voicing on a desk: `build/elsewhere --speaker 1 …`
(and `--ceiling 0.3`, `--unplug 5`).

## Flash, memory, updating

- The app is 1.65 MB (1,652,572 bytes as built). `BOOT_SRAM` holds at most 480 KB, so
  `daisy/Makefile` builds `APP_TYPE = BOOT_QSPI`: the app lives in the
  Seed's 8 MB QSPI flash and the Daisy bootloader starts it.
- **Updating through the enclosure's USB-C** (wired to D29/D30, pins 36/37)
  needs the bootloader's **extdfu** build, which listens on that second USB
  port instead of the Seed's own micro-USB. Flash it once through the
  micro-USB before the box is closed: hold BOOT, tap RESET, then
  `make program-boot`. `daisy/Makefile` sets `BOOT_BIN` to libDaisy's
  `core/dsy_bootloader_v6_4-extdfu-2000ms.bin` (the name changes with the
  libDaisy version). After that, `make program-dfu` through
  the USB-C socket within the bootloader's grace period after power-on.
  This is from the documentation; nothing has been flashed here.
- 62 MB of the 64 MB SDRAM is handed to the engine as one block
  (`DSY_SDRAM_BSS`): about 2 MB of delay lines, 21 MB of 16-bit phrase pool,
  39 MB of render arena.
