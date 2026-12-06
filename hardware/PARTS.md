# elsewhere, the box: parts

Six knobs, one latching button, a small speaker, a headphone jack, one USB-C socket.
Prices are single-unit list prices seen on 2026-12-05; treat them as
snapshots. Anything marked **check** I could not confirm from a datasheet
or product page and should be measured before you print or solder.

## Electronics

| # | Part | Qty | Example source | Price | Notes |
|---|------|-----|----------------|-------|-------|
| 1 | Electrosmith Daisy Seed, 65 MB, headers soldered | 1 | electro-smith.com, Thonk, Electrokit | about $30–35 (£31 ex VAT at Thonk, 459 SEK at Electrokit) | 51 × 18 mm, micro-USB on board, VIN 4–17 V. Sold out at Electrosmith when checked (2026-12-06). Its successor, the **Seed3**, has the same pins, size, memory and levels by its datasheet, and libDaisy runs the same firmware on it; its own socket is USB-C (see `ASSEMBLY.md`) |
| 2 | Adafruit bq25185 USB / DC / Solar charger **with 5V boost** (product 6106) | 1 | adafruit.com/product/6106 | $8.95 | USB-C socket, charges at 1 A, boosts the cell to 5 V, and breaks out D+ / D− so the same socket can update the Daisy. Out of stock at Adafruit when checked; The Pi Hut and others had it. Board 29.21 × 19.05 mm (from Adafruit's board file) with the USB-C socket centred on a short edge, overhanging about 1.1 mm, and a screw terminal for 5 V out on the opposite edge; the pad in the box stands it end-on to the rear wall. Header along one long edge, in order: VIN, VU, D−, D+, GND, VBAT, +5V, EN |
| 3 | LiPo cell 3.7 V 2000 mAh, JST-PH (Adafruit 2011) | 1 | adafruit.com/product/2011 | $12.50 | 60 × 36 × 7 mm; the battery fence is sized for this one |
| 4 | TDA1308 stereo headphone amplifier module, 3–6 V | 1 | eBay, PMD Way, Electropeak | $1–10 | About 20 × 20 mm. The Daisy's line out has 100 Ω output impedance and clips into headphones, so it needs this. **Buy one with output coupling capacitors** (two visible electrolytics, 100–470 µF, at the output) and the headphone return on ground: the jack sensing depends on it, and a virtual-ground module would be shorted by the grounded sleeve. Not confirmed for the PMD Way board — **check**. Gain is fixed — **check** level and hiss with your headphones |
| 5 | 16 mm pot, B10K linear, **with on/off switch**, solder lugs (Alpha RV16A03F-10-15R1-B10K, Tayda A-8123) | 1 | taydaelectronics.com | about $1–2 | Volume and power. M7 × 0.75 bushing, 6.5 mm long. Alpha's catalogue gives a 6.0 mm round shaft and about 11.5 mm behind the panel (the box allows 24 mm); Tayda lists the shaft as 6.35 mm — **check** before choosing knobs. Switch rated 12 V 1 A |
| 6 | 16 mm pot, B10K linear, solder lugs | 5 | Tayda | under $1 each | Density, latitude, longitude, season, time of day |
| 7 | 12 mm latching pushbutton (push on, push off), no LED, SPST | 1 | Maplin, eBay, AliExpress | $2–8 | Dub mode. Latching, so the button's position *is* the state and no light is needed. Bodies run 22–31 mm deep — **check**; under 26 mm fits |
| 8 | Same Sky (CUI) **SJ1-3515** 3.5 mm stereo jack, threaded, with tip and ring switches | 1 | DigiKey, sameskydevices.com | $1.99 | Order **SJ1-3515**, not SJ1-3515N (no thread, no nut). M6 × 0.5 threaded bushing 3.6 mm long, 1 mm nut included; body 11.5 × 6 × 13.9 mm; five PC pins to solder wires to. Pins 4 and 5 touch tip and ring until a plug goes in, then open. In stock (9,070) when checked |
| 9 | Knobs with a pointer line, 6.35 mm set-screw | 6 | Tayda (Davies 1900H style) | about $1 each | The pointer against the engraved scale is the only readout, so pick a knob with a clear line. A set-screw knob holds a 6.0 or a 6.35 mm shaft; a push-on knob does not |
| 13 | Adafruit Mini Metal Speaker, 8 Ω 0.5 W (product 1890) | 1 | adafruit.com/product/1890 | about $2 | 28 mm across, 4.5 mm thick; glues face-up into the collar under the grille. Rated 0.25 W, 0.5 W maximum, so the firmware limits what it is sent |
| 14 | Adafruit PAM8302 mono 2.5 W class-D amplifier (product 2130) | 1 | adafruit.com/product/2130 | $3.95 | 15 × 24 mm, on the perfboard. Gain 23.5 dB, differential input, and a trim pot across the input: leave it fully up, the shunt below sets the level |
| 15 | Resistors 2 × 10 kΩ, 1 × 100 kΩ, 1 × 1 MΩ, 1 × 680 Ω and 1 × 390 Ω; capacitor 100 nF | — | anywhere | cents | One 10 kΩ and the 680 Ω (390 Ω for first power-up) set the speaker's ceiling; the rest let the Daisy read the jack |
| 10 | Perfboard, 50 × 70 mm | 1 | anywhere | $1 | Carries the Daisy and the amplifier |
| 11 | Female header strip, 20-pin, 2.54 mm | 2 | anywhere | $1 | So the Daisy unplugs |
| 12 | Electrolytic capacitor, 100–220 µF, 10 V or more | 1 | anywhere | cents | Across the charger's 5 V output, **on the charger side of the power switch**, so it is already charged when the switch closes; it also keeps boost-converter noise out of the headphones |

Electronics come to roughly **$87**.

## Hardware

| Part | Qty | Use |
|------|-----|-----|
| M3 × 40 socket-head cap screws, black | 4 | drop in from the top through the corner columns; the heads show |
| M3 hex nuts | 4 | press into the pockets under the plinth |
| M3 × 8 screws + washers, 7 mm across or wider | 2 | clamp the perfboard |
| Kapton or electrical tape | — | over the cell, under the volume and longitude pots |
| Double-sided foam tape (1 mm) | — | charger board, battery |
| Hot glue or silicone | — | speaker into its collar |
| Stranded hook-up wire, 26–28 AWG | — | everything |
| Stick-on rubber feet | 4 | |

## Wiring

Daisy Seed physical pin numbers, from the v1.0.5 datasheet.

| Daisy pin | Name | Goes to |
|-----------|------|---------|
| 39 | VIN | charger 5V out, **through the volume pot's switch** |
| 40 and 20 | DGND, AGND | charger GND; tie the two together (the datasheet requires it) |
| 21 | 3V3 Analog | top lug of all six pots (bottom lugs to AGND) |
| 22 | ADC 0 | volume wiper |
| 23 | ADC 1 | density wiper |
| 24 | ADC 2 | latitude wiper |
| 25 | ADC 3 | longitude wiper |
| 26 | ADC 4 | season wiper |
| 27 | ADC 5 | time-of-day wiper |
| 8 | D7 | dub button, other leg to ground (internal pull-up) |
| 18, 19 | Audio Out L, R | headphone amplifier inputs; its outputs go to the jack's tip (pin 2) and ring (pin 3), ground to sleeve (pin 1) |
| 9 | D8 | jack sense, through the parts under Speaker below: low = no plug, high = headphones in. No internal pull-up |
| 10 | D9 | not connected |
| 36, 37 | USB D−, D+ | charger board's D−, D+ pads |

Pins 24 and 25 are 3.3 V-only inputs, which is why everything analog is fed
from pin 21.

**What the ends of each knob mean.** Every knob is an ordinary pot with end
stops, so three of them have a seam you cannot turn through. These are
firmware constants and easy to move:

- longitude: 180° W fully left, Greenwich at centre, 180° E fully right (the seam is the mid-Pacific date line)
- season: 1 January fully left, midsummer (north) at centre, 31 December fully right
- time of day: midnight fully left, noon at centre, midnight fully right (the seam is midnight, so dusk and dawn are at opposite ends of the knob)

**Speaker.** The jack's two switch pins (4 and 5) touch tip and ring while
nothing is plugged in, and let go when a plug goes in. One feeds the
speaker, the other tells the firmware which mix to play.

    jack pin 4 (tip switch) ── 10 kΩ ──┬── PAM8302 A+
                                       │
                                     shunt          PAM8302 A− ── ground
                                       │
                                     ground

                                              3V3 (Daisy pin 38)
                                               │
                                              1 MΩ
                                               │
    jack pin 5 (ring switch) ── 100 kΩ ────────┼── Daisy D8 (pin 9)
                                               │
                                             100 nF
                                               │
    jack pin 3 (ring) ── 10 kΩ ── ground     ground

- **Unplugged:** D8 sits at about 0.3 V, which reads low. The firmware
  plays the speaker mix (one signal on both channels, bass rolled off at
  280 Hz, a limiter), and the speaker gets it from the tip.
- **Plugged in:** both switches open. The speaker is cut off whatever the
  firmware does, D8 rises to 3.3 V, and the firmware plays the normal
  stereo mix into the headphones.
- **If sensing ever fails,** the firmware stays on the stereo mix. The
  speaker still plays (the left channel, unfiltered) and still mutes with
  a plug in; it just sounds worse.

The 100 kΩ and 100 nF keep audio off the Daisy's pin; the 1 MΩ and the
10 kΩ on the ring give it a clean high and low. This needs the headphone
amplifier's outputs to be capacitor-coupled (part 4). A direct-coupled
module would hold the ring near 2.5 V, D8 would always read high, and the
box would stay on the stereo fallback for ever. The sensing is worked out
on paper, not on a bench.

**The shunt is the fail-safe.** The firmware limiter shapes the sound, but
a crash or a wrong build must not be able to burn the speaker, so the
ceiling is set in hardware. The speaker is rated 0.25 W (0.5 W maximum),
which a sine reaches at 2 V peak into 8 Ω. A crashed build can put out a
square wave, which carries twice the power at the same peak, so the
ceiling is sized for that: 1.41 V peak at the speaker. The PAM8302's gain
is about 24 dB (×15 to ×16), so its input must stay under 0.094 V peak.
With Vfs the peak voltage at the jack tip at digital full scale:

    shunt = 10 kΩ × r / (1 − r),   r = 0.094 V / Vfs

Vfs 1.41 V peak (1 V rms) gives 714 Ω, so 680 Ω; the most a TDA1308 on
5 V can swing, about 2.4 V peak, gives 408 Ω, so 390 Ω. Vfs is not known
until measured (a full-scale 1 kHz sine, a multimeter on AC volts,
× 1.414). **Fit 390 Ω first** and go up from there. Leave the amplifier's
SD pin alone; its own pull-up keeps it on.

First power-up: dub off, volume from zero.

**Power.** The box draws about 0.2 A at 5 V with the speaker working hard
(a little over 0.3 A from the cell), so a 2000 mAh cell gives roughly
5–6 hours on the speaker and longer on headphones. These are worked from
datasheets and forum measurements, not measured here. It plays while
charging. Cell into the charger's JST socket. The switch on the volume pot
sits in the 5 V line between charger and Daisy + amplifier, so the cell
still charges with the box off. The boost converter itself stays awake
when "off"; I have not measured that idle drain. The board also has an EN
pad (low = 5 V off) if it turns out to matter.

The boost converter is already running when the switch closes, and the
big capacitor on its side of the switch is already charged, so switch-on
is an ordinary load step. The weak case is the converter *starting* with
the switch on (a flat cell coming back to life on the charger): Adafruit
notes it can stall above about 200 mA while it starts, and if the 5 V
line dips under 2.1 V the PAM8302 latches off until its SD pin or the
power is cycled. The symptom is a silent speaker while headphones work;
switching off and on clears it. The cure is a wire from Daisy D9 (pin 10)
to SD; the firmware has a switch for it (`DRIVE_AMP_SD_ON_D9`, off
today). **Check** switch-on with the cell nearly flat (about 3.3 V).

**Updating over the USB-C socket.** The Daisy's own micro-USB stays inside
the box. Pins 36/37 are its second USB port, and the Daisy bootloader has
an "extdfu" build that takes firmware over those pins. Flash that
bootloader once through the micro-USB before closing the box. I have read
the documentation for this, not tried it.

**Build notes.**

- Run the speaker amplifier's 5 V and ground as their own pair of wires back to the charger, not through the Daisy's ground.
- The pots' anti-rotation tabs have no slots in the lid: snap them off, or the pots will not sit flat.
- The external USB data lines have no ESD protection. A USBLC6-2 across D+ / D− at the charger board would add it.
- The charger board has a 500 mA jumper, which is kinder to a 2000 mAh cell than the default 1 A.

## Sources

- Daisy Seed datasheet v1.0.5 (dimensions, pin table, VIN range, output impedance): https://www.electrokit.com/upload/product/41020/41020659/Daisy_Seed_datasheet_v1.0.5.pdf
- Daisy Seed3 datasheet v2.1.0 (pin table, drawing, power, headphone amplifier example): https://daisy.nyc3.cdn.digitaloceanspaces.com/products/seed3/Daisy_Seed3_datasheet.pdf
- Daisy bootloader, intdfu / extdfu: https://docs.daisy.audio/tutorials/_a7_Getting-Started-Daisy-Bootloader/
- Headphones straight off the Seed: https://forum.electro-smith.com/t/daisy-codec-output-gain/5128
- Adafruit 6106 charger + boost: https://www.adafruit.com/product/6106 and https://learn.adafruit.com/adafruit-bq25185-usb-dc-solar-charger-with-5v-boost-board/pinouts
- Same Sky SJ1-351X datasheet (thread, dimensions, switch schematic): https://www.sameskydevices.com/product/resource/sj1-351x.pdf
- Adafruit 1890 speaker: https://www.adafruit.com/products/1890
- Adafruit 2130 PAM8302 amplifier: https://adafruit.com/products/2130 and https://learn.adafruit.com/adafruit-pam8302-mono-2-5w-class-d-audio-amplifier
- Adafruit 2011 battery: https://www.adafruit.com/product/2011
- Tayda A-8123 pot with switch: https://www.taydaelectronics.com/potentiometer-variable-resistors/b10k-ohm-linear-taper-potentiometer-round-shaft-solder-lug-with-switch-l.html
- TDA1308 module: https://pmdway.com/products/tda1308-headphone-amplifier-board
- 12 mm latching buttons: https://pro.maplin.co.uk/products/black-12mm-latching-on-off-switch-spst
- Daisy Seed prices: https://www.thonk.co.uk/shop/electrosmith-daisy-seed and https://www.electrokit.com/en/electrosmith-daisy-seed-embedded-dsp-platform
