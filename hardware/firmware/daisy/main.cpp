/* daisy/main.cpp — elsewhere on an Electrosmith Daisy Seed.
 *
 * compiles and links against libDaisy (see Makefile); NOT YET RUN ON A BOARD.
 * the engine core, the knob handling and the speaker voicing it calls are the
 * same code the desktop build runs and checks. pins: ../PINS.md.
 *
 *   audio callback (48 samples, 1 kHz)   read the knobs, hand the engine its
 *                                        controls, Engine::process()
 *   main loop                            Engine::service(): the scheduler and
 *                                        the rendering of each phrase. a long
 *                                        phrase takes the loop a while; the
 *                                        callback goes on playing meanwhile.
 */
#include "daisy_seed.h"
#include "../core/engine.h"
#include "knobs.h"

/* SPEAKER_SENSE: jack sensing and the speaker voicing, in firmware. ON in the box as built.
   the SJ1-3515 jack's tip switch feeds the speaker amplifier (so the speaker hears the LEFT
   channel, and is cut off in analog when a plug goes in); its ring switch is the sense line
   on D8. unplugged, the firmware plays the speaker voicing: one signal on both channels,
   bass rolled off, a limiter (daisy/speaker.h; on the desk, `elsewhere --speaker 1`).
   `make SPEAKER_SENSE=0` builds without any of it: D8 untouched, always the stereo mix. */
#ifndef SPEAKER_SENSE
#define SPEAKER_SENSE 1
#endif
#if SPEAKER_SENSE
#include "speaker.h"
#endif

using namespace daisy;

/* ---- the build's constants ---- */
#if SPEAKER_SENSE
static const bool  JACK_HIGH_MEANS_PLUG = true;   /* D8 sits near 0.3 V with nothing plugged in (the ring switch pulls it down through
                                                     100k + 10k) and rises to 3.3 V through the 1M when a plug opens the switch */
static const int   JACK_DEBOUNCE_MS = 60;         /* D8 must read the same for this long */
static const float SPEAKER_CEILING = 0.9f;        /* the voicing's limiter ceiling, of full scale. the hardware shunt is what keeps the
                                                     speaker under 0.25 W at full scale; this only shapes the sound */
static const bool  DRIVE_AMP_SD_ON_D9 = false;    /* D9 is not connected: the amplifier's SD stays on its own pull-up. true only for a
                                                     build that wires SD to D9 (pin 10) */
static const float SPEAKER_HIGHPASS_HZ = 280;
#endif
/* what the ends of each knob mean are named constants too: KnobConfig, in knobs.h */

static DaisySeed hw;
static GPIO dubButton;
static els::Engine engine;
static els::Knobs knobs;
#if SPEAKER_SENSE
static GPIO jackSense, speakerAmp;
static els::Speaker speaker;
#endif

/* the engine's one block of memory: delay lines, phrase pool, render arena */
static const size_t MEM_BYTES = 62u * 1024u * 1024u;
static uint8_t DSY_SDRAM_BSS g_mem[MEM_BYTES];

struct AdcKnobs : els::KnobSource {
  float raw(int knob) override { return hw.adc.GetFloat(knob); }   /* channels are initialised in knob order */
  bool button() override { return !dubButton.Read(); }              /* to ground through the button: low = pushed in */
};
static AdcKnobs source;

#if SPEAKER_SENSE
/* the jack, debounced, once a millisecond; the voicing follows it. done here and not in the main
   loop, because the main loop can be busy rendering a long phrase.
   the fallback is the stereo mix: it is what plays from power-on until D8 has read low for the
   debounce time, and what a sense line that floats or sticks high (it is pulled up) gives.
   the debounce itself is JackSense, in speaker.h */
static els::JackSense jack(JACK_DEBOUNCE_MS);
static void pollJack() {
  speaker.set(!jack.poll(jackSense.Read() == JACK_HIGH_MEANS_PLUG));
  if (DRIVE_AMP_SD_ON_D9) speakerAmp.Write(speaker.amp());
}
#endif

static void AudioCallback(AudioHandle::InputBuffer, AudioHandle::OutputBuffer out, size_t size) {
  engine.setControls(knobs.read(source));
  engine.process(out[0], out[1], (int)size);
#if SPEAKER_SENSE
  pollJack();
  speaker.process(out[0], out[1], (int)size);
#endif
}

int main(void) {
  hw.Init();

#if SPEAKER_SENSE
  /* no internal pull-up or pull-down: the pin's own ~40k would swamp the 1M that makes the high level */
  jackSense.Init(seed::D8, GPIO::Mode::INPUT, GPIO::Pull::NOPULL);     /* pin 9 */
  if (DRIVE_AMP_SD_ON_D9) { speakerAmp.Init(seed::D9, GPIO::Mode::OUTPUT); speakerAmp.Write(false); }   /* pin 10 */
#endif
  dubButton.Init(seed::D7, GPIO::Mode::INPUT, GPIO::Pull::PULLUP);     /* pin 8 */

  hw.SetAudioBlockSize(48);
  hw.SetAudioSampleRate(SaiHandle::Config::SampleRate::SAI_48KHZ);

  AdcChannelConfig adc[els::K_COUNT];
  adc[els::K_VOLUME].InitSingle(seed::A0);    /* pin 22 */
  adc[els::K_DENSITY].InitSingle(seed::A1);   /* pin 23 */
  adc[els::K_LAT].InitSingle(seed::A2);       /* pin 24 */
  adc[els::K_LON].InitSingle(seed::A3);       /* pin 25 */
  adc[els::K_SEASON].InitSingle(seed::A4);    /* pin 26 */
  adc[els::K_TIME].InitSingle(seed::A5);      /* pin 27 */
  hw.adc.Init(adc, els::K_COUNT);
  hw.adc.Start();

  els::KnobConfig kc;
  kc.pollHz = hw.AudioSampleRate() / 48;
  knobs.init(kc);

#if SPEAKER_SENSE
  els::SpeakerConfig sc;
  sc.sampleRate = hw.AudioSampleRate(); sc.ceiling = SPEAKER_CEILING; sc.highpassHz = SPEAKER_HIGHPASS_HZ;
  speaker.init(sc);
#endif

  System::Delay(30);                          /* let the ADC fill before the first reading is taken as the truth */

  els::EngineConfig cfg;
  cfg.sampleRate = hw.AudioSampleRate();
  cfg.mem = g_mem; cfg.memBytes = MEM_BYTES;
  /* no clock and no network: the only thing that differs between two power-ups is the noise on the pins */
  cfg.seed = System::GetTick() ^ ((uint32_t)hw.adc.Get(0) << 16) ^ hw.adc.Get(3);
  engine.init(cfg);
  engine.setControls(knobs.read(source));

  hw.StartAudio(AudioCallback);
  hw.SetLed(true);

  for (;;) engine.service();
}
