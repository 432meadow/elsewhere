/* engine.h — elsewhere, as a box with six knobs.
 *
 * two halves, as on the site:
 *   service()  the "main thread + synth thread": the scheduler's tick, the
 *              site, the weather, the cast, and the rendering of each phrase
 *              into the arena. call it from the main loop, as often as you can.
 *   process()  the audio graph: plays rendered phrases through distance
 *              filter / pan / sends, the wind-and-water bed, the echo, the
 *              reverb, the dub, the compressor. call it from the audio
 *              callback. it never allocates, never locks, never renders.
 *
 * portable C++17: no platform headers, no heap. all memory is the one block
 * handed to init().
 */
#pragma once
#include "rt.h"
#include <atomic>

/* nothing may be moved across this by the compiler: used where the main loop and the audio interrupt hand over */
#if defined(__GNUC__) || defined(__clang__)
#define ELS_BARRIER() __asm__ __volatile__("" ::: "memory")
#else
#define ELS_BARRIER() ((void)0)
#endif

namespace els {

struct Controls {
  float lat = 44, lon = -72.5f;   /* degrees */
  float season = 0.45f;           /* 0..1 round the year: 0 = 1 january */
  float tod = 0.25f;              /* 0..1 round the solar day: 0 = midnight, 0.5 = noon */
  float density = 0.6f;           /* 0..1 */
  float volume = 1;               /* 0..1 */
  bool dub = false;
};
struct EngineConfig {
  float sampleRate = 48000;
  void* mem = nullptr; size_t memBytes = 0;   /* delay lines + phrase pool + render arena are carved from this */
  uint32_t seed = 1;
  int maxRendersPerTick = 3;                  /* fairness: how many phrases one tick may render */
  float settleSeconds = 0.25f;                /* the place changes once the knobs have rested on it this long */
  float dubHorizon = 3.0f;                    /* how far ahead the dub's beats are laid down: longer than any one render should take */
  void (*afterRender)(void*) = nullptr; void* afterRenderArg = nullptr;   /* tests: called after each phrase is rendered (a slow processor is played here) */
  uint32_t startSample = 0;                   /* the sample clock's first value (tests start it just short of its 24.8 h wrap) */
};
struct Stats {
  int voices = 0, peakVoices = 0, agents = 0;
  uint32_t phrases = 0, dropped = 0, overflows = 0, ticks = 0, resets = 0, castCut = 0, siteChanges = 0, dubLate = 0;
  size_t arenaPeak = 0, poolPeak = 0, poolBytes = 0, arenaBytes = 0;
  float tF = 0, sunEl = 0, rain = 0, gust = 0;
  uint32_t biome = 0, realm = 0;
};

class Engine {
 public:
  void init(const EngineConfig& cfg);
  /* may be called from the audio interrupt while service() runs in the main loop: the controls are
     handed over under a sequence count, so service() never acts on half of an update (a new latitude
     with the old longitude is a different place) */
  void setControls(const Controls& c) { seq_ = seq_ + 1; ELS_BARRIER(); ctlIn_ = c; ELS_BARRIER(); seq_ = seq_ + 1; }
  bool ok() const { return ok_; }   /* false: init() was given too little memory; process() then plays silence */
  void service();
  void process(float* outL, float* outR, int n);
  const Stats& stats() const { return st_; }
  Env env() const { return env_; }
  double now() const;   /* the main loop's side only. reads the sample clock as it stands, also in the middle of a long render */
  void testPoison() { echoLp_[0] = std::nanf(""); }   /* tests: put a not-a-number into a feedback path */
  const char* biomeName() const;

  /* ---- everything below is the engine's own ---- */
  enum { MAXV = 64, MAXA = 256, MAXBLK = 64, NTAP = 11, NFDN = 8, NGATE = 32 };
  struct BQ { float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };
  struct Voice {
    /* 0 free · 1 playing (owned by process) · 2 done (service reclaims). the one thing the two sides
       hand each other: service() fills a free voice and then stores 1; process() stores 2 when it ends */
    std::atomic<uint8_t> state{0};
    uint32_t gen = 0;               /* which run of the dub it belongs to */
    uint8_t dest = 0;               /* 0 the field · 1 a dub chord stab · 2 a dub sub pulse */
    const int16_t* data = nullptr; int n = 0; uint32_t off = 0, len = 0;
    uint32_t start = 0; double pos = 0; float step = 1, scale = 1;
    float gl = 0, gr = 0, wet = 0, echo = 0, dub = 0;
    BQ lp; float z1 = 0, z2 = 0;
  };
  struct Agent {
    Sp* sp = nullptr; float dist = 0.5f, pan = 0; double nextT = -1; float rank = 0;
    int boutNb = -1; float ghostPan = 0, ghostDist = 0; int boutK = 0; double boutUntil = 0;
  };
  struct PlayO {
    float dist = 0.5f, pan = 0, gain = 1, rev = 0.15f, fog = -1, detune = 0;
    int group = 4; bool echo = false, omni = false, sky = false; uint8_t dest = 0; int srDiv = 1;
  };
  struct Tap { int type = 0; float f = 1000, fT = 1000, q = 0.7f, g = 0, gT = 0; BQ c; float z[2][2] = {{0, 0}, {0, 0}}; bool wet = false; };
  struct WaterEv { int kind; float per0, per1; double nextT; };

 private:
  /* --- service side --- */
  void tick(double now);
  void setSite(int cell);
  void computeEnv();
  void planWeather(); void stepWeather();
  void tideSetup(); void tideNow();
  void buildBed(); void steerBed(double now);
  void buildWaterEvents(); void scheduleWater(double now, double horizon); void scheduleEarth(double now, double horizon);
  void buildCast();
  void stepFrogs(double now);
  double phaseIn(Sp& sp, double t, double dur);
  void answer(Agent& ag, Buf x, int div, double ends, float fader);
  void startDub(); void stopDub(); void dubDrift(bool first); void dubTick(double now, double horizon);
  void chordStab(double t); void subPulse(double t, float amt);
  Buf render(Sp& sp, const Env& e, int* div);
  float play(Buf x, double when, const PlayO& o);
  void reclaim();
  float kv(const KV* t, Str k, int col, float dflt) const;
  num mrnd() { return mrng_(); }
  num mru(num a, num b) { return a + mrng_() * (b - a); }
  void pushGate(double t, float target);

  /* --- audio side --- */
  void calibrate();
  void reverbSet(int family);
  void reverbRun(const float* inL, const float* inR, float* outL, float* outR, int n);
  void springRun(const float* inL, const float* inR, float* outL, float* outR, int n);
  void dubRun(float* dubL, float* dubR, const float* stab, const float* sub, float* sumL, float* sumR, float* wetL, float* wetR, int n);

  void resetAudioState();
  EngineConfig cfg_; Controls ctl_; Stats st_; Env env_;
  Controls ctlIn_; volatile uint32_t seq_ = 0; bool ok_ = false;
  int pendCell_ = -1; double pendT_ = 0;
  float sr_ = 48000;
  Arena arena_;
  int16_t* pool_ = nullptr; uint32_t poolN_ = 0;
  volatile uint32_t samples_ = 0; mutable uint32_t lastLo_ = 0; mutable uint64_t hi_ = 0;
  std::atomic<bool> resetReq_{false};   /* the audio side asks; the main loop clears the lines; silence meanwhile */
  double lastTick_ = -1;
  Voice v_[MAXV];
  Agent ag_[MAXA]; int nAg_ = 0; int agStart_ = 0;
  Mulberry arng_{1}, wrng_{1}, mrng_{1}, frng_{1}, drng_{1}, grng_{1};

  /* the site */
  int cell_ = -1; SiteRec rec_{}; uint32_t keyh_ = 0; int family_ = 1; const GeoField* geo_ = nullptr;
  float fP_ = 0.7f;                 /* every stem's fader sits where the site leaves it */
  int doy_ = 172; double hourMin_ = 360;
  /* weather */
  struct { bool has = false; float start = 0, len = 0, inten = 0; bool thunder = false; float windBias = 0.3f; bool fogDay = false; int doy = -1; } plan_;
  double thunderNext_ = 0;
  /* tide */
  struct { bool on = false; float h = 0, rate = 0, amp = 1, lag = 0; bool diurnal = false; } tide_;
  float moonAge_ = 0; bool fullMoon_ = false;
  /* frogs */
  bool frogsOn_ = true; double frogsUntil_ = -1;
  /* bed */
  Tap tap_[NTAP]; float veg_[3] = {2000, 0.8f, 0.4f}; float gust_ = 0.3f, gustV_ = 0; uint32_t nz_[2] = {0x9E3779B9u, 0x7F4A7C15u};
  WaterEv wev_[8]; int nWev_ = 0;
  struct { int kind; float per0, per1; double nextT; float nextH; int gy; } eev_[4]; int nEev_ = 0;
  float migrBig_ = 1;
  /* echo */
  float* echoBuf_[2] = {nullptr, nullptr}; int echoN_ = 0, echoW_ = 0; float echoD_ = 72000, echoDT_ = 72000, echoLp_[2] = {0, 0};
  /* reverb */
  float* fdn_[NFDN] = {}; int fdnN_[NFDN] = {}, fdnW_[NFDN] = {}; float fdnG_[NFDN] = {};
  float* ap_[2][4] = {}; int apN_[2][4] = {}, apW_[2][4] = {};
  float revLp_[2] = {0, 0}, revA_ = 0.5f, revOut_ = 1, revOutT_ = 1, revGain_[5] = {1, 1, 1, 1, 1};
  float wetGain_ = 0.36f;
  /* compressor */
  float compEnv_ = 0, compG_ = 1, makeup_ = 1;
  /* dub */
  struct Dub {
    bool on = false; int beat = 0; double nextT = -1; float bpm = 72; int state = 0, stateBeats = 64;
    float pattern[8] = {1, 0, 0, 1, 0, 1, 0, 0}; float throwLevel = 0.75f, fb = 0.42f, lpf = 1250; int chordEvery = 8; float chordProb = 0.6f;
    bool chordSoft = false; int voicing = 0; float subLevel = 0.5f, walk = 0, walkHp = 0, longThrow = 0.1f, divA = 0.75f, divB = 1.5f;
    float eat[6] = {0.9f, 0.22f, 0.7f, 0.6f, 0.12f, 0.35f};
    /* audio side */
    float throwG = 0, throwT = 0, mixG = 0, mixT = 0, fbA = 0.42f, fbB = 0.294f, lpF = 1250, lpT = 1250, hpF = 290, hpT = 290;
    float dA = 30000, dAT = 30000, dB = 60000, dBT = 60000; double lfo[4] = {0, 0, 0, 0};
    BQ lp, lp2, hp; float z[3][2][2] = {}; float* line[2][2] = {{nullptr, nullptr}, {nullptr, nullptr}}; int lineN = 0, w = 0;
    float duck = 1.5f; int duckPh = -1; float lastA[2] = {0, 0}, lastB[2] = {0, 0};
  } dub_;
  struct { uint32_t t; float target; uint32_t gen; } gate_[NGATE]; volatile uint32_t gateW_ = 0, gateR_ = 0;
  volatile uint32_t dubGen_ = 0; uint32_t dubGenSeen_ = 0;   /* stopping the dub starts a new run: the audio side drops what the old one left queued */
  /* spring */
  float* spLine_[2] = {nullptr, nullptr}; int spN_[2] = {0, 0}, spW_[2] = {0, 0}; float spAp_[2][24][9] = {}; int spApW_[2][24] = {};
  float spLp_[2] = {0, 0}, spOut_ = 1;
};

}  // namespace els
