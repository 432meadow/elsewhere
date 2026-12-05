# elsewhere: how the engine works, and how it goes into a Daisy Seed

Written from a full read of `index.html` (9,337 lines, 925 KB) on 2026-12-05.
Line numbers are from that revision. The port described at the end lives in
`hardware/firmware/`; its numbers are from runs on an Apple M2, and anything
about the STM32H750 itself is an estimate, marked as one.

## 1. The one fact that decides everything

Nothing is sampled, and **the species are not data**. Each of the 486 voices
is a `def(id, {name, g, act, gap, dist, n, rev, echo, omni, sky, gen(e)})`
whose `gen()` is free-form JavaScript: it calls a dozen small DSP helpers and
returns one finished phrase as a `Float32Array`. A wood thrush is forty lines
of code, not forty numbers. Web Audio never synthesises a voice; it only
*plays* rendered phrases through a filter, a pan and some sends. The rendering
happens off the audio thread, in Web Workers built from a slice of the page's
own source.

So the engine is two machines:

- **a phrase renderer** (offline, any speed, heap-hungry, run on demand), and
- **a small real-time mixer** (≤ 30 voices, 11 noise taps, 2 reverbs, 3 delays, 1 compressor).

The mixer is easy on a microcontroller. The renderer is 5,500 lines of
hand-written JavaScript that changes every week, which is why the firmware
does not re-type it: a transpiler turns the page's own code into C++.

## 2. Where things are in `index.html`

| Lines | What | Lines |
|---|---|---|
| 1–310 | HTML, CSS | 310 |
| 311–323 | map data (coast, states, Köppen grid, biome polygons, as packed strings) | 13 (but most of the file's bytes) |
| 324–1085 | decoding, geometry, biomes, elevation, sun, rng, tide, `makeSite`, eclipses, time control | ~760 |
| 1086–1171 | `dsp`: the phrase primitives | 86 |
| 1172–6663 | species and cast tables (the lost voices are 5119–6663) | ~5,490 |
| 6664–8338 | the engine: `play`, beds, water, geothermal, dub (7120–7349), weather, cast building, the modes, countersinging, chorus clocks, the scheduler `tick` (8154–8300) | ~1,675 |
| 8339–9336 | globe, UI, `begin` | ~1,000 |

**Engine vs. globe/UI:** of the 9,026 lines of script, about 8,000 are the
sound (species 5,490, engine 1,675, site/sun/weather model 760, dsp 86) and
about 1,000 are the globe and interface. The firmware needs none of the last
thousand, and none of the map data (see §9).

## 3. The audio graph (Web Audio)

```
per voice:  BufferSource (rate 2^((detune ± 4 cents)/1200))
              → lowpass  fc = sky ? 14000 − 6000·dist : 11000 · 2^(−3.1·dist),  × (1 − 0.45·fog), ≥ 300 Hz, Q 0.4 dB
              → gain     stemFader · (1 − 0.82·dist)^1.5
              → StereoPanner   pan · (1 − 0.45·dist)   (0 if omni)
              ├→ stem dry 0.85 ───────────────────────────────→ sum
              ├→ wet send (sky ? 0.03 : rev + 0.55·dist) → wetGain 0.36 (= space 0.4 × 0.9) → Convolver → sum
              └→ echo send 0.5 (species with echo:1) → Delay 1.1 s (rocky) / 1.5 s, feedback 0.3 through LP 2100 Hz, out 0.35 → sum

bed:        looping stereo noise → 11 parallel filter taps → "ears" panned ±60° → sum ; the vegetation tap also → wet 0.15

sum → DynamicsCompressor (−18 dB, 2.5:1, knee 30 dB, attack 12 ms, release 250 ms, automatic makeup) → master 0.9 → out
```

- Six stems (`bird`, `bug`, `frog`, `fauna`, `air`, `people`), each a fader at 0.7.
  The device has no mixer, so all six stay at 0.7.
- **Convolver 1, the room.** `makeIR(family)` writes decaying low-passed stereo
  noise, one of five per biome family:

  | family | t60 | lowpass | early level | used by |
  |---|---|---|---|---|
  | forest | 1.4 s | 3400 Hz | 0.55 | forests, rainforest |
  | open | 1.9 s | 4200 Hz | 0.30 | grass, desert, tundra |
  | canyon | 2.2 s | 3000 Hz | 0.50 | rocky sites |
  | beach | 0.7 s | 3800 Hz | 0.20 | coasts, sea |
  | snow | 0.6 s | 2200 Hz | 0.25 | ice |

  Length is min(3 s, 1.4 × t60). `ConvolverNode.normalize` is left on, which
  scales the response to a fixed loudness; that scaling is part of the sound
  and the port reproduces it (§10).
- **Convolver 2, the dub's spring** (`springIR`, 1.6 s): a train of dispersed,
  chirping reflections.
- **Waveshaper:** only in the dub, `tanh(1.7x)/1.7` inside the echo loop.
- **Panners:** one StereoPanner per voice, two for the bed's ears, two for the dub's delays.

### The bed

One looping noise buffer, eleven taps, gains steered every tick:

| tap | filter | driven by |
|---|---|---|
| low | LP 130 | always, + gust |
| moan | BP 240, Q 1.2 | gust² |
| vegetation | BP per biome (`BED_VEG`: centre, Q, amount), centre rises with gust | gust^1.6; also feeds the reverb |
| hiss | HP 5200 | gust², full in grassland, 0.3 elsewhere |
| stream ×3 | BP 700 / 1900 / 3600 | site has a stream |
| rumble | LP 190 | surf / swell / lake surf, slow swell, × tide |
| fumarole ×2 | BP 2400, LP 220 | geothermal fields, breathing |
| rain | BP 3800 | rain, snow |

`steerBed` runs a random walk (`gust`) towards the weather's wind. Above the
bed are **events**, each a rendered buffer like any voice: `wave`, `swell`,
`lakewave`, `lap`, `bubble`, `plop`, rain `drip`s, `thunder`, and at the 22
geothermal fields `geyser` (on each geyser's own period), `mud`, `boil`.

## 4. The phrase primitives (`dsp`, lines 1086–1171)

| primitive | what it does | parameters |
|---|---|---|
| `tone(dur, pts, o)` | a whistle following a breakpoint pitch contour | `pts` [[t, Hz]…]; `harm` harmonic amplitudes (default 1, 0.12); `vib` [rate Hz, depth cents]; `noise` mix + `nfc`, `nq`; `atk`, `rel`, `decay` |
| `rasp(dur, fc, q, o)` | band-passed noise under a sine window | `am` rate, `amd` depth exponent, `win` window exponent |
| `pulses(count, rate, mk, o)` | a train of pulses made by `mk(k)` | `accel` (>1 slows, <1 speeds), `jit` timing jitter |
| `lpA`, `hpA` | one-pole filters, in place | cutoff |
| `bpA` | biquad bandpass | centre, Q |
| `noiseA(n)` | white noise | length |
| `normA`, `scaleA` | normalise to a peak, scale | |
| `addTo(dst, src, at)` | mix one buffer into another at an offset | |
| `env3(x, atk, rel, decay)` | linear attack and release, optional linear decay | |
| `gapN(d)`, `cat(...)` | silence, concatenation | |
| `A({doy, tMin, tMax, sunMax, dawn, day, dusk, night})` | not sound: a species' activity curve | |

Everything else is plain arithmetic inside each `gen()`: loops, closures,
arrays of arrays, the seeded `rnd()`/`ru()`/`ri()`/`pick()`, and 18 shared
helpers (`chorus`, `howl`, `bark`, flock builders and the like).

## 5. A species entry

```js
def("woodthrush", {
  name: "Wood Thrush", g: "bird",          // stem: bird 287, beast 82, bug 48, frog 33, air 23, human 13
  act: A({ doy: [125, 215], dawn: 1, dusk: 0.9, day: 0.15 }),   // or a free function of env
  gap: [4, 9],        // seconds between phrases
  dist: [0.2, 0.7],   // 0 at the ear, 1 at the horizon
  n: [1, 2],          // how many individuals a site gets
  rev: 0.3,           // extra reverb send
  echo: 1, omni: 1, sky: 1,   // optional: discrete echo, no pan, overhead (no room)
  gen(e) { ...returns a Float32Array... }
});
```

`gen` may read the environment `e` (hour, sun elevation, temperature °F,
day of year, dawn/day/dusk/night weights, gust), the site, the weather, the
moon, and may keep state on `this` (`_gap` overrides the gap for the next
phrase, so a bird can switch between song types). 486 are defined; 134 of
them are the lost voices, which no ordinary cast contains.

**Casts** are plain lists of ids: `CASTS[biome]` for the 14 hand-drawn US
biomes, `WBASE[biome]` + `WREALM[realm].all` + `WREALM[realm][biome]` for the
rest of the world, `ANTARCTIC`, `MIGRANTS[realm]` (night flight calls, 18–72°
latitude), `MONTANE[realm]` (above 1,400 m), `ISLAND`, `NEARCTIC_EXTRA`. That
is 135 lists. Canada, Alaska and Mexico borrow US casts through a nine-row map.

## 6. From a point on the globe to a cast

`makeSite(lon, lat)` answers, for a point: US state or not; **biome** (inside
the US from hand-drawn polygons; elsewhere from the **Köppen grid** plus
latitude); **realm** (nearctic, neotropic, west/east palearctic, indo, afro,
austral, nz, madagascar, antarctic, sea) from hand-drawn regions; elevation
from hand-drawn **highlands**; distance and type of the nearest coast
(Pacific, Atlantic, Gulf, lake, other); and, seeded by the coordinates alone,
whether it has a stream, a lake, a marsh, surf, swell, a farm, a town, rock.
Points off the land snap to the nearest shore within 4°, else become open sea.

`buildCast` then filters the lists by what the site has: frogs need water;
loons a lake; kingfishers a stream; the train, the church bell, the temple
bell a town; the muezzin a town inside the call-to-prayer lands; rooster, dog
and cattle a farm; cowbells a farm above 700 m; canyon wren and rockfall
rock; and so on (16 rules). Each surviving species gets `n` agents with a
distance and a pan.

## 7. The scheduler

`tick()` runs every 180 ms and schedules 0.7 s ahead.

1. **`envNow()`**: sun elevation from latitude, day of year and solar hour;
   temperature from |latitude|, distance to the coast (continentality),
   biome (diurnal swing and offset), season (flipped south of the equator)
   and elevation (6.5 °C per km); and four overlapping weights:
   `dawn = gauss(el, 0, 7)` while rising, `dusk = gauss(el, −1, 6)` while
   setting, `day = smooth((el−4)/8)`, `night = smooth((−el−8)/6)`.
2. **Weather**: once per site and day, a seeded plan: rain or not (chance by
   biome and season in the US, by Köppen class elsewhere), when, how long,
   how hard, thunder or not, fog or not, how windy. `stepWeather` eases
   rain, snow (rain below 33 °F), drip, wind and fog towards the plan.
3. **Tide** on sea coasts: two cosines (moon and sun), semidiurnal or
   diurnal by coast, phase seeded per site. It moves the surf's level and
   distance and feeds the waders.
4. **Each agent** whose time has come: `act = species.act(env)`, then the
   modifiers: frogs' chorus on/off clock; rain silences birds; snow thins
   everything but the winter-hardy; midwinter owls and wolves; foghorn only
   in fog; waders follow the ebb; a full moon lifts night singers; monsoon
   lifts birds before the rains and frogs in them. Then the **density gate**:
   `act × (0.35 + 0.85·density)`, and any agent whose rank within its own
   stem exceeds `density + 0.15` is skipped altogether, so turning density
   down thins every kind alike. If `rnd < act` the phrase is rendered and
   played; either way the next time is drawn from `gap`.
5. **Chorus clocks** (`phaseIn`): katydids alternate, coneheads and tree
   crickets lock in step. **Countersinging** (`answer`): 10 families of
   species (thrush, wren, sparrow, cardinal, parid, owl, loon, corvid, canid, troop) answer a neighbour (a real second agent across the field, or one
   conjured farther off) with a detuned or fresh phrase, in bouts of up to five.

Peak simultaneous voices, measured in the port over 4-minute runs at density
1: **29** (Tokyo, July dusk, cicadas), 22 (Vermont dawn chorus), 15 (England,
May dawn), 12 (Amazon dawn), 10 (Kruger dawn). A 220 s run jumping between
nine places with density 1 and the dub going in and out reached 28. The
firmware allows 64.

## 8. The dub, the people, the lost voices

**Dub mode** sends part of each stem (`eat`: how much of birds, bugs, frogs,
fauna, air, people) into a tape-echo network, on a tempo of 66–77 bpm seeded
by the place and day:

```
stems × eat → throw gate (an eight-step pattern of eighth notes, some steps accents;
              now and then a whole bar is thrown)
  → LP (state's cutoff, walked by "a hand on the filter" once a bar) → LP 1.4× → HP 290
  → tanh(1.7x)/1.7 → delay A (beat × 0.75/0.5/1) and delay B (beat × 1.5/1/0.75),
                      each with wow (0.29 / 0.21 Hz, 3.5 / 5 ms) and flutter (6.8 / 7.6 Hz)
  → feedback fb and 0.7·fb back into the first LP ; A panned −0.32, B +0.34
  → echo out 1.5, ducked to 1.0 for 35 ms under each sub pulse
chord stabs (four voicings on the place's own key, 38–62 Hz root × 2) → into the echo, + 0.16 dry
sub pulse on the bar (root, 0.4 s)
everything → spring reverb send 0.32 → mix (0.47) → sum, and 0.22 of it → the room
```

Four states, `washing`, `sparse`, `deep`, `receding`, each a row of
(feedback, cutoff, throw level, chord probability and spacing, soft chords,
sub level, pattern density) and its own `eat`; the state changes every
32–112 beats.

**People** are ordinary species in the `human` stem (13: rooster, cattle, far dog, jet, train, foghorn, bell buoy, church
bell, temple bell, muezzin, cowbells, far ship, mains hum),
gated by town / farm / call lands as above.

**The lost voices** (`[ what can no longer be heard ]`): 134 extinct species
with their own casts by region and a mode that swaps the living cast for
them. They are synthesised exactly like the living ones.

## 9. What has no cheap microcontroller equivalent

| On the site | Problem on an STM32H750 | What the port does |
|---|---|---|
| `ConvolverNode` × 2 (3 s and 1.6 s stereo responses) | 144,000-tap stereo convolution; partitioned FFT convolution would cost most of the CPU and ~2 MB | an 8-line feedback delay network for the room, a dispersive allpass loop for the spring, both level-matched to the convolver by measurement at start-up |
| `DynamicsCompressorNode` | Chrome's has look-ahead and an adaptive release that are not specified | a soft-knee feed-forward compressor with the same threshold, ratio, knee, attack, release and makeup rule; a soft clip after it |
| Web Workers rendering phrases, with the garbage collector behind them | no heap, no threads | phrases render in the main loop into a bump arena that is reset per phrase, then are copied as 16-bit into a pool the audio interrupt plays from |
| `gen()` as arbitrary JavaScript | no interpreter | transpiled to C++ (§10) |
| `makeSite`: point-in-polygon over the map data, coast search | megabytes of packed geometry and a slow search per knob movement | the site's own `makeSite` is run for every cell of a 0.5° grid at build time; the device does a table lookup |
| `AnalyserNode`, microphone, device orientation, `Date`, network | not on the device | dropped |
| float64 everywhere | the H7's FPU does doubles, but slowly | kept double in the renderer for bit-fidelity; float in the mixer |

## 10. The port (`hardware/firmware/`)

```
tools/extract.js     evaluates the page's own script in Node, and writes:
  core/gen/voices.inc   every reachable species' gen()/act() and the 18 helpers, as C++ (4,905 lines)
  core/gen/tables.inc   species table, 135 cast lists, activity curves, biome/IR/bed/dub/weather tables
  core/gen/grid.inc     720 × 360 cells → 22,195 distinct site records, run-length coded (≈ 0.5 MB of flash)
tools/transpile.js   the JavaScript → C++ translator (acorn AST; 557 lines)
core/rt.h            the runtime the generated code leans on: arena, buffers, lists, the site's rng
core/natives.inc     the §4 primitives, ported by hand line for line
core/engine.{h,cpp}  scheduler, site, weather, tide, cast, beds, events, dub, mixer, reverb, compressor
host/                desktop WAV renderer and the two test programs
daisy/               main.cpp, knobs.h, speaker.h, Makefile for the Seed
```

**Nothing about a species is typed by hand.** When the site gains a bird,
`make gen` carries it. If the page changes shape so that the tool cannot
follow, it stops with a message instead of guessing.

**Control mapping.** Latitude and longitude pick a grid cell. Season is the
day of the year, time of day the solar hour; nothing reads a clock. The moon
has no calendar on the device, so its phase runs its month along the season
knob (29.5 days of season = one lunation). Each (place, day) seeds its
weather, cast and dub exactly as the site seeds them from (place, date), so
a place on a given day of the season knob always has the same weather.

**Reverb calibration.** Web Audio normalises an impulse response so that a
response of N samples has an RMS gain of about 0.00125 × (44100/SR) × √N.
At start-up the firmware fires an impulse through its own reverb for each
of the five families (and the spring), measures the energy returned, and
sets the output gain to match. t60 and the lowpass are taken from the
site's table.

### What was verified (all on the desktop build, 2026-12-05)

- `make check`: all **310** carried species rendered in C++ and in the
  site's own JavaScript from the same seed: **309 identical** in length, RMS
  (to 1e-4) and zero-crossing rate; 1 (roadrunner) differs by one sample of
  length. 992.7 s of phrases render in 1.22 s.
- `tools/envcheck.js`: sun elevation and temperature from the site's own
  functions against the firmware's, at six of the scenes below: sun
  identical to 0.1°, temperature within 1 °F (the difference is the grid's
  rounding of coast distance).
- `make wavs`: eleven 90-second renders with the engine given 64 MB:

  | scene | biome | agents | phrases | peak voices | RMS L/R dBFS | peak dBFS |
  |---|---|---|---|---|---|---|
  | Vermont, June, 05:12 | efor | 78 | 283 | 16 | −17.2 / −16.6 | −0.1 |
  | Vermont, January, 13:00 | efor | 80 | 24 | 3 | −30.8 / −31.4 | −8.1 |
  | Amazon, 23:00 | trf | 25 | 60 | 7 | −21.4 / −18.8 | −2.5 |
  | Sahara, noon | des | 19 | 45 | 3 | −33.2 / −31.1 | −4.4 |
  | Ross Island, midsummer noon | shore | 21 | 54 | 9 | −22.1 / −25.6 | −3.8 |
  | open Atlantic | sea | 3 | 2 | 3 | −30.7 / −31.3 | −6.1 |
  | Tokyo, July, 19:00 | subtrop | 48 | 912 | 26 | −18.6 / −16.0 | 0.0 |
  | Grand Canyon, May, 06:00 | sage | 28 | 109 | 9 | −24.2 / −22.5 | −4.2 |
  | Vermont dawn, density 0.05 | efor | 78 | 48 | 4 | −24.2 / −27.5 | −2.6 |
  | Vermont dawn, density 1 | efor | 78 | 482 | 23 | −15.4 / −14.9 | 0.0 |
  | Vermont dawn, dub on | efor | 78 | 283 | 16 | −16.7 / −16.2 | 0.0 |

  None is silent. Band spectra (`tools/bands.js`) differ the way the places
  should: the sea and Antarctic shore carry their energy below 300 Hz
  (−38 and −41 dB against −60 inland); Sahara noon is 15–20 dB quieter than
  a dawn chorus; the dub adds 27 dB below 80 Hz and nothing else changes in
  the cast. Density 0.05 → 1 takes the same dawn from 48 to 482 phrases.
- **Clipping:** the two densest scenes touch full scale (4 and 7 samples of
  4.3 million at ≥ 0.999). The site's own compressor curve also lets such
  peaks through (it has 2.5:1 and no limiter); the firmware's soft clip
  catches them. Not compared against a recording of the site.
- A 220 s "tour" (new place and hour every 12 s, dub in and out, density 1):
  no dropped phrases, no arena overflow, 28 voices at most.
- With only 24 MB of memory the engine still ran Tokyo at density 1,
  dropping 2 phrases of 926 for want of pool.
- `host/knobtest.cpp` (six ordinary pots): knobs held on a cell boundary for
  60 s of ±6 LSB noise: 0 scene changes; each knob's left, centre and right
  land where `KnobConfig` names them; a steady turn of longitude steps at
  most 0.05°; button bounce ignored.
- the speaker voicing (`--speaker 1`): left and right identical; peak held
  exactly at the ceiling (−6.0 dBFS at 0.5, −12.0 at 0.25); the band below
  80 Hz falls 18–28 dB and 80–300 Hz about 5 dB, the rest within 1.5 dB.
  Pulling and pushing the headphones every 5 s (`--unplug 5`): 17 switches,
  the output is exactly zero at each.

- **The Daisy target compiles and links** (libDaisy 03fa8c5, Arm GNU
  Toolchain 15.3.rel2, `-O2`, no errors): `elsewhere.bin` is 1,655,500
  bytes of the 7,936 KB the bootloader leaves in QSPI flash; 62 MB sits in
  SDRAM and 82 KB in internal RAM. Largest stack frames on ARM: 12.7 KB in
  a voice, 3.3 + 1.7 KB in the audio interrupt, against 128 KB of stack.

### The audit (2026-12-05)

What was run, beyond the above, and what it found:

- **The device's own maths.** The Daisy build uses single-precision
  `sin`/`pow`/`exp` (`ELS_FASTMATH`); the desktop build did not, so that
  path had never run. Run on the desktop it gave **not-a-number in 50 of
  310 species**: the approximate sine could land a hair outside [−1, 1], or
  a hair below zero at π, and the voices take fractional powers of it.
  Fixed (the sine is now clamped and keeps the sign of its argument), and
  `make check` now renders every species both ways. With the fast maths all
  310 agree with the site in length and level; 27 are not sample-identical.
- **Undefined behaviour.** Every species and the whole stress run under
  clang's UBSan with float-to-integer overflow checks: nothing reported.
  (AddressSanitizer's own runtime hangs at start-up on this macOS, so
  memory is checked by guard bands instead: see below.)
- **`host/stress.cpp`**, part of `make check`:
  - all 259,200 grid cells visited: largest cast 103 agents (room for 256),
    no place without voices, the cast builder never overflows;
  - the 32-bit sample clock started 20 s short of its 24.8-hour wrap: 105
    phrases before, 411 after, no bad samples;
  - ten minutes of random knobs including NaN, infinities and 1e30: output
    always finite and inside full scale, no audio resets;
  - the engine in 64, 32, 16 and 8 MB between guard bands: no byte outside
    its block touched; at 16 and 8 MB some phrases are dropped (25 and 55
    of 926) rather than anything failing; with 2 MB it refuses to start and
    plays silence.
- **Fixed in the engine as a result of the review:**
  - controls now cross from the audio interrupt to the main loop under a
    sequence count, so a new latitude is never paired with the old longitude;
  - every control is checked and clamped before use (a non-finite longitude
    used to be able to spin a loop for ever);
  - a place is only visited once the knobs have rested on it for 0.25 s, so
    sweeping a knob no longer rebuilds the cast at every cell on the way;
  - `init()` checks it was given enough memory before touching it;
  - a voice is handed to the audio side with an atomic store;
  - if anything in a feedback path ever becomes infinite or not-a-number,
    the audio side goes silent and the main loop clears the lines (2 MB is
    too much to clear inside an interrupt), then the sound returns. Counted
    in `Stats::resets`; it has never fired by itself, and `make check` now
    forces it once;
  - the output is bounded at 0.98 of full scale (it used to touch 1.0);
  - the jack sense no longer needs an unbroken low to see "unplugged": bass
    on the ring could otherwise hold the box in the stereo mix while the dub
    played (tested with a simulated 38 Hz pulse: seen after 236 ms).

### Second review (2026-12-05, an independent reader of the firmware)

Fixed: a processor fault now mutes and restarts instead of buzzing for
ever; a hardware watchdog; the clock no longer goes stale during a long
render (above, §12); 480 MHz instead of libDaisy's default 400; a load
meter on the LED and a `LOG=1` bench build; `make update` and a
power-on gesture for updating a closed box; the not-a-number recovery
moved out of the interrupt; knob ends widened to 2 %; stopping the dub no
longer writes the audio side's queue from the main loop; a compiler
barrier round the controls hand-over; the dub's four wobble sines and two
per-sample exponentials taken out of the sample loops.

Not done, and why: `process()` has not been moved to RAM (ITCM). It needs
a linker-script change that cannot be tested without a board, and whether
it is needed is exactly what the `LOG=1` numbers will say. The dub's beat
clock stays in the main loop with a longer horizon rather than moving to
the audio side: the chord stabs are rendered buffers, so the main loop has
to be ahead of the beat either way.

**Not verified:** nothing has run on a Daisy Seed. Timing (§12), the ADC,
the jack sense on real parts, the bootloader path, the fault handlers, the
watchdog and the power-on gesture are all untried on hardware; they
compile, and the fault handler's code was checked in the disassembly. Nobody has listened to the WAVs against the site by ear;
the comparisons above are numerical.

## 11. Coverage

**Ported faithfully** (same code path, or checked against the site):
all 310 species reachable from the world's casts and their 18 helpers;
activity curves; every cast list; site lookup (biome, realm, Köppen class,
coast, elevation, water, farm, town, rock, island, Iceland, call lands,
geothermal fields); sun and temperature; the weather plan and its easing;
tide; the bed's eleven taps and gust walk; wave, swell, lap, bubble, plop,
drip, thunder, geyser, mud, boil; the per-voice chain (distance lowpass,
gain law, pan law, reverb/echo/dub sends); cast building with its 16 site
rules and migration nights; the scheduler with all its modifiers; the
density gate; frogs' chorus clock; chorus locking; countersinging; the dub's
scheduling (states, drift, pattern, long throws, chord voicings, sub, key
and tempo per place) and its signal path.

**Approximated:**
- the room: FDN instead of convolution. Same decay time, colour and level;
  the site's early-reflection bump (`early` in the table) is not modelled.
- the spring: an allpass-dispersion loop, level-matched; the chirp character is similar, not the same response.
- the compressor: same static parameters; Chrome's look-ahead and adaptive release are not reproduced. Its knee is a quadratic approximation.
- phrases are stored as 16-bit, each scaled to its own peak (≈ 96 dB below that phrase's peak).
- a phrase too long for the arena (so far only seen once, in the Amazon) is rendered at half the sample rate and played at half speed: it loses everything above 12 kHz.
- place: 0.5° cells (about 55 km), taken at the cell's centre. A point near a biome edge can land on the neighbour (the Grand Canyon's cell centre is sagebrush where the exact point is short-grass).
- the moon's phase follows the season knob; the geysers' clocks run on time spent standing at the place.
- the random streams are the site's generators with the site's seeding scheme, but not the same numbers: the weather on "day 160 in Vermont" is a seeded, repeatable day, not the site's 9 June of any year.

**Missing** (no knob for them): the lost voices mode and its 134 species
(the transpiler carries them with `--all`; 176 species exist that no
reachable cast names); moth variation; under the surface; natural radio /
VLF; the time machine and the past; drift; ride the dawn; the duet of two
places; eclipses; periodical cicada broods (they need a year); traces;
announcements; head-turning; sleep. The speaker voicing (`daisy/speaker.h`:
mono, 280 Hz highpass, limiter) is on in the default build and follows the
jack through D8; it has been rendered on the desk, and the sensing itself is
untried on hardware.

## 12. Budget on the STM32H750 (estimates)

**RAM** (64 MB SDRAM, 62 MB given to the engine):

| | size |
|---|---|
| delay lines: echo 2 × 1.7 s, dub 4 × 1.7 s, FDN + diffusers, spring | 2.2 MB |
| phrase pool, 16-bit mono (36 % of the rest) | 21.5 MB; measured peak 7.7 MB |
| render arena | 38.3 MB; measured peak 35.9 MB (a jet's 75 s pass); 54 MB if every species is rendered at full rate, hence the half-rate fallback |
| engine state, species state (internal RAM) | 82 KB as built |

**Flash:** 1.66 MB as built for the Seed (voices, tables, the 0.5 MB grid,
engine, libDaisy). Too big for the H750's 128 KB and for `BOOT_SRAM`'s
480 KB, fine for the Seed's 8 MB QSPI behind the Daisy bootloader.

**CPU.** Measured on an M2, as a fraction of real time:

| | quiet scene | busiest scene |
|---|---|---|
| audio graph (`process`) | 0.19 % | 0.42 % (26 voices), 0.57 % (dub on) |
| rendering + scheduler (`service`) | 0.02 % | 1.56 % (Tokyo cicadas, 10 phrases a second) |
| longest single render | 2 ms | 144 ms |

**None of this has been measured on the processor.** As a guess only, a
Cortex-M7 at 480 MHz might be 30–60 times slower than an M2 core on this
kind of code (the renderer's double arithmetic and running from QSPI flash
both push towards the slow end, and could push past it). If so, the audio
graph would take roughly 6–35 % of the H7 and rendering 1–90 % of the main
loop. Treat both ranges as unknown until the `LOG=1` build has printed the
real ones (§13). Two consequences to expect on real hardware:

1. A long phrase (wolves, a jet) could occupy the main loop for several
   seconds. Sound continues, but no new voice starts and a knob turned to a
   new place is not acted on until the render ends. The engine is built
   for this: the clock is read live, the dub's beats are laid down 3 s
   ahead (`EngineConfig::dubHorizon`) and topped up after every render, and
   `make check` plays a processor on which every render takes 1.5 s (no
   dub beat late; with the old 0.7 s horizon, 207 were).
2. In an insect chorus the renderer may not keep up, and the chorus would
   thin itself.

In order of how much they would buy: (a) cache rendered phrases of
high-rate species and reuse them with the ±4-cent detune the site already
applies; (b) render in slices between scheduler ticks; (c) move the
renderer from double to float (costs the bit-for-bit match with the site,
which `make check` would then report as "near"); (d) put `process()` in
RAM (ITCM) so the audio path never waits on QSPI.

## 13. To bring it up

1. Toolchain and libDaisy are in `~/Developer` (`arm-gnu-toolchain/15.3.rel2`, `libDaisy`); `dfu-util` is installed. Put the toolchain's `bin` on the PATH.
2. `cd hardware/firmware/daisy && make` (this builds today).
3. Through the Seed's micro-USB, flash the extdfu bootloader (`make program-boot`), then `make update` through the USB-C (PINS.md).
4. First on the bench: `make clean && make LOG=1`, flash it, open the Seed's micro-USB serial port, and read the callback load and the main loop's longest pass in a dense scene (Tokyo, July dusk, density full, dub on). Those are the two numbers in §12; they decide which of (a)–(d) is needed. The LED blinking means a block ran over.
