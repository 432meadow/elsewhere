# elsewhere, the box: parts

Six knobs, one latching button, a small speaker, a headphone jack, one USB-C socket.
Prices are single-unit list prices seen on 2026-12-05; treat them as
snapshots. Anything marked **check** I could not confirm from a datasheet
or product page and should be measured before you print or solder.

## Electronics

| # | Part | Qty | Example source | Price | Notes |
|---|------|-----|----------------|-------|-------|
| 1 | Electrosmith Daisy Seed, 65 MB, headers soldered | 1 | electro-smith.com, Thonk, Electrokit | about $30–35 (£31 ex VAT at Thonk, 459 SEK at Electrokit) | 51 × 18 mm, micro-USB on board, VIN 4–17 V |
| 2 | Adafruit bq25185 USB / DC / Solar charger **with 5V boost** (product 6106) | 1 | adafruit.com/product/6106 | $8.95 | USB-C socket, charges at 1 A, boosts the cell to 5 V, and breaks out D+ / D− so the same socket can update the Daisy. Out of stock at Adafruit when checked; The Pi Hut and others had it. Board size not on Adafruit's page (one reseller says 29.2 × 19.1 mm) — **check** |
| 3 | LiPo cell 3.7 V 2000 mAh, JST-PH (Adafruit 2011) | 1 | adafruit.com/product/2011 | $12.50 | 60 × 36 × 7 mm; the battery fence is sized for this one |
| 4 | TDA1308 stereo headphone amplifier module, 3–6 V | 1 | eBay, PMD Way, Electropeak | $1–10 | About 20 × 20 mm. The Daisy's line out has 100 Ω output impedance and clips into headphones, so it needs this. Gain is fixed — **check** level and hiss with your headphones |
| 5 | 16 mm pot, B10K linear, **with on/off switch**, solder lugs (Alpha RV16A03F-10-15R1-B10K, Tayda A-8123) | 1 | taydaelectronics.com | about $1–2 | Volume and power. 6.35 mm round shaft, 7 mm bushing. Depth behind the panel with the switch — **check** (the box allows 24 mm) |
| 6 | 16 mm pot, B10K linear, solder lugs | 5 | Tayda | under $1 each | Density, latitude, longitude, season, time of day |
| 7 | 12 mm latching pushbutton (push on, push off), no LED, SPST | 1 | Maplin, eBay, AliExpress | $2–8 | Dub mode. Latching, so the button's position *is* the state and no light is needed. Bodies run 22–31 mm deep — **check**; under 26 mm fits |
| 8 | Same Sky (CUI) **SJ1-3515** 3.5 mm stereo jack, threaded, with tip and ring switches | 1 | DigiKey, sameskydevices.com | $1.99 | M6 × 0.5 threaded bushing 3.6 mm long, nut included; body 11.5 × 6 × 13.9 mm; five PC pins to solder wires to. Pins 4 and 5 touch tip and ring until a plug goes in, then open. In stock (9,070) when checked |
| 9 | Knobs with a pointer line, 6.35 mm set-screw | 6 | Tayda (Davies 1900H style) | about $1 each | The pointer against the engraved scale is the only readout, so pick a knob with a clear line |
| 13 | Adafruit Mini Metal Speaker, 8 Ω 0.5 W (product 1890) | 1 | adafruit.com/product/1890 | about $2 | 28 mm across, 4.5 mm thick; glues face-up into the collar under the grille. Rated 0.25 W, 0.5 W maximum, so the firmware limits what it is sent |
| 14 | Adafruit PAM8302 mono 2.5 W class-D amplifier (product 2130) | 1 | adafruit.com/product/2130 | $3.95 | 15 × 24 mm, on the perfboard. Its SD (shutdown) pin is driven by the Daisy |
| 15 | Resistors 2 × 10 kΩ and 1 × 680 Ω, capacitor 100 nF | — | anywhere | cents | Sum the two channels into the speaker amp, set its level, and roll off the bass a 28 mm cone cannot move |
| 10 | Perfboard, 50 × 70 mm | 1 | anywhere | $1 | Carries the Daisy and the amplifier |
| 11 | Female header strip, 20-pin, 2.54 mm | 2 | anywhere | $1 | So the Daisy unplugs |
| 12 | Electrolytic capacitor, 100–220 µF, 10 V or more | 1 | anywhere | cents | Across the amplifier's supply, to keep boost-converter noise out of the headphones |

Electronics come to roughly **$87**.

## Hardware

| Part | Qty | Use |
|------|-----|-----|
| M3 × 40 socket-head cap screws, black | 4 | drop in from the top through the corner columns; the heads show |
| M3 hex nuts | 4 | press into the pockets under the plinth |
| M3 × 8 screws + washers | 2 | clamp the perfboard |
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
| — | — | D8 and D9 (pins 9, 10) are not connected; see Speaker below |
| 36, 37 | USB D−, D+ | charger board's D−, D+ pads |

Pins 24 and 25 are 3.3 V-only inputs, which is why everything analog is fed
from pin 21.

**What the ends of each knob mean.** Every knob is an ordinary pot with end
stops, so three of them have a seam you cannot turn through. These are
firmware constants and easy to move:

- longitude: 180° W fully left, Greenwich at centre, 180° E fully right (the seam is the mid-Pacific date line)
- season: 1 January fully left, midsummer (north) at centre, 31 December fully right
- time of day: noon fully left, midnight at centre, noon fully right (so the whole night is one unbroken sweep)

**Speaker.** The jack does the switching, with no firmware involved. Its
switch pins 4 and 5 are connected to tip and ring while nothing is plugged
in, and disconnect when a plug goes in. Feed the speaker amplifier from
those two pins:

    jack pin 4 ── 10 kΩ ──┐
                          ├── N ── 100 nF ── PAM8302 A+
    jack pin 5 ── 10 kΩ ──┘   │
                             680 Ω            PAM8302 A− ── ground
                              │
                            ground

Unplugged, the speaker gets left + right; plugged in, node N is left with
nothing but the 680 Ω to ground and the speaker is silent. The 680 Ω sets
the ceiling: with both channels at full scale (assuming the headphone
amplifier has a gain of about one, which I have not measured) the speaker
amplifier delivers about the speaker's 0.5 W limit. Raise it for louder,
lower it for safer; change the 100 nF to move the bass roll-off. Leave the
amplifier's SD pin alone; its own pull-up keeps it on.

The firmware also contains a speaker voicing with jack sensing on D8 and
D9. This wiring does not use it. The jack's switches are tied to the audio
lines rather than being a separate contact, so sensing them from a GPIO
would take extra parts.

**Power.** Cell into the charger's JST socket. The switch on the volume pot
sits in the 5 V line between charger and Daisy + amplifier, so the cell
still charges with the box off. The boost converter itself stays awake
when "off"; I have not measured that idle drain. The board also has an EN
pad (low = 5 V off) if it turns out to matter.

**Updating over the USB-C socket.** The Daisy's own micro-USB stays inside
the box. Pins 36/37 are its second USB port, and the Daisy bootloader has
an "extdfu" build that takes firmware over those pins. Flash that
bootloader once through the micro-USB before closing the box. I have read
the documentation for this, not tried it.

## Sources

- Daisy Seed datasheet v1.0.5 (dimensions, pin table, VIN range, output impedance): https://www.electrokit.com/upload/product/41020/41020659/Daisy_Seed_datasheet_v1.0.5.pdf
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
