/* engine.cpp — the site's engine, scheduler and audio graph, ported by hand.
 * each block names the part of index.html it follows. where the port departs
 * from the site, the comment says so; hardware/engine-notes.md has the list. */
#include "engine.h"

namespace els {

static Engine* g_eng = nullptr;
Env envNow() { return g_eng ? g_eng->env() : Env(); }

#define ID(s) (str_(s).h)
static const float PI_F = 3.14159265f;
static inline float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static inline uint32_t mix32(uint32_t a, uint32_t b) { uint32_t h = (a ^ 0x9e3779b9u) * 16777619u; h ^= b + 0x85ebca6bu + (h << 6) + (h >> 2); return h * 2654435761u; }

/* web audio's biquads: lowpass/highpass take Q in dB, bandpass takes it plain */
static void bqLP(Engine::BQ& c, float fc, float QdB, float sr) {
  const float w = 2 * PI_F * (fc < sr * 0.45f ? fc : sr * 0.45f) / sr, cs = cosf(w), al = sinf(w) / (2 * powf(10, QdB / 20)), a0 = 1 + al;
  c.b0 = (1 - cs) / 2 / a0; c.b1 = (1 - cs) / a0; c.b2 = c.b0; c.a1 = -2 * cs / a0; c.a2 = (1 - al) / a0;
}
static void bqHP(Engine::BQ& c, float fc, float QdB, float sr) {
  const float w = 2 * PI_F * (fc < sr * 0.45f ? fc : sr * 0.45f) / sr, cs = cosf(w), al = sinf(w) / (2 * powf(10, QdB / 20)), a0 = 1 + al;
  c.b0 = (1 + cs) / 2 / a0; c.b1 = -(1 + cs) / a0; c.b2 = c.b0; c.a1 = -2 * cs / a0; c.a2 = (1 - al) / a0;
}
static void bqBP(Engine::BQ& c, float fc, float q, float sr) {
  const float w = 2 * PI_F * (fc < sr * 0.45f ? fc : sr * 0.45f) / sr, cs = cosf(w), al = sinf(w) / (2 * q), a0 = 1 + al;
  c.b0 = al / a0; c.b1 = 0; c.b2 = -al / a0; c.a1 = -2 * cs / a0; c.a2 = (1 - al) / a0;
}
static inline float bqRun(const Engine::BQ& c, float x, float& z1, float& z2) {
  const float y = c.b0 * x + z1; z1 = c.b1 * x - c.a1 * y + z2; z2 = c.b2 * x - c.a2 * y; return y;
}
enum { T_LOW, T_MOAN, T_VEG, T_HISS, T_ST1, T_ST2, T_ST3, T_RUMBLE, T_FUM, T_FUMLOW, T_RAIN };
static const char* const STATES[4] = { "washing", "sparse", "deep", "receding" };

float Engine::kv(const KV* t, Str k, int col, float dflt) const { const KV* r = kvFind(t, k); return r ? r->v[col] : dflt; }

/* ================================================================ init == */
void Engine::init(const EngineConfig& cfg) {
  cfg_ = cfg; sr_ = cfg.sampleRate; SR = sr_; ok_ = false; g_eng = this; st_ = Stats();
  const float k = sr_ / 48000.f;
  { /* too little memory to be worth starting: say so, and stay silent, instead of writing past the block */
    const size_t lines = (size_t)(sr_ * 1.7f) * 6 + (size_t)(12000 * k) + (size_t)(0.09f * sr_) + 64;
    if (!cfg.mem || cfg.memBytes < lines * sizeof(float) + ((size_t)3 << 20)) { st_ = Stats(); return; } }
  float* m = (float*)cfg.mem; size_t left = cfg.memBytes / sizeof(float);
  auto take = [&](int n) { float* p = m; std::memset(p, 0, (size_t)n * sizeof(float)); m += n; left -= (size_t)n; return p; };
  echoN_ = (int)(sr_ * 1.7f); for (int c = 0; c < 2; c++) echoBuf_[c] = take(echoN_);
  static const int FD[NFDN] = { 509, 677, 863, 1061, 1277, 1523, 1801, 2251 };
  for (int i = 0; i < NFDN; i++) { fdnN_[i] = (int)(FD[i] * k) | 1; fdn_[i] = take(fdnN_[i]); }
  static const int AP[2][4] = { { 251, 379, 541, 709 }, { 263, 397, 557, 733 } };
  for (int c = 0; c < 2; c++) for (int a = 0; a < 4; a++) { apN_[c][a] = (int)(AP[c][a] * k) | 1; ap_[c][a] = take(apN_[c][a]); }
  dub_.lineN = (int)(sr_ * 1.7f);
  for (int l = 0; l < 2; l++) for (int c = 0; c < 2; c++) dub_.line[l][c] = take(dub_.lineN);
  spN_[0] = (int)(0.041f * sr_); spN_[1] = (int)(0.041f * 1.06f * sr_);
  for (int c = 0; c < 2; c++) spLine_[c] = take(spN_[c]);
  /* what is left: the phrase pool (16-bit) and the render arena (the voices' scratch) */
  size_t bytes = left * sizeof(float);
  size_t poolBytes = (size_t)(bytes * 0.36); poolBytes &= ~(size_t)15;
  pool_ = (int16_t*)m; poolN_ = (uint32_t)(poolBytes / 2);
  arena_.init((char*)m + poolBytes, bytes - poolBytes);
  g_arena = &arena_; g_eng = this;
  st_.poolBytes = poolBytes; st_.arenaBytes = bytes - poolBytes;
  mrng_ = Mulberry{ cfg.seed * 2654435761u + 1 }; arng_ = Mulberry{ cfg.seed + 7 }; grng_ = Mulberry{ cfg.seed + 11 };
  g_rng = cfg.seed * 747796405u + 3;
  nz_[0] ^= cfg.seed; nz_[1] += cfg.seed * 31u;
  /* the bed's taps (index.html: buildBed) */
  struct { int t; float f, q; } T[NTAP] = { { 0, 130, 0.5f }, { 1, 240, 1.2f }, { 1, 2000, 0.8f }, { 2, 5200, 0.5f }, { 1, 700, 1.4f },
    { 1, 1900, 1.6f }, { 1, 3600, 2 }, { 0, 190, 0.6f }, { 1, 2400, 0.45f }, { 0, 220, 0.6f }, { 1, 3800, 0.5f } };
  for (int i = 0; i < NTAP; i++) { Tap& t = tap_[i]; t.type = T[i].t; t.f = t.fT = T[i].f; t.q = T[i].q;
    if (t.type == 0) bqLP(t.c, t.f, t.q, sr_); else if (t.type == 1) bqBP(t.c, t.f, t.q, sr_); else bqHP(t.c, t.f, t.q, sr_); }
  tap_[T_VEG].wet = true;
  /* the compressor's makeup, as web audio computes it: (1 / gain at full scale) ^ 0.6 */
  { const float gr0 = (1 / 2.5f - 1) * 18 * 18 / 60; makeup_ = powf(10, -0.6f * gr0 / 20); }
  bqLP(dub_.lp, 1250, 0.6f, sr_); bqLP(dub_.lp2, 1750, 0.4f, sr_); bqHP(dub_.hp, 290, 1, sr_);
  calibrate();
  for (Voice& v : v_) v.state.store(0);
  cell_ = -1; lastTick_ = -1; pendCell_ = -1;
  resetReq_.store(false); dubGenSeen_ = dubGen_; gateR_ = gateW_; dub_.on = false; dub_.mixG = dub_.mixT = 0; dub_.throwG = dub_.throwT = 0;
  samples_ = cfg.startSample; lastLo_ = cfg.startSample; hi_ = 0;
  ok_ = true;
}

/* the sample clock is 32 bits and wraps every 24.8 hours at 48k; this side counts the wraps */
double Engine::now() const {
  const uint32_t lo = samples_;
  if (lo < lastLo_) hi_ += (uint64_t)1 << 32;
  lastLo_ = lo;
  return (double)(hi_ + lo) / sr_;
}
const char* Engine::biomeName() const {
  static const char* const N[] = { "efor", "bor", "sepine", "flwet", "tgrass", "sgrass", "son", "chih", "sage", "mont", "pnw", "cal", "acoast",
    "pcoast", "trf", "sav", "des", "steppe", "med", "subtrop", "toce", "tfor", "tundra", "ice", "shore", "sea" };
  for (const char* n : N) if (str_(n).h == site.biome.h) return n;
  return "?";
}

/* ============================================================ service == */
void Engine::service() {
  if (!ok_) return;
  if (resetReq_.load(std::memory_order_acquire)) { resetAudioState(); resetReq_.store(false, std::memory_order_release); }
  { Controls c; uint32_t s; do { s = seq_; ELS_BARRIER(); c = ctlIn_; ELS_BARRIER(); } while ((s & 1) || s != seq_);   /* a whole set of controls, or try again */
    /* whatever arrives, the engine only ever sees numbers it can stand on */
    auto fin = [](float x, float keep) { return (x == x && x > -1e9f && x < 1e9f) ? x : keep; };
    c.lat = clampf(fin(c.lat, ctl_.lat), -90, 90);
    c.lon = fin(c.lon, ctl_.lon); c.lon = (float)(c.lon - 360.0 * std::floor((c.lon + 180.0) / 360.0)); if (!(c.lon >= -180 && c.lon < 180)) c.lon = -180;
    c.season = fin(c.season, ctl_.season); c.season -= std::floor(c.season); if (!(c.season >= 0 && c.season < 1)) c.season = 0;
    c.tod = fin(c.tod, ctl_.tod); c.tod -= std::floor(c.tod); if (!(c.tod >= 0 && c.tod < 1)) c.tod = 0;
    c.density = clampf(fin(c.density, ctl_.density), 0, 1); c.volume = clampf(fin(c.volume, ctl_.volume), 0, 1);
    ctl_ = c; }
  const double t = now();
  reclaim();
  const Tables& T = tables();
  const float lon = ctl_.lon;
  int i = (int)((lon + 180) / T.deg); if (i >= T.nx) i = T.nx - 1;
  int j = (int)((clampf(ctl_.lat, -90, 90) + 90) / T.deg); if (j >= T.ny) j = T.ny - 1;
  const int cell = j * T.nx + i;
  site.lat = clampf(ctl_.lat, -89.9f, 89.9f); site.lon = lon;
  P.density = ctl_.density;
  /* a knob on its way somewhere crosses many places; only the one it comes to rest on is visited */
  if (cell == cell_) pendCell_ = -1;
  else { if (cell != pendCell_) { pendCell_ = cell; pendT_ = t; }
    if (cell_ < 0 || t - pendT_ >= cfg_.settleSeconds) { setSite(cell); pendCell_ = -1; st_.siteChanges++; } }
  if (cell_ >= 0 && cell != cell_) {   /* still on the old place: keep its own coordinates under the sun */
    const int cj = cell_ / T.nx, ci = cell_ % T.nx;
    site.lat = clampf(-90 + (cj + 0.5f) * T.deg, -89.9f, 89.9f); site.lon = -180 + (ci + 0.5f) * T.deg; }
  if (ctl_.dub != dub_.on) { if (ctl_.dub) startDub(); else stopDub(); }
  if (lastTick_ < 0 || t - lastTick_ >= 0.18) { lastTick_ = t; tick(t); }
}

void Engine::reclaim() {
  int n = 0; uint32_t used = 0;
  for (Voice& v : v_) { uint8_t s = v.state.load(std::memory_order_acquire); if (s == 2) { v.state.store(0, std::memory_order_release); s = 0; } if (s == 1) { n++; used += v.len; } }
  st_.voices = n; if (n > st_.peakVoices) st_.peakVoices = n;
  if ((size_t)used * 2 > st_.poolPeak) st_.poolPeak = (size_t)used * 2;
  if (arena_.peak > st_.arenaPeak) st_.arenaPeak = arena_.peak;
}

/* ---------------------------------------------------------------- site -- */
/* the site's makeSite()/setSite(), precomputed: tools/extract.js asked the page
   what stands at every cell of the grid, and this looks the answer up */
void Engine::setSite(int cell) {
  const Tables& T = tables();
  cell_ = cell;
  const int j = cell / T.nx, i = cell % T.nx;
  const uint16_t* r = T.gridRle + 2 * T.gridRow[j];
  int x = 0; while (x + r[1] <= i) { x += r[1]; r += 2; }
  rec_ = T.gridPal[r[0]];
  keyh_ = mix32(0x51ed270bu, (uint32_t)cell);
  site.biome = site.base = Str(T.biomeNames[rec_.biome]); site.realm = Str(T.realmNames[rec_.realm]);
  site.kg = Str(T.kgNames[rec_.kg]);
  static const char* const CT[] = { "p", "a", "g", "l", "o" };
  site.coastType = str_(CT[rec_.coastType]);
  site.coastDeg = rec_.coastQ <= 10 ? rec_.coastQ / 10.0 : 1.0 + (rec_.coastQ - 10);
  site.elev = rec_.elev; site.key = Str(keyh_); site.seed = keyh_;
  site.state = (rec_.flags & SF_ICELAND) ? str_("Iceland") : str_("land");
  const uint16_t f = rec_.flags;
  site.water.stream = !!(f & SF_STREAM); site.water.lake = !!(f & SF_LAKE); site.water.marsh = !!(f & SF_MARSH);
  site.water.surf = !!(f & SF_SURF); site.water.lakeSurf = !!(f & SF_LAKESURF); site.water.gulf = !!(f & SF_GULF);
  site.water.swell = !!(f & SF_SWELL);
  site.rocky = !!(f & SF_ROCKY); site.farm = !!(f & SF_FARM); site.town = !!(f & SF_TOWN);
  site.island = !!(f & SF_ISLAND); site.isle = !!(f & SF_ISLE); site.world = !!(f & SF_WORLD);
  geo_ = rec_.geo == 255 ? nullptr : &T.geo[rec_.geo];
  family_ = (int)kv(T.biomeFamily, site.biome, 0, 1);
  st_.biome = site.biome.h; st_.realm = site.realm.h;
  computeEnv();
  plan_.doy = -1; planWeather(); tideSetup();
  buildBed(); buildWaterEvents(); buildCast();
  reverbSet(family_);
  echoDT_ = (site.rocky ? 1.1f : 1.5f) * sr_;
}

/* ----------------------------------------------------------------- env -- */
/* index.html: sunElevation, tempF, envNow. the two knobs stand in for the
   clock and the calendar; nothing here reads a date */
void Engine::computeEnv() {
  hourMin_ = (double)(ctl_.tod - std::floor(ctl_.tod)) * 1440;
  doy_ = 1 + (int)((ctl_.season - std::floor(ctl_.season)) * 365); if (doy_ > 365) doy_ = 365;
  P.hour = hourMin_; P.doy = doy_;
  /* the moon has no calendar to hang on either: it runs its month along the season knob */
  moonAge_ = (float)std::fmod(doy_ / 29.530588, 1.0);
  MOONF = (1 - std::cos(2 * PI_ * moonAge_)) / 2; fullMoon_ = MOONF > 0.97;
  dayStr = Str(mix32(0xda7e, (uint32_t)doy_));
  const num rad = PI_ / 180, hour = hourMin_ / 60, lat = site.lat;
  const num decl = -23.44 * std::cos(2 * PI_ * (doy_ + 10) / 365), H = 15 * (hour - 12) * rad;
  num s = std::sin(lat * rad) * std::sin(decl * rad) + std::cos(lat * rad) * std::cos(decl * rad) * std::cos(H);
  const num el = std::asin(s < -1 ? -1 : s > 1 ? 1 : s) / rad;
  const bool rising = hour < 12.5;
  const int sdoy = lat < 0 ? ((doy_ + 182 - 1) % 365) + 1 : doy_;
  /* tempF */
  const Tables& T = tables();
  const num alat = std::fabs(lat), contin = clampf((float)(site.coastDeg / 18), 0, 1);
  const num maritime = clampf((float)((alat - 28) * 0.55), 0, 12) * (1 - contin);
  const num base = 28 - (alat - 18 > 0 ? alat - 18 : 0) * 0.85 + maritime;
  const num amp = (7 + 15 * contin) * clampf((float)(alat / 28), 0.12f, 1);
  const num seasonal = base + amp * std::cos(2 * PI_ * (sdoy - 201) / 365);
  const num swing = kv(T.tempSwing, site.biome, 0, 8), alt = kv(T.tempAlt, site.biome, 0, 0);
  const num diel = -std::cos(2 * PI_ * (hour - 6) / 24);
  const num c = seasonal + alt + swing / 2 * diel - site.elev * 0.0065;
  Env e;
  e.hour = hour; e.el = el; e.rising = rising; e.tF = c * 9 / 5 + 32; e.doy = sdoy; e.rdoy = doy_;
  e.dawn = rising ? gauss(el, 0, 7) * (el > -12 ? 1 : 0) : 0;
  e.dusk = !rising ? gauss(el, -1, 6) * (el > -14 ? 1 : 0) : 0;
  e.day = smooth((el - 4) / 8); e.night = smooth((-el - 8) / 6);
  e.twilight = e.dawn > e.dusk ? e.dawn : e.dusk; e.cyc = 0; e.gust = gust_;
  env_ = e;
  st_.tF = (float)e.tF; st_.sunEl = (float)el;
}

/* -------------------------------------------------------------- weather -- */
void Engine::planWeather() {
  const Tables& T = tables();
  plan_.doy = doy_;
  wrng_ = Mulberry{ mix32(keyh_, mix32(ID("wx"), (uint32_t)doy_)) };
  const uint32_t b = site.biome.h;
  const int sdoy = (int)env_.doy;
  const bool summer = inDoy(sdoy, 150, 250), winter = inDoy(sdoy, 320, 60);
  float pRain = kv(T.rainUS, site.biome, summer ? 1 : winter ? 2 : 0, 0.2f);
  bool storm = b == ID("tgrass") || b == ID("sgrass") || b == ID("sepine") || b == ID("flwet") || (b == ID("son") && summer) || (b == ID("mont") && summer);
  if (rec_.kg) {   /* the koeppen class knows this place's rain seasons */
    const char* k = T.kgStr[rec_.kg]; const size_t L = std::strlen(k);
    const bool wet = inDoy(sdoy, 120, 273);
    const bool wdry = k[L - 1] == 'w' || (L > 1 && k[L - 2] == 'w');
    if (!std::strcmp(k, "Af")) pRain = 0.55f;
    else if (!std::strcmp(k, "Am")) pRain = wet ? 0.65f : 0.2f;
    else if (k[0] == 'A' || wdry) pRain = wet ? 0.5f : 0.05f;
    else if (k[1] == 's') pRain = wet ? 0.05f : 0.4f;
    else if (k[0] == 'B') pRain = k[1] == 'W' ? 0.03f : 0.1f;
    else pRain = kv(T.kgRain, site.biome, 0, 0.25f);
    storm = b == ID("trf") || b == ID("sav") || b == ID("subtrop") || (b == ID("tfor") && summer);
  }
  plan_.has = false;
  if (wrng_() < pRain) {
    plan_.has = true;
    plan_.start = (float)(storm ? ru2(wrng_, 13, 18) : ru2(wrng_, 0, 22));
    plan_.len = (float)(storm ? ru2(wrng_, 0.7, 2) : ru2(wrng_, 2, 7));
    plan_.inten = (float)(storm ? ru2(wrng_, 0.6, 1) : ru2(wrng_, 0.25, 0.7));
    plan_.thunder = storm;
  }
  plan_.fogDay = wrng_() < kv(T.fogP, site.biome, 0, 0.1f);
  plan_.windBias = (float)(site.realm.h == ID("ant") ? 0.45 + 0.55 * wrng_() : 0.2 + 0.5 * wrng_());
}
void Engine::stepWeather() {
  const Env& e = env_;
  float rain = 0; bool thunder = false;
  if (plan_.has) {
    const float dh = (float)std::fmod(e.hour - plan_.start + 24, 24);
    if (dh < plan_.len) { rain = plan_.inten * sinf(PI_F * (dh / plan_.len < 1 ? dh / plan_.len : 1)); thunder = plan_.thunder; }
    else if (dh < plan_.len + 1.5f) { const float d = 0.5f * (1 - (dh - plan_.len) / 1.5f); if (d > weather.drip) weather.drip = d; }
  }
  const bool cold = e.tF < 33;
  weather.rain += ((cold ? 0 : rain) - weather.rain) * 0.1;
  weather.snow += ((cold ? rain : 0) - weather.snow) * 0.1;
  if (weather.snow < 0.005) weather.snow = 0;
  weather.thunder = thunder && weather.rain > 0.15;
  weather.drip *= 0.995;
  const num diurnal = 0.4 + 0.6 * e.day;
  weather.wind = plan_.windBias * diurnal * (1 + weather.rain * 0.8);
  weather.fog = plan_.fogDay ? clampf((float)((12 - e.el) / 14), 0, 1) * (e.hour < 13 ? 1 : 0.2) : 0;
  st_.rain = (float)weather.rain;
}

/* ----------------------------------------------------------------- tide -- */
void Engine::tideSetup() {
  tide_.on = site.water.surf && !site.water.lakeSurf && site.biome.h != ID("sea");
  tide_.h = 0; tide_.rate = 0;
  if (!tide_.on) return;
  tide_.amp = (rec_.flags & SF_ENCLOSED) ? 0.12f : 1;
  tide_.diurnal = rec_.coastType == 2;
  Mulberry r{ mix32(keyh_, ID("tide")) }; tide_.lag = (float)(r() * 2 * PI_);
}
void Engine::tideNow() {
  if (!tide_.on) return;
  const num Hs = 2 * PI_ * (env_.hour - 12) / 24, Hm = Hs - 2 * PI_ * moonAge_, k = tide_.diurnal ? 1 : 2;
  const num h = (std::cos(k * Hm - tide_.lag) + 0.46 * std::cos(k * Hs - tide_.lag)) / 1.46;
  const num r = -(k * std::sin(k * Hm - tide_.lag) + 0.46 * k * std::sin(k * Hs - tide_.lag)) / 1.46;
  tide_.h = (float)(h * tide_.amp); tide_.rate = (float)(r * tide_.amp);
}

/* ----------------------------------------------------------------- beds -- */
void Engine::buildBed() {
  const Tables& T = tables();
  const KV* v = kvFind(T.bedVeg, site.biome);
  veg_[0] = v ? v->v[0] : 2000; veg_[1] = v ? v->v[1] : 0.8f; veg_[2] = v ? v->v[2] : 0.4f;
  tap_[T_VEG].q = veg_[1];
  const bool st = site.water.stream;
  tap_[T_ST1].gT = st ? 0.014f : 0; tap_[T_ST2].gT = st ? 0.01f : 0; tap_[T_ST3].gT = st ? 0.006f : 0;
}
void Engine::steerBed(double now) {
  const float vAir = fP_;
  const float wState = (float)(weather.wind * (0.5 + P.wind));
  gustV_ += (float)((arng_() - 0.5) * 0.14 + (wState * 0.55 - gust_) * 0.05);
  gustV_ *= 0.86f;
  gust_ = clampf(gust_ + gustV_, 0.02f, 1.4f);
  const float g = gust_; st_.gust = g;
  tap_[T_MOAN].gT = 0.05f * g * g * vAir;
  tap_[T_VEG].gT = veg_[2] * 0.09f * powf(g, 1.6f) * vAir;
  tap_[T_VEG].fT = veg_[0] * (1 + 0.35f * g);
  const uint32_t b = site.biome.h;
  const float grassy = (b == ID("tgrass") || b == ID("sgrass") || b == ID("acoast") || b == ID("cal") || b == ID("sage") || b == ID("sav")
    || b == ID("steppe") || b == ID("med") || b == ID("tundra") || b == ID("shore")) ? 1 : 0.3f;
  tap_[T_HISS].gT = 0.02f * grassy * g * g * vAir;
  tap_[T_LOW].gT = (0.022f + 0.02f * g) * vAir;
  if (site.water.surf || site.water.lakeSurf || site.water.swell) {
    const float swell = 0.045f + 0.02f * sinf((float)std::fmod(now * 0.42 + 1, 2 * PI_));
    const float tide = tide_.on ? 0.75f + 0.25f * tide_.h : 1;
    tap_[T_RUMBLE].gT = (site.water.lakeSurf ? 0.4f : 1) * swell * tide * vAir;
  } else tap_[T_RUMBLE].gT = 0;
  if (geo_ && geo_->fum > 0) {
    const float breath = 0.8f + 0.2f * sinf((float)std::fmod(now * 0.9 + 2, 2 * PI_)) * sinf((float)std::fmod(now * 0.23, 2 * PI_));
    tap_[T_FUM].gT = 0.03f * geo_->fum * breath * vAir; tap_[T_FUMLOW].gT = 0.03f * geo_->fum * vAir;
  } else { tap_[T_FUM].gT = 0; tap_[T_FUMLOW].gT = 0; }
  tap_[T_RAIN].gT = (float)(weather.rain * 0.05 + weather.snow * 0.006) * vAir;
}

/* ------------------------------------------------- water and the ground -- */
enum { W_WAVE, W_SWELL, W_LAKEWAVE, W_LAP, W_BUBBLE, W_PLOP };
void Engine::buildWaterEvents() {
  nWev_ = 0;
  auto add = [&](int k, float a, float b) { wev_[nWev_++] = WaterEv{ k, a, b, 0 }; };
  if (site.water.surf) add(W_WAVE, 6, 12);
  if (site.water.swell) add(W_SWELL, 4, 8);
  if (site.water.lakeSurf) add(W_LAKEWAVE, 3, 7);
  if (site.water.lake && !site.water.lakeSurf) add(W_LAP, 1.5f, 4);
  if (site.water.stream) add(W_BUBBLE, 0.4f, 1.6f);
  if (site.water.marsh || site.biome.h == ID("flwet")) add(W_PLOP, 8, 25);
  nEev_ = 0;
  if (!geo_) return;
  grng_ = Mulberry{ mix32(keyh_, ID("earth")) };
  for (int i = 0; i < geo_->ng; i++) { eev_[nEev_] = { 0, 0, 0, 0, (float)ru2(grng_, 0, geo_->gy[i].per1), i }; nEev_++; }
  if (geo_->mud > 0) { eev_[nEev_] = { 1, 3 / geo_->mud, 12 / geo_->mud, 0, 0, 0 }; nEev_++; }
  if (geo_->boil > 0) { eev_[nEev_] = { 2, 2 / geo_->boil, 8 / geo_->boil, 0, 0, 0 }; nEev_++; }
}
void Engine::scheduleWater(double now, double horizon) {
  const float vA = fP_;
  for (int i = 0; i < nWev_; i++) {
    WaterEv& ev = wev_[i];
    if (ev.nextT < now - 1) ev.nextT = now + mru(0, 1);
    while (ev.nextT < now + horizon) {
      const double t = ev.nextT; PlayO o; o.group = G_AIR;
      arena_.reset(); SR = sr_;
      if (ev.kind == W_WAVE) {
        const float ebb = tide_.on ? (1 - tide_.h) / 2 : 0.3f;   /* at low water the break is a long way down the sand */
        Buf x = ev_waveBuf(mru(0.7, 1.15));
        o.dist = (float)mru(0.15, 0.35) + 0.22f * ebb; o.pan = (float)mru(-0.7, 0.7); o.gain = (0.85f - 0.3f * ebb) * vA; o.rev = 0.08f + 0.1f * ebb;
        play(x, t, o);
      } else if (ev.kind == W_SWELL) { Buf x = ev_swellBuf(0); o.dist = (float)mru(0.1, 0.4); o.pan = (float)mru(-0.8, 0.8); o.gain = 0.5f * vA; o.rev = 0.12f; play(x, t, o); }
      else if (ev.kind == W_LAKEWAVE) { Buf x = ev_waveBuf(mru(0.25, 0.5)); o.dist = (float)mru(0.25, 0.5); o.pan = (float)mru(-0.7, 0.7); o.gain = 0.4f * vA; o.rev = 0.1f; play(x, t, o); }
      else if (ev.kind == W_LAP) { Buf x = ev_lapBuf(0); o.dist = (float)mru(0.2, 0.5); o.pan = (float)mru(-0.8, 0.8); o.gain = 0.28f * vA; o.rev = 0.1f; play(x, t, o); }
      else if (ev.kind == W_BUBBLE) { Buf x = ev_bubbleBuf(0); o.dist = (float)mru(0.1, 0.4); o.pan = (float)mru(-0.5, 0.5); o.gain = (float)mru(0.1, 0.3) * vA; o.rev = 0.1f; play(x, t, o); }
      else { Buf x = ev_bubbleBuf(0); o.dist = (float)mru(0.3, 0.6); o.pan = (float)mru(-0.8, 0.8); o.gain = (float)mru(0.15, 0.4) * vA; o.rev = 0.25f; play(x, t, o); }
      ev.nextT = t + mru(ev.per0, ev.per1);
    }
  }
  /* rain drops & canopy drips */
  if (weather.rain > 0.05) {
    const double rate = 4 + weather.rain * 30;
    double t = now + mru(0, 1 / rate);
    while (t < now + horizon) {
      arena_.reset(); SR = sr_; Buf x = ev_dripBuf(0);
      PlayO o; o.group = G_AIR; o.dist = (float)mru(0.05, 0.5); o.pan = (float)mru(-0.9, 0.9); o.gain = (float)(mru(0.1, 0.4) * weather.rain) * fP_; o.rev = 0.1f;
      play(x, t, o);
      t += mru(0.3, 1.5) / rate * 2;
    }
  }
  if (weather.drip > 0.05 && arng_() < weather.drip * 0.5) {
    arena_.reset(); SR = sr_; Buf x = ev_dripBuf(0);
    PlayO o; o.group = G_AIR; o.dist = (float)mru(0.05, 0.4); o.pan = (float)mru(-0.9, 0.9); o.gain = (float)mru(0.1, 0.35) * fP_; o.rev = 0.2f;
    play(x, now + mru(0, horizon), o);
  }
}
void Engine::scheduleEarth(double now, double horizon) {
  if (!nEev_) return;
  /* a held hour would hold the geysers too, so their clock also runs on the minutes spent standing here */
  const double hm = std::fmod(hourMin_ + now / 60, 1440);
  const float vA = fP_;
  for (int i = 0; i < nEev_; i++) {
    auto& ev = eev_[i];
    if (ev.kind == 0) {
      const auto& gy = geo_->gy[ev.gy];
      const double d = std::fmod(hm - ev.nextH + 1440, 1440);
      if (d < 20) {
        float dur = (float)ru2(grng_, gy.dur0, gy.dur1); if (dur > 24) dur = 24; if (dur < 6) dur = 6;
        arena_.reset(); SR = sr_; Buf x = ev_geyserBuf(dur);
        PlayO o; o.group = G_AIR; o.dist = (float)mru(0.2, 0.45); o.pan = (float)mru(-0.7, 0.7); o.gain = 0.9f * vA; o.rev = 0.2f;
        play(x, now + mru(0.1, 0.5), o);
      }
      if (d < 720) ev.nextH = (float)std::fmod(ev.nextH + ru2(grng_, gy.per0, gy.per1), 1440);
      continue;
    }
    if (ev.nextT < now - 1) ev.nextT = now + mru(0, 1);
    while (ev.nextT < now + horizon) {
      const double t = ev.nextT; PlayO o; o.group = G_AIR; arena_.reset(); SR = sr_;
      if (ev.kind == 1) { Buf x = ev_mudBuf(0); o.dist = (float)mru(0.15, 0.5); o.pan = (float)mru(-0.8, 0.8); o.gain = (float)mru(0.3, 0.7) * vA; o.rev = 0.15f; play(x, t, o); }
      else { Buf x = ev_boilBuf(0); o.dist = (float)mru(0.15, 0.45); o.pan = (float)mru(-0.7, 0.7); o.gain = (float)mru(0.15, 0.4) * vA; o.rev = 0.12f; play(x, t, o); }
      ev.nextT = t + mru(ev.per0, ev.per1);
    }
  }
}

/* --------------------------------------------------------------- agents -- */
/* index.html: castWorld + buildCast, with its site gating and the density rank */
void Engine::buildCast() {
  nAg_ = 0; agStart_ = 0;
  arng_ = Mulberry{ mix32(keyh_, mix32(ID("cast"), (uint32_t)doy_)) };
  frng_ = Mulberry{ mix32(keyh_, mix32(ID("frogs"), (uint32_t)doy_)) }; frogsOn_ = true; frogsUntil_ = -1;
  uint32_t list[160]; int n = 0;
  auto add = [&](const uint32_t* ids) { if (ids) for (; *ids; ++ids) { if (n < 160) list[n++] = *ids; else { st_.castCut++; break; } } };
  const Str b = site.biome, realm = site.realm;
  const uint32_t rh = realm.h;
  /* the night sky's passage, put first so the density gate cuts it last */
  { Mulberry mr{ mix32(keyh_, mix32(ID("migration"), (uint32_t)doy_)) }; const num roll = mr();
    migrBig_ = roll < 0.55 ? 0.12f : roll < 0.85 ? 0.45f : roll < 0.96 ? 1 : 2.2f; MIGR.big = migrBig_; }
  const float alat = std::fabs((float)site.lat);
  if (alat >= 18 && alat <= 72) add(castList(str_("MIGRANTS"), realm));
  if (site.isle) add(castList(str_("WBASE"), b));
  else if (site.world) {
    if (rh == ID("ant")) { const uint32_t* a = castList(str_("ANTARCTIC"), b); add(a ? a : castList(str_("ANTARCTIC"), str_("ice"))); }
    else if (rh == ID("nearctic")) {   /* canada, alaska, mexico: the US casts travel */
      static const char* const M[][2] = { { "bor", "bor" }, { "tfor", "efor" }, { "toce", "pnw" }, { "steppe", "sage" }, { "des", "son" },
        { "sav", "chih" }, { "subtrop", "sepine" }, { "med", "cal" }, { "shore", "pcoast" } };
      bool done = false;
      for (auto& m : M) if (b == str_(m[0])) { add(castList(str_("CASTS"), str_(m[1]))); done = true; }
      if (!done) { add(castList(str_("WBASE"), b)); add(castList(str_("NEARCTIC_EXTRA"), b)); }
    } else {
      add(castList(str_("WBASE"), b));
      static const char* const R[][2] = { { "wpale", "WREALM.wpale" }, { "epale", "WREALM.epale" }, { "indo", "WREALM.indo" }, { "afro", "WREALM.afro" },
        { "austral", "WREALM.austral" }, { "nz", "WREALM.nz" }, { "mad", "WREALM.mad" }, { "neotropic", "WREALM.neotropic" } };
      for (auto& r : R) if (realm == str_(r[0])) { add(castList(str_(r[1]), str_("all"))); add(castList(str_(r[1]), b)); }
    }
  } else add(castList(str_("CASTS"), b));
  if (site.island) add(castList(str_("ISLAND"), str_("all")));
  if (site.world && site.elev >= 1400) add(castList(str_("MONTANE"), realm));
  const JsWater& w = site.water;
  const bool iceland = rec_.flags & SF_ICELAND, call = rec_.flags & SF_CALL;
  for (int k = 0; k < n; k++) {
    const uint32_t id = list[k];
    Sp& sp = SP_(Str(id)); if (!sp.d) continue;
    const SpDef& d = *sp.d;
    /* site gating */
    if (d.g == G_FROG && !(w.marsh || w.lake || w.stream || b.h == ID("flwet") || b.h == ID("trf"))) continue;
    if ((id == ID("loon") || id == ID("diver")) && !w.lake) continue;
    if ((id == ID("mallard") || id == ID("moorhen")) && !(w.marsh || w.lake)) continue;
    if ((id == ID("kingfisher") || id == ID("kajika")) && !(w.stream || w.lake)) continue;
    if ((id == ID("heron") || id == ID("greyheron")) && !(w.marsh || w.lake || w.stream) && b.h != ID("flwet")) continue;
    if (id == ID("snipe") && !w.marsh) continue;
    if (id == ID("train") && !site.town) continue;
    if ((id == ID("rooster") || id == ID("fardog") || id == ID("cattle")) && !site.farm) continue;
    if ((id == ID("churchbell") || id == ID("templebell")) && !site.town) continue;
    if (id == ID("muezzin") && !(site.town && call)) continue;
    if (id == ID("cowbells") && !(site.farm && site.elev >= 700)) continue;
    if ((id == ID("tropicbird") || id == ID("booby")) && alat > 32) continue;
    if ((id == ID("canyonwren") || id == ID("rockfall")) && !site.rocky) continue;
    if (id == ID("icewhine") && !w.lake) continue;
    if (id == ID("sandhill") && !(w.marsh || b.h == ID("flwet") || b.h == ID("tgrass"))) continue;
    if (iceland && (id == ID("crow_eu") || id == ID("wolf") || id == ID("nightcranes"))) continue;
    const int nn = (int)ri2(arng_, d.n0, d.n1);
    if (nAg_ + nn > MAXA) st_.castCut++;
    for (int q = 0; q < nn && nAg_ < MAXA; q++) {
      Agent& a = ag_[nAg_++]; a = Agent();
      a.sp = &sp; a.dist = (float)ru2(arng_, d.dist0, d.dist1); a.pan = (float)ru2(arng_, -0.9, 0.9); a.nextT = -1;
    }
    sp._refr = 0; sp._boutUntil = 0; sp._last = -1e9; sp._per = 0;
  }
  /* the density gate thins every kind alike: each agent's place within its own stem */
  int seen[G_COUNT] = { 0 }, at[G_COUNT] = { 0 };
  for (int i = 0; i < nAg_; i++) seen[ag_[i].sp->d->g]++;
  for (int i = 0; i < nAg_; i++) { const int g = ag_[i].sp->d->g; at[g]++; ag_[i].rank = (at[g] - 0.5f) / seen[g]; }
  st_.agents = nAg_;
}
void Engine::stepFrogs(double now) {
  if (frogsUntil_ < 0) frogsUntil_ = now + ru2(frng_, 20, 120);
  if (now < frogsUntil_) return;
  frogsOn_ = !frogsOn_;
  const num warm = clampf((float)((env_.tF - 45) / 35), 0, 1);
  frogsUntil_ = now + (frogsOn_ ? ru2(frng_, 20, 120) : ru2(frng_, 10, 60) * (1 - 0.5 * weather.rain) * (1 - 0.4 * warm));
}
/* the chorus clocks: katydids alternate, coneheads and tree crickets fall into step */
double Engine::phaseIn(Sp& sp, double t, double dur) {
  const KV* m = kvFind(tables().chorusLock, Str(sp.d->id));
  if (!m) return t;
  const double g0 = sp._gap.set ? sp._gap.a : sp.d->gap0, g1 = sp._gap.set ? sp._gap.b : sp.d->gap1;
  if (sp._last > -1e8 && sp._per > 0 && t - sp._last < sp._per * 8) {
    const double per = sp._per, half = m->v[0];
    const double k = std::ceil((t - sp._last) / per - half - 1e-6);
    t = sp._last + per * (k + half) + (half == 0 ? mru(0, 0.14) : 0);
  }
  sp._last = t; sp._per = dur + (g0 + g1) / 2;
  return t;
}
Buf Engine::render(Sp& sp, const Env& e, int* div) {
  for (;;) {
    arena_.reset(); SR = sr_ / sp.srDiv;
    Buf x = sp.gen(e);
    SR = sr_; *div = sp.srDiv;
    st_.phrases++;
    if (!arena_.overflow) return x;
    /* too long a phrase for the arena (a jet's whole pass): next time, and now, at half the rate */
    st_.overflows++;
    if (sp.srDiv >= 4) return Buf();
    sp.srDiv *= 2;
  }
}
/* countersinging (index.html: answer) */
void Engine::answer(Agent& ag, Buf x, int div, double ends, float fader) {
  Sp& sp = *ag.sp; const SpDef& d = *sp.d;
  if (d.cs < 0) return;
  const CsFam& fam = tables().cs[d.cs];
  const double now = this->now();
  const bool live = ag.boutK > 0 && ag.boutUntil > now;
  if (!live) ag.boutK = 0;
  if (weather.rain > 0.15 || weather.snow > 0.05 || gust_ > 0.7f) return;
  const int k = live ? ag.boutK : 0;
  if (!k && (sp._refr > now || sp._boutUntil > now)) return;
  const double g0 = sp._gap.set ? sp._gap.a : d.gap0, g1 = sp._gap.set ? sp._gap.b : d.gap1;
  if (arng_() >= fam.p * std::pow(fam.decay, k) * (0.35 + 0.85 * P.density)) {
    if (k) { if (arng_() < 0.14) ag.nextT += 3 * g1;
      sp._refr = now + ru2(arng_, fam.refr0, fam.refr1); sp._boutUntil = 0; ag.boutK = 0; }
    return;
  }
  /* the neighbour: a real second bird across the field, else one conjured farther off */
  if (!live) {
    ag.boutNb = -1;
    for (int i = 0; i < nAg_; i++) if (ag_[i].sp == &sp && &ag_[i] != &ag && (ag_[i].pan > 0) != (ag.pan > 0)) { ag.boutNb = i; break; }
    if (ag.boutNb < 0) { ag.ghostPan = (float)(-(ag.pan < 0 ? -1 : 1) * ru2(arng_, 0.35, 0.9));
      ag.ghostDist = (float)(ag.dist + ru2(arng_, 0.08, 0.3)); if (ag.ghostDist > 0.92f) ag.ghostDist = 0.92f; }
  }
  Agent* nb = ag.boutNb >= 0 ? &ag_[ag.boutNb] : nullptr;
  const float nbPan = nb ? nb->pan : ag.ghostPan, nbDist = nb ? nb->dist : ag.ghostDist;
  const double rt = ends + ru2(arng_, fam.lat0, fam.lat1) + 0.25 * (ag.dist + nbDist);
  const float detune = (float)(ru2(arng_, 20, 40) * (arng_() < 0.5 ? -1 : 1));
  (void)arng_();   /* (the site rolls here for whether to name the answer) */
  /* a different phrase is rendered afresh; a long chorus is never rendered twice */
  Buf y = x; int ydiv = div;
  if (arng_() >= fam.same && x.n < 4 * sr_) { Buf z = render(sp, env_, &ydiv); if (z.n) y = z; else return; }
  PlayO o; o.dist = nbDist; o.pan = (d.flags & SP_OMNI) ? 0 : nbPan; o.gain = fader * 0.85f; o.group = d.g; o.rev = d.rev;
  o.echo = d.flags & SP_ECHO; o.omni = d.flags & SP_OMNI; o.detune = detune; o.srDiv = ydiv;
  const double t = rt > this->now() + 0.05 ? rt : this->now() + 0.05;
  const double rdur = play(y, t, o);
  if (nb) nb->nextT = rt + rdur + ru2(arng_, g0, g1);
  const double until = rt + rdur + (fam.lat1 * 3 > 20 ? fam.lat1 * 3 : 20);
  ag.boutK = k + 1; ag.boutUntil = until; sp._boutUntil = until;
  if (k + 1 >= 5) { sp._refr = until + ru2(arng_, fam.refr0, fam.refr1); ag.boutK = 0; return; }
  ag.nextT = rt + rdur + ru2(arng_, fam.lat0, fam.lat1);   /* and the leader comes back in on the neighbour's tail */
}

/* ------------------------------------------------------------ scheduler -- */
/* index.html: tick(). the phrases render here, where the site sends them to
   its synth workers; the audio callback goes on playing meanwhile */
void Engine::tick(double now) {
  const Tables& T = tables();
  const double horizon = 0.7;
  st_.ticks++;
  computeEnv();
  if (plan_.doy != doy_) planWeather();
  stepWeather(); tideNow(); steerBed(now);
  scheduleWater(now, horizon); scheduleEarth(now, horizon);
  stepFrogs(now); dubTick(now, cfg_.dubHorizon);
  /* a render can take longer than the horizon. after each one, whatever is laid down ahead of the clock is topped up */
  auto refill = [&] { const double tn = this->now(); if (tn - now > 0.1) { scheduleWater(tn, horizon); scheduleEarth(tn, horizon); dubTick(tn, cfg_.dubHorizon); } };
  const Env& e = env_;
  if (weather.thunder && now > thunderNext_) {
    const bool far = arng_() < 0.75;
    arena_.reset(); SR = sr_; Buf x = ev_thunderBuf(far ? 1 : 0);
    PlayO o; o.group = G_AIR; o.dist = (float)(far ? mru(0.6, 0.85) : mru(0.2, 0.45)); o.pan = (float)mru(-0.6, 0.6);
    o.gain = (far ? 0.8f : 1.3f) * fP_; o.rev = 0.5f;
    play(x, now + mru(0.2, 2), o);
    thunderNext_ = now + mru(20, 70);
  }
  const float densGate = (float)P.density, cut = densGate + 0.15f;
  const char* kgs = rec_.kg ? T.kgStr[rec_.kg] : nullptr;
  const size_t kl = kgs ? std::strlen(kgs) : 0;
  const bool monsoon = kgs && (kgs[0] == 'A' || (kl > 1 && kgs[kl - 2] == 'w'));
  int renders = 0;
  if (nAg_) agStart_ = (agStart_ + 1) % nAg_;
  for (int q = 0; q < nAg_; q++) {
    Agent& ag = ag_[(q + agStart_) % nAg_];
    if (ag.rank > cut) continue;
    Sp& sp = *ag.sp; const SpDef& d = *sp.d; const uint32_t id = d.id;
    if (ag.nextT < 0) ag.nextT = now + ru2(arng_, 2, d.gap1 * 0.5 > 12 ? d.gap1 * 0.5 : 12);
    if (!(ag.nextT == ag.nextT)) ag.nextT = now + 2;
    if (ag.nextT < now - 4) ag.nextT = now + ru2(arng_, 0, 3);
    while (ag.nextT < now + horizon) {
      const double t = ag.nextT;
      num act = d.actfn ? d.actfn(e) : actSpec(d.A, e);
      if (d.g == G_FROG && !frogsOn_) act *= 0.08;   /* the hush, with a straggler */
      if (weather.rain > 0.15 && d.g == G_BIRD && id != ID("vthrush") && id != ID("pacwren")) {
        const num q2 = 1 - weather.rain * 1.6; act *= q2 > 0 ? q2 : 0; }
      if (weather.snow > 0.05 && d.g != G_AIR && d.g != G_HUMAN) act *= strIn(T.winterHardy, Str(id)) ? 0.65 : 0.25;
      if (inDoy(e.doy, 335, 50)) {   /* midwinter courting */
        if (id == ID("ghowl")) act = min_(1, act * 1.6);
        if (id == ID("wolf")) act = min_(1, act * 1.5);
      }
      if (id == ID("foghorn")) act *= weather.fog > 0.25 ? 1 : 0;
      if (tide_.on && tide_.amp >= 0.3f && strIn(T.waders, Str(id)))   /* the flats are the table */
        act *= 0.45 + 0.8 * (1 - tide_.h) / 2 + (tide_.rate < 0 ? 0.25 : 0);
      if (fullMoon_ && e.night > 0.3) {   /* moonlit nights carry more song */
        if (id == ID("mocker") || id == ID("nightingale") || id == ID("robin_eu")) act = min_(1, act * 1.8);
        if (id == ID("coyote") || id == ID("wolf") || id == ID("dingoes") || id == ID("jackals")) act = min_(1, act * 1.5);
      }
      if (monsoon) {
        if (d.g == G_BIRD && inDoy(e.doy, 120, 152)) act = min_(1, act * 1.5);
        if (d.g == G_FROG && (weather.rain > 0.1 || weather.drip > 0.1)) act = min_(1, act * 1.8);
      }
      act = min_(1, act * (0.35 + 0.85 * densGate));
      const double g0 = sp._gap.set ? sp._gap.a : d.gap0, g1 = sp._gap.set ? sp._gap.b : d.gap1;
      if (act > 0.02 && arng_() < act) {
        if (renders >= cfg_.maxRendersPerTick) break;   /* still due: it sings on the next tick */
        renders++;
        int div = 1;
        Buf x = render(sp, e, &div);
        if (cfg_.afterRender) cfg_.afterRender(cfg_.afterRenderArg);
        const double gg0 = sp._gap.set ? sp._gap.a : d.gap0, gg1 = sp._gap.set ? sp._gap.b : d.gap1;
        const double tnow = this->now();
        if (!x.n) { ag.nextT = tnow + ru2(arng_, gg0, gg1); refill(); continue; }
        double t1 = t > tnow + 0.05 ? t : tnow + 0.05;
        t1 = phaseIn(sp, t1, (double)x.n * div / sr_);
        PlayO o; o.dist = ag.dist; o.pan = (d.flags & SP_OMNI) ? 0 : ag.pan; o.gain = fP_; o.group = d.g; o.rev = d.rev;
        o.echo = d.flags & SP_ECHO; o.omni = d.flags & SP_OMNI; o.sky = d.flags & SP_SKY; o.srDiv = div;
        const double dur = play(x, t1, o);
        (void)arng_();   /* (the site rolls here for whether to name the voice) */
        ag.nextT = t1 + dur + ru2(arng_, gg0, gg1) * (0.7 + 1.6 * (1 - act));
        answer(ag, x, div, t1 + dur, fP_);
        refill();
      } else ag.nextT = t + (ru2(arng_, g0, g1) * 0.6 > 2 ? ru2(arng_, g0, g1) * 0.6 : 2);
    }
  }
}

/* ---------------------------------------------------------------- play -- */
/* index.html: play(). the phrase is copied out of the arena into the pool as
   16-bit, scaled to its own peak, and handed to the audio side */
float Engine::play(Buf x, double when, const PlayO& o) {
  if (!x.p || x.n < 2 || arena_.overflow) return 0;
  const float durS = (float)((double)x.n * o.srDiv / sr_);
  Voice* v = nullptr;
  for (Voice& c : v_) if (c.state.load(std::memory_order_acquire) == 0) { v = &c; break; }
  if (!v) { st_.dropped++; return durS; }
  /* first fit among the phrases still sounding */
  uint32_t at = 0; bool moved = true;
  while (moved) { moved = false;
    for (const Voice& c : v_) if (c.state.load(std::memory_order_acquire) && c.len && at < c.off + c.len && c.off < at + (uint32_t)x.n) { at = c.off + c.len; moved = true; } }
  if (at + (uint32_t)x.n > poolN_) { st_.dropped++; return durS; }
  float pk = 0; for (int i = 0; i < x.n; i++) { const float a = std::fabs(x.p[i]); if (a > pk) pk = a; }
  if (!(pk > 0) || !(pk < 1e6f)) return durS;
  int16_t* dst = pool_ + at; const float k = 32767.f / pk;
  for (int i = 0; i < x.n; i++) dst[i] = (int16_t)(x.p[i] * k);
  v->gen = dubGen_; v->data = dst; v->n = x.n; v->off = at; v->len = (uint32_t)x.n; v->dest = o.dest;
  v->pos = 0; v->z1 = v->z2 = 0; v->scale = pk / 32767.f;
  const float dist = o.dist, fog = o.fog >= 0 ? o.fog : (float)weather.fog;
  /* a voice high overhead has no room around it; only the air thins it */
  float fc = o.sky ? 14000 - 6000 * dist : 11000 * powf(2, -dist * 3.1f);
  fc *= 1 - 0.45f * fog;
  const float amp = o.gain * powf(1 - 0.82f * dist, 1.5f);
  v->step = powf(2, (o.detune + (float)mru(-4, 4)) / 1200) / o.srDiv;
  if (o.dest) { v->lp = BQ(); v->gl = o.gain; v->gr = o.gain; v->wet = v->echo = v->dub = 0; }
  else {
    bqLP(v->lp, fc > 300 ? fc : 300, 0.4f, sr_);
    const float pan = o.omni ? 0 : o.pan * (1 - 0.45f * dist), xx = (clampf(pan, -1, 1) + 1) * 0.25f * PI_F;
    v->gl = amp * cosf(xx); v->gr = amp * sinf(xx);
    v->wet = o.sky ? 0.03f : o.rev + 0.55f * dist;
    v->echo = o.echo ? 0.5f : 0;
    v->dub = dub_.on ? dub_.eat[o.group] : 0;
  }
  const double tn = now(); if (when < tn) when = tn;
  v->start = (uint32_t)(uint64_t)(when * sr_);
  v->state.store(1, std::memory_order_release);   /* published: everything above is written before this, and from here it belongs to process() */
  return durS;
}

/* ================================================================= dub == */
/* index.html: the dub. the scheduling half lives here, the tape loop below */
static float dubRoot(uint32_t keyh) {   /* the place has a key */
  float hz = 55 * powf(2, (keyh % 12) / 12.f);
  while (hz > 62) hz /= 2; while (hz < 38) hz *= 2;
  return hz;
}
void Engine::pushGate(double t, float target) {
  const uint32_t w = gateW_; if (((w + 1) % NGATE) == gateR_) return;
  gate_[w].t = (uint32_t)(uint64_t)(t * sr_); gate_[w].target = target; gate_[w].gen = dubGen_; gateW_ = (w + 1) % NGATE;
}
void Engine::startDub() {
  dub_.on = true;
  drng_ = Mulberry{ mix32(keyh_, mix32(ID("dub"), (uint32_t)doy_)) };
  dub_.bpm = 66 + (float)std::floor(drng_() * 12);
  dub_.beat = 0; dub_.nextT = now() + 0.3; dub_.state = 0;
  dubDrift(true);
  dub_.mixT = 0.55f * 0.85f;
}
/* the gate queue's read end and the throw belong to the audio side: it is told, and does the dropping itself */
void Engine::stopDub() { dub_.on = false; dub_.mixT = 0; dubGen_ = dubGen_ + 1; }
void Engine::dubDrift(bool first) {
  const Tables& T = tables(); Mulberry& r = drng_;
  if (!first && r() < 0.55) dub_.state = (int)(r() * 4);
  const Str st = str_(STATES[dub_.state]);
  const KV* S = kvFind(T.dubState, st); const KV* E = kvFind(T.dubEat, st);
  dub_.fb = S->v[0] * (float)ru2(r, 0.92, 1.06);
  dub_.lpf = S->v[1] * (float)ru2(r, 0.85, 1.15);
  for (int i = 0; i < 6; i++) dub_.eat[i] = E->v[i];
  dub_.longThrow = kv(T.dubLong, st, 0, 0.1f);
  dub_.throwLevel = S->v[2]; dub_.chordProb = S->v[3]; dub_.chordEvery = (int)S->v[4]; dub_.chordSoft = S->v[5] > 0; dub_.subLevel = S->v[6];
  if (r() < 0.4) { static const float A[3] = { 0.75f, 0.5f, 1 }, B[3] = { 1.5f, 1, 0.75f }; dub_.divA = A[(int)(r() * 3)]; dub_.divB = B[(int)(r() * 3)]; }
  if (r() < 0.35) dub_.voicing = (int)(r() * T.nVoicings);
  bool any = false;
  for (float& p : dub_.pattern) { p = r() < S->v[7] ? (r() < 0.35 ? 0.6f : 1) : 0; if (p > 0) any = true; }   /* some throws are accents */
  if (!any) dub_.pattern[(int)(r() * 8)] = 1;
  dub_.stateBeats = 32 + (int)(r() * 10) * 8;
  dub_.fbA = dub_.fb; dub_.fbB = dub_.fb * 0.7f; dub_.lpT = dub_.lpf;
  const float spb = 60 / dub_.bpm;
  dub_.dAT = spb * dub_.divA * sr_; dub_.dBT = spb * dub_.divB * sr_;
}
void Engine::chordStab(double t) {
  const Tables& T = tables();
  const float root = dubRoot(keyh_) * 2; const float* v = T.dubVoicings[dub_.voicing];
  const float dur = (float)(dub_.chordSoft ? mru(0.9, 1.4) : mru(0.35, 0.6));
  arena_.reset(); SR = sr_;
  Buf x = f32_(dur * sr_); const int nn = x.n;
  for (int s = 1; s <= (int)v[0]; s++) for (float det : { -0.0012f, 0.0014f }) {
    const float f = root * powf(2, v[s] / 12) * (1 + det); double ph = mru(0, 6.28); const double w = 2 * PI_ * f / sr_;
    for (int i = 0; i < nn; i++) { ph += w; const float p = (float)std::fmod(ph, 2 * PI_); x.p[i] += sinf(p) + 0.4f * sinf(2 * p) + 0.12f * sinf(3 * p); }
  }
  for (int pass = 0; pass < 2; pass++) { const float a = expf(-2 * PI_F * dub_.lpf * 0.8f / sr_); float y = 0;
    for (int i = 0; i < nn; i++) { y = a * y + (1 - a) * x.p[i]; x.p[i] = y; } }
  const float atk = dub_.chordSoft ? 0.12f : 0.006f;
  for (int i = 0; i < nn; i++) { const float tt = i / sr_; x.p[i] *= (tt / atk < 1 ? tt / atk : 1) * expf(-tt / (dur * 0.45f)); }
  float pk = 0; for (int i = 0; i < nn; i++) if (std::fabs(x.p[i]) > pk) pk = std::fabs(x.p[i]);
  if (pk > 0) for (int i = 0; i < nn; i++) x.p[i] /= pk;
  PlayO o; o.dest = 1; o.gain = (float)mru(0.3, 0.5);
  play(x, t, o);
}
void Engine::subPulse(double t, float amt) {
  const float f = dubRoot(keyh_);
  arena_.reset(); SR = sr_;
  Buf x = f32_(0.4 * sr_); float ph = 0; const float w = 2 * PI_F * f / sr_;
  for (int i = 0; i < x.n; i++) { const float tt = i / sr_; ph += w;
    x.p[i] = (sinf(ph) + 0.15f * sinf(2 * ph)) * (tt / 0.02f < 1 ? tt / 0.02f : 1) * expf(-tt / 0.14f); }
  PlayO o; o.dest = 2; o.gain = 0.5f * amt * dub_.subLevel;
  play(x, t, o);
}
void Engine::dubTick(double now, double horizon) {
  if (!dub_.on) return;
  const double spb = 60 / dub_.bpm;
  if (dub_.nextT < now - 1) dub_.nextT = now + 0.1;
  if (dub_.nextT < now) st_.dubLate++;   /* a beat that should already have sounded */
  while (dub_.nextT < now + horizon) {
    const double t = dub_.nextT; const int b = dub_.beat;
    if (b % 4 == 0) {   /* a hand on the filter, once a bar */
      dub_.walk = clampf(dub_.walk + (float)((drng_() - 0.5) * 0.5), -1, 1);
      dub_.walkHp = clampf(dub_.walkHp + (float)((drng_() - 0.5) * 0.4), -1, 1);
      dub_.lpT = dub_.lpf * (1 + 0.4f * dub_.walk); dub_.hpT = 290 * (1 + 0.35f * dub_.walkHp);
    }
    const bool whole = drng_() < dub_.longThrow / 4;   /* now and then a whole phrase goes into the echo */
    for (int e = 0; e < 2; e++) pushGate(t + e * spb / 2, dub_.throwLevel * (whole ? 1 : dub_.pattern[(b * 2 + e) % 8]));
    if (b % dub_.chordEvery == 2 && drng_() < dub_.chordProb) chordStab(t);
    if (b % 4 == 0) subPulse(t, 1);
    else if (b % 4 == 2 && drng_() < 0.3) subPulse(t + spb * 0.5, 0.55f);
    if (b > 0 && b % dub_.stateBeats == 0) dubDrift(false);
    dub_.beat++; dub_.nextT += spb;
  }
}

/* =============================================================== audio == */
/* the convolver's stand-in. the site's impulse response is decaying, low-passed
   stereo noise (makeIR): dense from the first millisecond, one decay time, one
   colour. so: four allpass diffusers a side into an eight-line householder FDN
   with the family's t60, one lowpass on the way out, and an output gain measured
   so that it returns the same energy web audio's normalised convolver would */
void Engine::reverbSet(int family) {
  const Tables& T = tables();
  static const char* const F[5] = { "forest", "open", "canyon", "beach", "snow" };
  const KV* s = kvFind(T.irSpec, str_(F[family < 0 || family > 4 ? 1 : family]));
  const float t60 = s->v[0], lp = s->v[1];
  for (int i = 0; i < NFDN; i++) fdnG_[i] = powf(10, -3.f * fdnN_[i] / (t60 * sr_));
  revA_ = expf(-2 * PI_F * lp / sr_);
  revOutT_ = revGain_[family < 0 || family > 4 ? 1 : family];
}
void Engine::reverbRun(const float* inL, const float* inR, float* outL, float* outR, int n) {
  for (int i = 0; i < n; i++) {
    float x[2] = { inL[i], inR[i] };
    for (int c = 0; c < 2; c++) for (int a = 0; a < 4; a++) {
      float* b = ap_[c][a]; int& w = apW_[c][a];
      const float d = b[w], v = x[c] + 0.6f * d; b[w] = v; x[c] = d - 0.6f * v;
      if (++w >= apN_[c][a]) w = 0;
    }
    float o[NFDN], s = 0;
    for (int k = 0; k < NFDN; k++) { o[k] = fdn_[k][fdnW_[k]]; s += o[k]; }
    s *= 2.f / NFDN;
    float l = 0, r = 0;
    for (int k = 0; k < NFDN; k++) {
      fdn_[k][fdnW_[k]] = x[k & 1] + fdnG_[k] * (o[k] - s);
      if (++fdnW_[k] >= fdnN_[k]) fdnW_[k] = 0;
      if (k & 1) r += (k & 2) ? o[k] : -o[k]; else l += (k & 2) ? o[k] : -o[k];
    }
    revLp_[0] = revA_ * revLp_[0] + (1 - revA_) * l; revLp_[1] = revA_ * revLp_[1] + (1 - revA_) * r;
    revOut_ += (revOutT_ - revOut_) * 0.0005f;
    outL[i] = revLp_[0] * revOut_; outR[i] = revLp_[1] * revOut_;
  }
}
/* the spring: each round trip of the coil comes back as a downward chirp, softer
   and more smeared each time. a loop of stretched allpasses does the smearing */
void Engine::springRun(const float* inL, const float* inR, float* outL, float* outR, int n) {
  const float a = 0.62f, lpA_ = expf(-2 * PI_F * 4200 / sr_);
  for (int i = 0; i < n; i++) for (int c = 0; c < 2; c++) {
    float x = c ? inR[i] : inL[i];
    auto sap = [&](int j, float in) { float* st = spAp_[c][j]; int& w = spApW_[c][j];
      const float d = st[w], v = in - a * d; st[w] = v; if (++w >= 8) w = 0; return a * v + d; };
    for (int j = 0; j < 16; j++) x = sap(j, x);
    float* line = spLine_[c]; int& w = spW_[c];
    const float d = line[w];
    float fb = d; for (int j = 16; j < 24; j++) fb = sap(j, fb);
    spLp_[c] = lpA_ * spLp_[c] + (1 - lpA_) * fb;
    line[w] = x + 0.78f * spLp_[c]; if (++w >= spN_[c]) w = 0;
    (c ? outR : outL)[i] = d * spOut_;
  }
}
/* measure both stand-ins once, at start, against what the convolver would return */
void Engine::calibrate() {
  float il[MAXBLK], ir[MAXBLK], ol[MAXBLK], orr[MAXBLK];
  const Tables& T = tables();
  static const char* const F[5] = { "forest", "open", "canyon", "beach", "snow" };
  auto clear = [&] { for (int k = 0; k < NFDN; k++) { std::memset(fdn_[k], 0, sizeof(float) * (size_t)fdnN_[k]); fdnW_[k] = 0; }
    for (int c = 0; c < 2; c++) for (int a2 = 0; a2 < 4; a2++) { std::memset(ap_[c][a2], 0, sizeof(float) * (size_t)apN_[c][a2]); apW_[c][a2] = 0; }
    revLp_[0] = revLp_[1] = 0; };
  for (int f = 0; f < 5; f++) {
    const KV* s = kvFind(T.irSpec, str_(F[f]));
    const float t60 = s->v[0], len = t60 * 1.4f < 3 ? t60 * 1.4f : 3;
    clear(); revGain_[f] = 1; reverbSet(f); revOut_ = revOutT_ = 1;
    double E = 0; const int total = (int)(len * sr_);
    for (int done = 0; done < total; done += MAXBLK) {
      std::memset(il, 0, sizeof il); std::memset(ir, 0, sizeof ir); if (!done) { il[0] = 1; ir[0] = 1; }
      reverbRun(il, ir, ol, orr, MAXBLK);
      for (int i = 0; i < MAXBLK; i++) E += (double)ol[i] * ol[i] + (double)orr[i] * orr[i];
    }
    /* web audio normalises an impulse response to 0.00125 (at 44.1k) over its rms: a gain of that times sqrt(length) */
    const float target = 0.00125f * (44100 / sr_) * sqrtf(len * sr_);
    revGain_[f] = target / sqrtf((float)(E / 2) + 1e-20f);
  }
  clear();
  { spOut_ = 1; double E = 0; const int total = (int)(1.6f * sr_);
    for (int done = 0; done < total; done += MAXBLK) {
      std::memset(il, 0, sizeof il); std::memset(ir, 0, sizeof ir); if (!done) { il[0] = 1; ir[0] = 1; }
      springRun(il, ir, ol, orr, MAXBLK);
      for (int i = 0; i < MAXBLK; i++) E += (double)ol[i] * ol[i] + (double)orr[i] * orr[i];
    }
    spOut_ = 0.00125f * (44100 / sr_) * sqrtf(1.6f * sr_) / sqrtf((float)(E / 2) + 1e-20f);
    for (int c = 0; c < 2; c++) { std::memset(spLine_[c], 0, sizeof(float) * (size_t)spN_[c]); spW_[c] = 0; spLp_[c] = 0;
      for (int j = 0; j < 24; j++) { std::memset(spAp_[c][j], 0, sizeof spAp_[c][j]); spApW_[c][j] = 0; } }
  }
}
void Engine::resetAudioState() {
  for (int c = 0; c < 2; c++) { std::memset(echoBuf_[c], 0, sizeof(float) * (size_t)echoN_); echoLp_[c] = 0; revLp_[c] = 0; spLp_[c] = 0;
    std::memset(spLine_[c], 0, sizeof(float) * (size_t)spN_[c]); std::memset(spAp_[c], 0, sizeof spAp_[c]);
    for (int a = 0; a < 4; a++) std::memset(ap_[c][a], 0, sizeof(float) * (size_t)apN_[c][a]);
    for (int l = 0; l < 2; l++) std::memset(dub_.line[l][c], 0, sizeof(float) * (size_t)dub_.lineN);
    dub_.lastA[c] = dub_.lastB[c] = 0; }
  for (int k = 0; k < NFDN; k++) std::memset(fdn_[k], 0, sizeof(float) * (size_t)fdnN_[k]);
  std::memset(dub_.z, 0, sizeof dub_.z); dub_.throwG = 0; dub_.duck = 1.5f; dub_.duckPh = -1;
  if (!(dub_.dA == dub_.dA)) dub_.dA = dub_.dAT; if (!(dub_.dB == dub_.dB)) dub_.dB = dub_.dBT;
  if (!(dub_.lpF > 20 && dub_.lpF < 20000)) dub_.lpF = dub_.lpT = 1250; if (!(dub_.hpF > 20 && dub_.hpF < 20000)) dub_.hpF = dub_.hpT = 290;
  if (!(dub_.mixG == dub_.mixG)) dub_.mixG = 0;
  for (Tap& t : tap_) { std::memset(t.z, 0, sizeof t.z); if (!(t.g == t.g)) t.g = 0; }
  if (!(echoD_ == echoD_)) echoD_ = echoDT_;
  if (!(revOut_ == revOut_)) revOut_ = revOutT_;
  compEnv_ = 0; compG_ = 1;
  for (Voice& v : v_) if (v.state.load(std::memory_order_acquire) == 1) v.state.store(2, std::memory_order_release);
}
static inline float tanhish(float x) { x = clampf(x, -3, 3); const float x2 = x * x; return x * (27 + x2) / (27 + 9 * x2); }

/* the tape loop (index.html: buildDub): throw gate -> two lowpasses -> highpass ->
   saturation -> two wobbling delays feeding back; the spring on the way out */
void Engine::dubRun(float* dubL, float* dubR, const float* stab, const float* sub, float* sumL, float* sumR, float* wetL, float* wetR, int n) {
  Dub& d = dub_;
  const float kThrow = 1 - expf(-1 / (0.03f * sr_)), kSlow = 1 - expf(-n / (2.0f * sr_)), kMix = 1 - expf(-n / ((d.mixT > d.mixG ? 2.5f : 1.8f) * sr_));
  d.mixG += (d.mixT - d.mixG) * kMix;
  d.lpF += (d.lpT - d.lpF) * kSlow; d.hpF += (d.hpT - d.hpF) * kSlow;
  bqLP(d.lp, d.lpF, 0.6f, sr_); bqLP(d.lp2, d.lpF * 1.4f, 0.4f, sr_); bqHP(d.hp, d.hpF, 1, sr_);
  const float kA = 1 - expf(-1 / (0.6f * sr_)), kB = 1 - expf(-1 / (0.8f * sr_));
  static const float RATE[4] = { 0.29f, 0.21f, 6.8f, 7.6f }, DEPTH[4] = { 0.0035f, 0.005f, 0.0006f, 0.0005f };
  float echoL[MAXBLK], echoR[MAXBLK], spInL[MAXBLK], spInR[MAXBLK], spL[MAXBLK], spR[MAXBLK];
  const int N = d.lineN;
  /* tape wow, and its flutter: at most 7.6 Hz, so the four sines are taken at the two ends of the block and a line drawn between
     (at 64 samples the line is within a hundredth of a sample of the curve) */
  auto wob = [&](int a, int b) { return sr_ * (DEPTH[a] * sinf((float)d.lfo[a]) + DEPTH[b] * sinf((float)d.lfo[b])); };
  const float mA0 = wob(0, 2), mB0 = wob(1, 3);
  for (int l = 0; l < 4; l++) { d.lfo[l] += n * (2 * PI_ * RATE[l] / sr_); if (d.lfo[l] > 2 * PI_) d.lfo[l] -= 2 * PI_; }
  const float mAs = (wob(0, 2) - mA0) / n, mBs = (wob(1, 3) - mB0) / n;
  const float kDuck = 1 - expf(-1 / (0.13f * sr_)), duckEnd = sr_;
  for (int i = 0; i < n; i++) {
    d.throwG += (d.throwT - d.throwG) * kThrow;
    d.dA += (d.dAT - d.dA) * kA; d.dB += (d.dBT - d.dB) * kB;
    const float tA = d.dA + mA0 + mAs * (i + 1);
    const float tB = d.dB + mB0 + mBs * (i + 1);
    float a[2], b[2];
    for (int c = 0; c < 2; c++) {
      const float in = (c ? dubR[i] : dubL[i]) * d.throwG + stab[i];
      float y = in + d.fbA * d.lastA[c] + d.fbB * d.lastB[c];
      y = bqRun(d.lp, y, d.z[0][c][0], d.z[0][c][1]);
      y = bqRun(d.lp2, y, d.z[1][c][0], d.z[1][c][1]);
      y = bqRun(d.hp, y, d.z[2][c][0], d.z[2][c][1]);
      y = tanhish(1.7f * y) / 1.7f;   /* unity small-signal slope, or the loop self-oscillates */
      d.line[0][c][d.w] = y; d.line[1][c][d.w] = y;
      auto rd = [&](const float* line, float del) { del = clampf(del, 2, (float)(N - 2)); float p = d.w - del; if (p < 0) p += N;
        const int ip = (int)p; const float fr = p - ip; const int ip2 = ip + 1 >= N ? 0 : ip + 1; return line[ip] + (line[ip2] - line[ip]) * fr; };
      a[c] = rd(d.line[0][c], tA); b[c] = rd(d.line[1][c], tB);
      d.lastA[c] = a[c]; d.lastB[c] = b[c];
    }
    if (++d.w >= N) d.w = 0;
    /* the echo bed breathes under the sub: 1.5 -> 1.0 in 35 ms, then back */
    if (d.duckPh >= 0) { const float tt = d.duckPh / sr_;
      if (tt < 0.035f) d.duck = 1.5f - 0.5f * tt / 0.035f; else if (tt < 0.06f) d.duck = 1.0f; else d.duck += (1.5f - d.duck) * kDuck;
      if (++d.duckPh > (int)duckEnd) { d.duckPh = -1; d.duck = 1.5f; } }
    /* dA sits at pan -0.32, dB at +0.34 */
    const float eL = (a[0] + a[1] * 0.4818f + b[0] * 0.8607f) * d.duck, eR = (a[1] * 0.8763f + b[1] + b[0] * 0.5090f) * d.duck;
    const float dry = stab[i] * 0.16f;
    echoL[i] = eL + dry; echoR[i] = eR + dry;
    spInL[i] = 0.32f * (eL + dry); spInR[i] = 0.32f * (eR + dry);
  }
  springRun(spInL, spInR, spL, spR, n);
  for (int i = 0; i < n; i++) {
    const float l = (echoL[i] + spL[i] + sub[i]) * d.mixG, r = (echoR[i] + spR[i] + sub[i]) * d.mixG;
    sumL[i] += l; sumR[i] += r; wetL[i] += 0.22f * l; wetR[i] += 0.22f * r;
  }
}

void Engine::process(float* outL, float* outR, int total) {
  if (!ok_ || resetReq_.load(std::memory_order_acquire)) {   /* no memory, or the main loop has lines to clear: silence, and the clock goes on */
    for (int i = 0; i < total; i++) outL[i] = outR[i] = 0;
    if (ok_) samples_ = samples_ + (uint32_t)total;
    return; }
  float sumL[MAXBLK], sumR[MAXBLK], wetL[MAXBLK], wetR[MAXBLK], ecL[MAXBLK], ecR[MAXBLK], dbL[MAXBLK], dbR[MAXBLK], stab[MAXBLK], sub[MAXBLK];
  float rvL[MAXBLK], rvR[MAXBLK];
  for (int done = 0; done < total;) {
    const int n = total - done < MAXBLK ? total - done : MAXBLK;
    const uint32_t t0 = samples_;
    std::memset(sumL, 0, sizeof(float) * n); std::memset(sumR, 0, sizeof(float) * n);
    std::memset(wetL, 0, sizeof(float) * n); std::memset(wetR, 0, sizeof(float) * n);
    std::memset(ecL, 0, sizeof(float) * n); std::memset(ecR, 0, sizeof(float) * n);
    std::memset(dbL, 0, sizeof(float) * n); std::memset(dbR, 0, sizeof(float) * n);
    std::memset(stab, 0, sizeof(float) * n); std::memset(sub, 0, sizeof(float) * n);
    const uint32_t gen = dubGen_;
    if (gen != dubGenSeen_) { dubGenSeen_ = gen; dub_.throwT = 0; }   /* the dub was stopped: the throw closes */
    while (gateR_ != gateW_ && (gate_[gateR_].gen != gen || (int32_t)(gate_[gateR_].t - t0) <= 0)) {
      if (gate_[gateR_].gen == gen) dub_.throwT = gate_[gateR_].target;   /* (what a stopped run left queued is passed over) */
      gateR_ = (gateR_ + 1) % NGATE; }
    /* ---- the voices: buffer -> distance lowpass -> gain -> pan -> dry / reverb / echo / dub sends */
    for (Voice& v : v_) {
      if (v.state.load(std::memory_order_acquire) != 1) continue;
      if (v.dest && v.gen != gen && v.pos == 0) { v.state.store(2, std::memory_order_release); continue; }   /* a stab or pulse of a stopped run, not yet begun */
      const int32_t d = (int32_t)(v.start - t0);
      if (d >= n) continue;
      int i = d > 0 ? d : 0;
      if (v.dest == 2 && v.pos == 0) dub_.duckPh = 0;
      const int last = v.n - 1; const BQ c = v.lp; float z1 = v.z1, z2 = v.z2; double pos = v.pos; const float step = v.step;
      const bool anyEcho = v.echo > 0, anyDub = v.dub > 0;
      for (; i < n; i++) {
        const int ip = (int)pos;
        if (ip >= last) { v.state.store(2, std::memory_order_release); break; }
        const float fr = (float)(pos - ip), s0 = v.data[ip], s = (s0 + (v.data[ip + 1] - s0) * fr) * v.scale;
        pos += step;
        const float y = c.b0 * s + z1; z1 = c.b1 * s - c.a1 * y + z2; z2 = c.b2 * s - c.a2 * y;
        if (v.dest == 0) {
          const float l = y * v.gl, r = y * v.gr;
          sumL[i] += 0.85f * l; sumR[i] += 0.85f * r; wetL[i] += v.wet * l; wetR[i] += v.wet * r;
          if (anyEcho) { ecL[i] += v.echo * l; ecR[i] += v.echo * r; }
          if (anyDub) { dbL[i] += v.dub * l; dbR[i] += v.dub * r; }
        } else if (v.dest == 1) stab[i] += y * v.gl;
        else sub[i] += y * v.gl;
      }
      v.pos = pos; v.z1 = z1; v.z2 = z2;
    }
    /* ---- the bed: one noise source through parallel taps, hung to either side of the head */
    {
      const float kg = 1 - expf(-n / (0.4f * sr_));
      for (Tap& t : tap_) { t.g += (t.gT - t.g) * kg;
        if (std::fabs(t.fT - t.f) > 0.5f) { t.f += (t.fT - t.f) * kg; bqBP(t.c, t.f, t.q, sr_); } }
      for (int i = 0; i < n; i++) {
        float nzv[2];
        for (int c = 0; c < 2; c++) { uint32_t x = nz_[c]; x ^= x << 13; x ^= x >> 17; x ^= x << 5; nz_[c] = x; nzv[c] = (int32_t)x * (1.0f / 2147483648.0f); }
        float d0 = 0, d1 = 0, w0 = 0, w1 = 0;
        for (Tap& t : tap_) {
          if (t.g < 1e-6f && t.gT < 1e-6f) continue;
          const float y0 = bqRun(t.c, nzv[0], t.z[0][0], t.z[0][1]) * t.g, y1 = bqRun(t.c, nzv[1], t.z[1][0], t.z[1][1]) * t.g;
          d0 += y0; d1 += y1; if (t.wet) { w0 += y0; w1 += y1; }
        }
        sumL[i] += 0.85f * (0.9945f * d0 + 0.1045f * d1); sumR[i] += 0.85f * (0.1045f * d0 + 0.9945f * d1);
        wetL[i] += 0.15f * (0.9945f * w0 + 0.1045f * w1); wetR[i] += 0.15f * (0.1045f * w0 + 0.9945f * w1);
      }
    }
    /* ---- the dub */
    if (dub_.on || dub_.mixG > 1e-4f) dubRun(dbL, dbR, stab, sub, sumL, sumR, wetL, wetR, n);
    /* ---- the discrete echo (canyons, lake loons): 1.1 / 1.5 s, 0.3 back through a 2.1 kHz lowpass */
    {
      const float a = expf(-2 * PI_F * 2100 / sr_);
      const float kE = 1 - expf(-1 / (0.5f * sr_));
      for (int i = 0; i < n; i++) {
        echoD_ += (echoDT_ - echoD_) * kE;
        float p = echoW_ - echoD_; if (p < 0) p += echoN_;
        const int ip = (int)p, ip2 = ip + 1 >= echoN_ ? 0 : ip + 1; const float fr = p - ip;
        const float in[2] = { ecL[i], ecR[i] }; float out[2];
        for (int c = 0; c < 2; c++) {
          const float d = echoBuf_[c][ip] + (echoBuf_[c][ip2] - echoBuf_[c][ip]) * fr;
          echoLp_[c] = a * echoLp_[c] + (1 - a) * d;
          echoBuf_[c][echoW_] = in[c] + 0.3f * echoLp_[c];
          out[c] = 0.35f * echoLp_[c];
        }
        if (++echoW_ >= echoN_) echoW_ = 0;
        sumL[i] += out[0]; sumR[i] += out[1];
      }
    }
    /* ---- the room */
    for (int i = 0; i < n; i++) { wetL[i] *= wetGain_; wetR[i] *= wetGain_; }
    reverbRun(wetL, wetR, rvL, rvR, n);
    /* ---- the compressor that only guards (-18 dB, 2.5:1, soft knee, 12 / 250 ms), then the master */
    const float vIn = ctlIn_.volume; const float vol = (vIn == vIn ? clampf(vIn, 0, 1) : 0) * 0.9f;
    for (int i = 0; i < n; i += 16) {
      const int m = n - i < 16 ? n - i : 16;
      float pk = 0, chk = 0;
      for (int k = 0; k < m; k++) { sumL[i + k] += rvL[i + k]; sumR[i + k] += rvR[i + k]; chk += sumL[i + k] + sumR[i + k];
        const float a = std::fabs(sumL[i + k]), b = std::fabs(sumR[i + k]); if (a > pk) pk = a; if (b > pk) pk = b; }
      if (!(chk == chk) || !(pk < 64.f)) {
        /* something in a feedback path has gone to infinity or not-a-number. it would never come back by
           itself. clearing 2 MB of lines is too long a job for an interrupt: the main loop is asked to
           (service()), and there is silence until it has */
        resetReq_.store(true, std::memory_order_release); st_.resets++;
        for (int k = done; k < total; k++) outL[k] = outR[k] = 0;
        samples_ = t0 + (uint32_t)(total - done);
        return;
      }
      const float L = 20 * log10f(pk + 1e-9f), over = L + 18;
      const float gr = over <= 0 ? 0 : over < 30 ? (1 / 2.5f - 1) * over * over / 60 : (1 / 2.5f - 1) * (over - 15);
      const float tc = gr < compEnv_ ? 0.012f : 0.25f;
      compEnv_ += (gr - compEnv_) * (1 - expf(-m / (tc * sr_)));
      const float g1 = powf(10, compEnv_ / 20) * makeup_, g0 = compG_;
      for (int k = 0; k < m; k++) {
        const float g = (g0 + (g1 - g0) * (k + 1) / m) * vol;
        float l = sumL[i + k] * g, r = sumR[i + k] * g;
        /* the last word: above 0.85 the output bends, and it can never pass 0.98 of full scale */
        if (l > 0.85f) l = 0.85f + 0.13f * tanhish((l - 0.85f) / 0.13f); else if (l < -0.85f) l = -0.85f + 0.13f * tanhish((l + 0.85f) / 0.13f);
        if (r > 0.85f) r = 0.85f + 0.13f * tanhish((r - 0.85f) / 0.13f); else if (r < -0.85f) r = -0.85f + 0.13f * tanhish((r + 0.85f) / 0.13f);
        outL[done + i + k] = l; outR[done + i + k] = r;
      }
      compG_ = g1;
    }
    samples_ = t0 + (uint32_t)n;
    done += n;
  }
}

}  // namespace els
