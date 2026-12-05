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
 *
 * what keeps a sealed box from needing to be opened:
 *   a crash                 any processor fault stops the sound and restarts the box (about 2 s of silence)
 *   a hang                  the hardware watchdog restarts it if the audio callback stops, or if the main
 *                           loop has not come round for MAIN_LOOP_LIMIT_S
 *   an update               dub button IN and density fully LEFT at switch-on: the box stays in its
 *                           bootloader and waits for `make update` through the USB-C socket
 *   too slow a processor    the Seed's own LED (inside the box; for the bench) blinks for two seconds
 *                           whenever a block of audio took more than 90 % of its time. `make LOG=1` adds
 *                           a line of measurements every two seconds on the Seed's micro-USB serial port.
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

#ifndef ELS_LOG
#define ELS_LOG 0
#endif

/* ---- the build's constants ---- */
static const int   BLOCK = 48;                    /* samples per audio callback: 1 ms */
static const int   MAIN_LOOP_LIMIT_S = 60;        /* the main loop renders phrases and one pass can take seconds; a pass longer than this
                                                     is taken for a hang and the watchdog is left to restart the box (within 33 s more) */
static const float OVERLOAD = 0.9f;               /* a callback that takes more than this much of its block is reported on the LED */
static const float BOOT_DENSITY_BELOW = 0.03f;    /* "density fully left", as the ADC reads it (0..1), for the bootloader gesture */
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

/* ---- crash: mute and restart ----
   libDaisy's fault handlers stop at a breakpoint, which with no debugger attached locks the core while the
   audio hardware goes on repeating its last millisecond for ever. its HardFault handler cannot be replaced at
   link time (it is not weak), so the vector table is copied into RAM and the four fault entries pointed here */
extern "C" {
extern uint32_t _estack;
__attribute__((used, noreturn)) void els_crash(void) {
  __disable_irq();
  SAI1_Block_A->CR1 &= ~SAI_xCR1_SAIEN; SAI1_Block_B->CR1 &= ~SAI_xCR1_SAIEN;   /* the codec's clocks stop: silence */
  NVIC_SystemReset();
  for (;;) {}
}
/* the fault may be a stack that ran out: take a fresh one before calling anything */
__attribute__((naked, used)) void els_fault(void) { __asm volatile("ldr r0, =_estack\n mov sp, r0\n b els_crash\n"); }
}
enum { NVECT = 16 + 150 };                        /* the core's 16 and the STM32H750's 150 interrupts */
alignas(1024) static uint32_t g_vectors[NVECT];
static void installFaultHandlers() {
  const uint32_t* old = (const uint32_t*)SCB->VTOR;
  for (int i = 0; i < NVECT; i++) g_vectors[i] = old[i];
  for (int i = 3; i <= 6; i++) g_vectors[i] = (uint32_t)&els_fault;   /* HardFault, MemManage, BusFault, UsageFault */
  __disable_irq(); SCB->VTOR = (uint32_t)g_vectors; __DSB(); __ISB(); __enable_irq();
}

/* ---- hang: the independent watchdog, at its longest (32 kHz / 256, 4096 counts: 32.8 s) ----
   it is fed from the audio callback, and only while the main loop is coming round. so it catches both a
   dead callback and a hung main loop, and a render of many seconds does not trip it */
static volatile uint32_t g_blocksSinceMain = 0;
static uint32_t g_mainLimitBlocks = 60000;
static void watchdogStart() {
  IWDG1->KR = 0xCCCC; IWDG1->KR = 0x5555; IWDG1->PR = 6; IWDG1->RLR = 0xFFF;
  for (int i = 0; i < 2000000 && (IWDG1->SR & (IWDG_SR_PVU | IWDG_SR_RVU)); i++) {}
  IWDG1->KR = 0xAAAA;
}

/* ---- load: how much of each millisecond the callback takes ---- */
static struct { volatile float last = 0, worst = 0; volatile uint32_t overloads = 0; uint32_t ticksPerBlock = 1, blink = 0, n = 0; } g_load;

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
  const uint32_t t0 = System::GetTick();
  engine.setControls(knobs.read(source));
  engine.process(out[0], out[1], (int)size);
#if SPEAKER_SENSE
  pollJack();
  speaker.process(out[0], out[1], (int)size);
#endif
  if (g_blocksSinceMain < g_mainLimitBlocks) { g_blocksSinceMain = g_blocksSinceMain + 1; IWDG1->KR = 0xAAAA; }
  const float load = (float)(System::GetTick() - t0) / g_load.ticksPerBlock;
  g_load.last = load; if (load > g_load.worst) g_load.worst = load;
  if (load > OVERLOAD) { g_load.overloads = g_load.overloads + 1; g_load.blink = 2000; }
  /* the LED: steady = running; blinking = a block ran over in the last two seconds */
  g_load.n++;
  if (g_load.blink) { g_load.blink--; hw.SetLed((g_load.n / 50) & 1); } else hw.SetLed(true);
}

/* dub button in and density fully left, held through 50 ms at switch-on: stay in the bootloader for an update */
static bool wantsBootloader() {
  for (int k = 0; k < 10; k++) { if (dubButton.Read() || hw.adc.GetFloat(els::K_DENSITY) >= BOOT_DENSITY_BELOW) return false; System::Delay(5); }
  return true;
}

int main(void) {
  hw.Init(true);                              /* true: 480 MHz. the default is 400 */
  installFaultHandlers();
#if ELS_LOG
  hw.StartLog(false);
#endif

#if SPEAKER_SENSE
  /* no internal pull-up or pull-down: the pin's own ~40k would swamp the 1M that makes the high level */
  jackSense.Init(seed::D8, GPIO::Mode::INPUT, GPIO::Pull::NOPULL);     /* pin 9 */
  if (DRIVE_AMP_SD_ON_D9) { speakerAmp.Init(seed::D9, GPIO::Mode::OUTPUT); speakerAmp.Write(false); }   /* pin 10 */
#endif
  dubButton.Init(seed::D7, GPIO::Mode::INPUT, GPIO::Pull::PULLUP);     /* pin 8 */

  hw.SetAudioBlockSize(BLOCK);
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
  kc.pollHz = hw.AudioSampleRate() / BLOCK;
  knobs.init(kc);

#if SPEAKER_SENSE
  els::SpeakerConfig sc;
  sc.sampleRate = hw.AudioSampleRate(); sc.ceiling = SPEAKER_CEILING; sc.highpassHz = SPEAKER_HIGHPASS_HZ;
  speaker.init(sc);
#endif

  System::Delay(30);                          /* let the ADC fill before the first reading is taken as the truth */
  if (wantsBootloader()) System::ResetToBootloader(System::BootloaderMode::DAISY_INFINITE_TIMEOUT);

  els::EngineConfig cfg;
  cfg.sampleRate = hw.AudioSampleRate();
  cfg.mem = g_mem; cfg.memBytes = MEM_BYTES;
  /* no clock and no network: the only thing that differs between two power-ups is the noise on the pins */
  cfg.seed = System::GetTick() ^ ((uint32_t)hw.adc.Get(0) << 16) ^ hw.adc.Get(3);
  engine.init(cfg);
  engine.setControls(knobs.read(source));

  g_load.ticksPerBlock = (uint32_t)((float)System::GetTickFreq() * BLOCK / hw.AudioSampleRate());
  g_mainLimitBlocks = (uint32_t)(MAIN_LOOP_LIMIT_S * hw.AudioSampleRate() / BLOCK);
  hw.StartAudio(AudioCallback);
  watchdogStart();

#if ELS_LOG
  uint32_t longestUs = 0, lastLog = System::GetNow();
#endif
  for (;;) {
#if ELS_LOG
    const uint32_t u0 = System::GetUs();
#endif
    engine.service();
    g_blocksSinceMain = 0;
#if ELS_LOG
    const uint32_t du = System::GetUs() - u0; if (du > longestUs) longestUs = du;
    if (System::GetNow() - lastLog >= 2000) { lastLog = System::GetNow(); const els::Stats& s = engine.stats();
      hw.PrintLine("load %d%% worst %d%% over %d | main loop worst %d ms | voices %d peak %d phrases %d dropped %d half-rate %d resets %d",
        (int)(g_load.last * 100), (int)(g_load.worst * 100), (int)g_load.overloads, (int)(longestUs / 1000),
        s.voices, s.peakVoices, (int)s.phrases, (int)s.dropped, (int)s.overflows, (int)s.resets);
      longestUs = 0; g_load.worst = 0; }
#endif
  }
}
