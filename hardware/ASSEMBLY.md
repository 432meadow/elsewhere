# elsewhere, the box: assembly

How to buy, print, flash, wire, test and close the box. `PARTS.md` has the
detail behind every part and the full wiring table; `firmware/PINS.md` has
the firmware's side of it.

**Where this stands.** No box has been built yet. The design has been
checked on paper and on a desk: pin numbers and part dimensions against
datasheets and Adafruit's board files, the enclosure against models of
every component, the firmware by its desktop tests and a clean build for
the Daisy. What only a real board can show is collected under
[What is not proven](#what-is-not-proven), and the steps below test each of
those things at the point where a failure is still cheap.

## 1. What to buy

For delivery in the United States. No single shop has everything: the
Daisy comes only from Electrosmith, nobody but marketplace sellers has the
headphone amplifier module, and two Adafruit parts were out of stock
everywhere in the US when checked. Prices and stock were looked up on
2026-12-05 and 06; "not seen" means the shop's site blocked the lookup and
the figure comes from a search result.

### Order A: DigiKey — the jack, the battery, the Adafruit boards

| Qty | Part | DigiKey no. | Price | Stock |
|-----|------|-------------|-------|-------|
| 1 | Same Sky **SJ1-3515** jack (not the -3515N) | CP1-3515-ND | $1.99 | 9,070 |
| 1 | Adafruit 2011 LiPo cell, 3.7 V 2000 mAh, JST-PH | 1528-1857-ND | $12.50 | 4,437, ground shipping only |
| 1 | Adafruit 2130 PAM8302 amplifier | 1528-2130-ND | $3.95 | 825 |
| 1 | Speaker 28 mm, 8 Ω, 0.5 W, with leads: PUI AS02808MR-3-LW80-R, standing in for the Adafruit 1890 (out of stock at Adafruit, 18 weeks at DigiKey) | — | $4.36 | 141 |
| 2 | Female header strip, 20-pin, 2.54 mm (Sullins PPTC201LFBN-RC) | S7018-ND | $1.14 each | 16,049 |
| 1 | ST USBLC6-2SC6, optional ESD protection | — | $0.54 | |
| 1 | **Adafruit 6106** bq25185 charger with 5 V boost | 1528-6106-ND | $8.95 | **0; expected 28 January 2027** |

About $27 without the charger. The PUI speaker is the same diameter as
the one the collar was drawn for; its thickness has not been checked
against the collar.

**The charger board is the part to chase.** It was out of stock at
Adafruit, DigiKey and Micro Center. Either add it to this order on
backorder, or ask Adafruit to email you when it returns and buy it there.
BerryBase in Germany had 88 (€8.90); whether it ships to the US was not
checked. Do not substitute the similar-looking 6091 or 6092: they have no
5 V boost.

### Order B: Tayda Electronics — the knobs, the button, the small parts

| Qty | Part | Tayda item | About |
|-----|------|-----------|-------|
| 1 | Alpha 16 mm B10K linear pot **with switch**, solder lugs (RV16A03F-10-15R1-B10K) | A-8123 | $1.30 |
| 5 | Alpha 16 mm B10K linear pot, solder lugs (RV16AF-10-15R1-B10K) | — | $0.50 each |
| 1 | 12 mm latching pushbutton, SPST (PBS-11A) | A-4331 | $0.25 |
| 6 | Pointer knob, 6.35 mm, set screw (Davies 1900H style) | — | $0.60 each |
| 1 | Perfboard 50 × 70 mm | — | $1 |
| 1 | Electrolytic capacitor 220 µF, 16 V | — | cents |
| 1 | Ceramic capacitor 100 nF | — | cents |
| — | Resistors, ¼ W: 2 × 10 kΩ, 100 kΩ, 1 MΩ, 680 Ω, 390 Ω (buy a few of each) | — | cents |
| — | Stranded hook-up wire, 26–28 AWG, a few colours | — | $3 |

Roughly $15. Prices not seen. Buy one spare pot of each kind. DigiKey's
own 16 mm pots have a 10 mm bushing and do not fit the lid's 7.4 mm holes.

### Order C: Electrosmith — the Daisy

| Qty | Part | Where | Price |
|-----|------|-------|-------|
| 1 | Daisy **Seed3**, headers soldered if offered | daisy.audio | about $30–35, not seen |

The original Daisy Seed and the Seed2 DFM were sold out at Electrosmith,
which has reportedly paused making them. The Seed3 replaces them and
drops into this design unchanged. Checked against its datasheet (v2.1.0)
and the libDaisy version the firmware is built with:

- the same 40 pins with the same functions, the same 51 × 18 mm board
  and header spacing, 64 MB of memory, VIN 4–17 V, line out 1 V rms
- the same five pins that must not see more than 3.3 V, and the same
  rule that AGND and DGND are joined outside the board
- libDaisy recognises a Seed3 when it starts and sets up its audio the
  same way as the original's, so **the same firmware file runs on both**;
  nothing is rebuilt
- Electrosmith's own example circuit for an external USB-C socket uses
  pins 36 and 37 exactly as this box does

Its own socket is USB-C, not micro-USB, and sticks out 1.55 mm past the
end of the board; read "micro-USB" in this guide as "the Seed's own USB
socket". What is not known: whether the bootloader file named in
`firmware/daisy/Makefile` behaves the same on a Seed3. Step 5 finds out
before anything is soldered.

### Order D: the headphone amplifier

| Qty | Part | Where | Price |
|-----|------|-------|-------|
| 2 | TDA1308 headphone amplifier module, 3–6 V, about 20 × 20 mm (often sold as CJMCU-1308) | eBay, Amazon, AliExpress | $1–10 |

Buy two, from different sellers if you can: nobody publishes a schematic
for these, and the box needs the kind with output capacitors (step 3).

### Hardware shop

| Qty | Part |
|-----|------|
| 4 | M3 × 40 socket-head cap screws, black |
| 4 | M3 hex nuts |
| 2 | M3 × 8 screws, with washers 7 mm across or wider |
| — | Double-sided foam tape 1 mm, Kapton or electrical tape, hot glue, 4 stick-on feet |

All in, about **$90–100** before shipping.

Once Adafruit has the charger and the 1890 speaker back, one Adafruit
order can carry charger, battery, speaker and amplifier, leaving DigiKey
only the jack.

## 2. Tools

Soldering iron and solder, side cutters, wire strippers, a multimeter with
an AC volts range, small pliers, a 2.5 mm hex key for the cap screws, a
2 mm or smaller key or screwdriver for the knobs, a micro-USB cable and a
USB-C cable (both must carry data), a 3D printer with a bed of at least
210 × 125 mm, and a computer with the firmware toolchain (step 5).

## 3. Check the parts before anything is soldered

1. **Headphone amplifier.** Set the multimeter to continuity. On the
   module, the ground pin of the output side (or the sleeve of its own
   jack, if it has one) must beep to the module's power GND pin. There
   must be two electrolytic capacitors (100–470 µF) sitting between the
   chip and the outputs. If the output ground does not beep to GND, the
   module makes a virtual ground: **do not use it**, the box would short
   it out. Try the other module.
2. **Pot shafts and knobs.** Alpha's catalogue says the shaft is 6.0 mm,
   Tayda says 6.35 mm. A set-screw knob holds either; just confirm the
   knobs go on.
3. **Button.** Its body must be under 26 mm deep behind the panel, and it
   must stay in when pressed and come out when pressed again.
4. **Battery polarity.** The Adafruit cell matches the Adafruit charger. With any other cell, check its plug against the board's + and − marks before plugging it in.
5. **Charger board.** It should measure about 29 × 19 mm with the USB-C
   socket in the middle of a short edge.

## 4. Print

Two parts, from `enclosure/`:

| File | How |
|------|-----|
| `elsewhere-body.stl` | As exported: lid down on the bed, no supports. The lettering is cut 0.5 mm into the face that touches the bed, with strokes about 0.5–0.6 mm wide, so use a 0.4 mm nozzle or finer, a 0.2 mm first layer, and a smooth bed sheet |
| `elsewhere-base.stl` | As exported: flat side down, no supports. It is 209 × 123 mm |

PLA or PETG, three perimeters, 15–20 % infill. Then:

- Clear the six pot holes (7.4 mm), the button hole (12.4 mm) and the jack
  hole (6.4 mm) with a drill bit turned by hand if they printed tight.
- Press the four M3 nuts into the hexagonal pockets under the plinth. A
  drop of glue keeps them there.
- Try the body on the plinth and drop the four M3 × 40 screws in from the
  top. They should end flush with the underside.

## 5. Flash the Daisy while it is still bare

Everything here needs the Seed's own micro-USB socket and its two buttons,
which are out of reach once the box is closed.

1. Install the tools: the full **Arm GNU Toolchain** (the Homebrew
   `arm-none-eabi-gcc` formula has no C library and will not do),
   `dfu-util`, and a built checkout of **libDaisy** (`make -C libDaisy`).
   `firmware/daisy/Makefile` says where it expects them.
2. Build:

   ```bash
   make -C hardware/firmware/daisy
   ```

3. Put the Seed in its factory update mode: hold BOOT, tap RESET, let go
   of BOOT. Then install the bootloader that listens on the box's USB-C:

   ```bash
   make -C hardware/firmware/daisy program-boot
   ```

4. Tap RESET. The LED now breathes without stopping: the bootloader is
   there and has no app yet. That is as far as the bare Seed goes. The
   new bootloader listens on pins 36/37, which reach the outside world
   only through the box's USB-C socket, so the app goes on in step 9,
   and loading it there is the first test of the update path.

## 6. Build the perfboard

Lay it out before soldering. The board sits at the right-hand end of the
box with its long side running front to rear.

- **Daisy**: two 20-pin female headers down the long side nearest the
  middle of the box, 15.24 mm (six holes) apart, with the Seed's micro-USB
  end towards the **rear** wall. That puts power and USB (pins 36–40) next
  to the charger board and the pots' pins (20–27) at the front.
- **PAM8302** and **TDA1308** on the other half of the board.
- Keep everything inside the outer two rows of holes at the middle of each
  short edge: that is where the two clamp screws' washers land.

Solder, in this order, checking each against `PARTS.md`:

1. The two headers. Do not plug the Seed in yet.
2. A wire link between pin 20 (AGND) and pin 40 (DGND).
3. **Power rails**: one 5 V wire and one ground wire that will go to the
   charger (leave 12 cm tails). 5 V to pin 39 and to the TDA1308's supply.
   Ground to pin 40 and the TDA1308's ground.
4. **A separate pair** of 5 V and ground tails for the PAM8302's Vin and
   GND. They join the others only at the charger.
5. **Audio**: pin 18 to the TDA1308's left input, pin 19 to its right
   input. Its left, right and ground outputs get 12 cm tails for the jack.
6. **Speaker network**: a tail for jack pin 4, then 10 kΩ, to the
   PAM8302's A+. From A+, the **390 Ω** shunt to ground. A− to ground.
   Leave the PAM8302's SD pin unconnected and its trim pot as it came.
7. **Sense network**: a tail for jack pin 5, then 100 kΩ, to pin 9 (D8).
   From pin 9: 1 MΩ to pin 38 (3V3 digital), and 100 nF to ground.
8. A 10 kΩ from the ring output (the TDA1308's right output tail) to
   ground.
9. Tails, 15–20 cm, for the lid: pin 21 (3V3 analog) and pin 20 (AGND)
   for the pots; pins 22, 23, 24, 25, 26, 27 for the six wipers; pin 8
   and a ground for the button; the PAM8302's two speaker outputs.
10. Tails for USB: pin 36 (D−) and pin 37 (D+), twisted together, 10 cm.

Check with the multimeter, Seed still unplugged: no continuity between
5 V and ground, between 3V3 (pin 21 or 38) and ground, or between 5 V
and 3V3.

## 7. Power stage, on the bench

1. If you want gentler charging, cut the charger board's 500 mA jumper
   now.
2. Solder the **220 µF** capacitor across the charger's +5V and GND
   (stripe to GND).
3. Solder the USB tails to the header's D− and D+ pads. Add the USBLC6-2
   here if you bought it.
4. Charger +5V goes to one lug of the **volume pot's switch**; the other
   switch lug takes both 5 V tails from the perfboard. Charger GND takes
   both ground tails.
5. Plug in the cell (polarity checked). Measure across the capacitor:
   **4.9–5.1 V**. Plug in USB-C: the charge light comes on.
6. Turn the volume pot until it clicks on. Measure 5 V at header pin 39,
   with the Seed still out.
7. Switch off. Plug in the Seed, micro-USB end to the rear.

## 8. Fit the lid

Work with the body upside down.

1. **Pots.** Snap the small anti-rotation tab off each pot with pliers.
   Fit each through its hole from inside with its lugs pointing towards
   the **front** edge of the box, washer and nut outside. The pot with
   the switch is **volume**: front row, middle. Positions, seen from
   above, left to right: rear row lat, density, season; front row long,
   volume, time of day.
2. **Button** in the large hole, nut outside.
3. **Jack** through the rear bay wall from inside, pins up towards the
   lid. Its nut sits in the shallow seat outside. A dab of hot glue behind
   the body stops it twisting.
4. **Speaker** face down into the collar, leads through the gap, a bead
   of hot glue or silicone round the rim. Keep glue off the cone.
5. **Pot bus.** With every pot seen from behind, shaft pointing away from
   you and lugs down: daisy-chain one bare wire through all six
   **right-hand** lugs and another through all six **left-hand** lugs.
   One chain goes to 3V3 analog (pin 21) and the other to AGND (pin 20).
   If a knob turns out to work backwards, swap that pot's two outer
   wires; if all six do, swap the two chains at the perfboard.
6. **Wipers** (centre lugs): volume to pin 22, density 23, latitude 24,
   longitude 25, season 26, time of day 27.
7. **Button**: one leg to pin 8, the other to ground.
8. **Jack**: pin 1 (sleeve) to the amplifier's ground, pin 2 (tip) to its
   left output, pin 3 (ring) to its right output, pin 4 to the speaker
   network's tail, pin 5 to the sense network's tail.
9. **Speaker** leads to the PAM8302's output terminals.

## 9. First power-up

Dub button out, volume fully left, nothing in the jack, box still open.

0. **Load the app.** Connect the box's USB-C socket to the computer, run
   the command, then switch on. The Seed's LED breathes and the command
   finds it:

   ```bash
   make -C hardware/firmware/daisy update
   ```

   If it waits for ever, the D− and D+ tails are swapped or open. When it
   finishes, the app starts and the LED is steady.
1. Switch off and on. After about three seconds, turn the volume up slowly. The
   speaker should play. If it is silent, switch off and on once; if still
   silent, see Troubleshooting.
2. Plug in headphones (volume low first). The speaker must stop and the
   headphones play in stereo. Unplug: the speaker comes back within a
   tenth of a second.
3. **Measure the sense line**: D8 (pin 9) to ground should read about
   0.3 V with nothing plugged in and above 3 V with headphones in.
4. **Turn each knob** end to end and listen: volume reaches silence;
   density thins to nothing; latitude and longitude change the place;
   season and time change the cast. Press the button: dub mode.
5. **Set the speaker's ceiling.** With headphones unplugged and volume at
   full, measure AC volts across the speaker terminals during the loudest
   passage you can find with dub on. It must stay under **1.4 V**. If it
   is well under 1 V, replace the 390 Ω shunt with the 680 Ω and measure
   again. Never run without a shunt.
6. **Is the processor keeping up?** The Seed's LED is steady while the
   audio is computed in time and blinks for two seconds after any
   overload. Set the hardest scene (Tokyo: latitude a little right of
   two-thirds, longitude at seven-eighths; season at centre; time at
   three-quarters; density full; dub on) and watch it for a few minutes.
   For numbers, build with `make clean && make LOG=1`, load that, and
   read the Seed's micro-USB serial port: it prints the load every two
   seconds. Rebuild without `LOG=1` afterwards.
7. **Flat-cell test.** When the cell is nearly empty, switch off and on a
   few times. If the speaker ever stays silent while headphones work, see
   the note on the PAM8302 in `PARTS.md`.
8. **Update test.** Before closing the box, try the update-mode gesture
   from step 11 once.

## 10. Close the box

1. Tape over the top of the cell (Kapton or electrical tape) and stick it
   inside its fence on the plinth with foam tape, lead towards the gap in
   the fence.
2. Stick the charger board on its pad with foam tape, USB-C socket
   pushed up against the opening in the rear wall, centred.
3. Drop the perfboard between its corner guides and clamp it with the two
   M3 × 8 screws and washers into the posts. They cut their own thread;
   stop when snug.
4. Fold the wires so none lies under a pot or across the speaker, lower
   the body onto the plinth, and check that a USB-C plug seats fully.
5. Four M3 × 40 screws from the top. Feet underneath. Knobs on: turn each
   pot fully left, set the knob's line on the left-hand end of the
   engraved scale, tighten.

## 11. Updating a closed box

Either way works; the second needs no timing.

**Run first, then switch on.** Connect the USB-C socket to the computer
with the box off, run the command, then switch the box on. The command
waits for the box, which listens for two seconds at every power-on.

```bash
make -C hardware/firmware/daisy update
```

**Or put the box in update mode.** Push the dub button **in**, turn
density **fully left**, then switch on. The box stays silent in its
bootloader until it is sent something; run the same command whenever you
like. To leave without updating: switch off, release dub or turn density
up, switch on.

If the bootloader itself is ever damaged, the only way back is the Seed's
own micro-USB and BOOT button: four screws, lift the body.

## Troubleshooting

| What happens | Likely cause |
|--------------|--------------|
| Nothing at all, no light on the Seed | Volume switch not passing 5 V; cell unplugged or flat; pin 39 not wired |
| Seed's LED breathes for ever | The bootloader finds no app: load it (step 5) |
| Headphones play, speaker silent | PAM8302 latched off after a supply dip (switch off and on); jack pin 4 tail or the 10 kΩ missing; speaker leads |
| Speaker plays with headphones plugged in | Speaker network wired to jack pin 2 instead of pin 4 |
| Speaker sounds thin and one-sided, or boomy | D8 is not reading low: the firmware is on its stereo fallback. Measure D8 (step 9.3). Above 1 V unplugged means the headphone module has no output capacitors, or the 10 kΩ from ring to ground is missing |
| Headphones silent, speaker fine | Jack pins 2 and 3 swapped with 4 and 5 |
| A knob works backwards | Swap its two outer lugs |
| A knob never reaches its end value | The pot does not reach 0 or 3.3 V: check the bus wires on that pot |
| Hiss or whine in the headphones | Amplifier grounds not run separately to the charger; 220 µF missing |
| Sound stops for a few seconds, then starts again from the beginning | The firmware crashed and restarted itself. Note what the knobs were doing |
| Seed's LED blinks, sound stutters | The processor is overloaded: turn density down, and see step 9.6 |
| Box is silent after switch-on with dub pushed in | Density is fully left, so it went into update mode (step 11) |

## What is not proven

Nothing has run on hardware. In particular:

- that the engine keeps up in real time on the Daisy's processor; the
  estimate is scaled from a desktop measurement
- the headphone module's circuit, level and hiss
- the sense line's voltages and the speaker's ceiling (steps 9.3 and 9.5
  measure them)
- updating over the USB-C socket through the charger board's data pads
- the charger board's drain when the box is "off", and its behaviour
  starting up with a nearly flat cell
- battery life (5–6 hours on the speaker is a calculation)
- that the lettering prints cleanly on your printer
