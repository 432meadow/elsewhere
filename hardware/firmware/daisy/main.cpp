/* daisy/main.cpp — elsewhere on an Electrosmith Daisy Seed.
 *
 * compiles and links against libDaisy (see Makefile); NOT YET RUN ON A BOARD.
 * the engine core, the knob handling and the speaker voicing it calls are the
 * same code the desktop build runs and checks. pins: ../PINS.md.
 *
 *   audio callback (48 samples, 1 kHz)   read the knobs, hand the engine its
 *                                        controls, Engine::process(), then the
 *                                        headphone / speaker voicing
 *   main loop                            Engine::service(): the scheduler and
 *                                        the rendering of each phrase. a long
 *                                        phrase takes the loop a while; the
 *                                        callback goes on playing meanwhile.
 */
#include "daisy_seed.h"
#include "../core/engine.h"
#include "knobs.h"
#include "speaker.h"

using namespace daisy;

/* ---- the build's constants ---- */
static const bool  JACK_HIGH_MEANS_PLUG = true;   /* the jack's switch opens when a plug goes in, so the pull-up reads high.
                                                     the jack part is not final: flip this if yours closes instead */
static const int   JACK_DEBOUNCE_MS = 60;         /* the jack must read the same for this long */
static const float SPEAKER_CEILING = 0.5f;        /* limiter ceiling for the 0.5 W speaker, of full scale: trim on the built box */
static const float SPEAKER_HIGHPASS_HZ = 280;
/* what the ends of each knob mean are named constants too: KnobConfig, in knobs.h */

static DaisySeed hw;
static GPIO dubButton, jackSense, speakerAmp;
static els::Engine engine;
static els::Knobs knobs;
static els::Speaker speaker;

/* the engine's one block of memory: delay lines, phrase pool, render arena */
static const size_t MEM_BYTES = 62u * 1024u * 1024u;
static uint8_t DSY_SDRAM_BSS g_mem[MEM_BYTES];

struct AdcKnobs : els::KnobSource {
  float raw(int knob) override { return hw.adc.GetFloat(knob); }   /* channels are initialised in knob order */
  bool button() override { return !dubButton.Read(); }              /* to ground through the button: low = pushed in */
};
static AdcKnobs source;

/* the jack, debounced, once a millisecond; the voicing follows it, and the amplifier follows the
   voicing (which only changes inside silence). done here and not in the main loop, because the
   main loop can be busy rendering a long phrase */
static void pollJack() {
  static int same = 0; static bool lastRead = true, plug = true;   /* headphones assumed until the jack says otherwise */
  const bool p = jackSense.Read() == JACK_HIGH_MEANS_PLUG;
  if (p == lastRead) { if (same < JACK_DEBOUNCE_MS) same++; else plug = p; } else { lastRead = p; same = 0; }
  speaker.set(!plug);
  speakerAmp.Write(speaker.amp());
}

static void AudioCallback(AudioHandle::InputBuffer, AudioHandle::OutputBuffer out, size_t size) {
  engine.setControls(knobs.read(source));
  engine.process(out[0], out[1], (int)size);
  pollJack();
  speaker.process(out[0], out[1], (int)size);
}

int main(void) {
  hw.Init();

  /* first of all, the speaker amplifier held in shutdown, so nothing pops while the codec starts */
  speakerAmp.Init(seed::D9, GPIO::Mode::OUTPUT);                       /* pin 10: PAM8302 SD, high = on */
  speakerAmp.Write(false);
  jackSense.Init(seed::D8, GPIO::Mode::INPUT, GPIO::Pull::PULLUP);     /* pin 9 */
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

  els::SpeakerConfig sc;
  sc.sampleRate = hw.AudioSampleRate(); sc.ceiling = SPEAKER_CEILING; sc.highpassHz = SPEAKER_HIGHPASS_HZ;
  speaker.init(sc);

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
