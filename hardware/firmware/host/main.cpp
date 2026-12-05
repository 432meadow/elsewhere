/* host/main.cpp — the engine on a desk: render one place and hour to a WAV.
 *
 *   elsewhere --lat 44 --lon -72.5 --season 0.45 --time 5.5 --density 0.6 --dub 0 --seconds 60 --out vt.wav
 *
 * season is 0..1 round the year (or --doy 1..365), time is the solar hour 0..24.
 * the engine gets the same 64 MB the Daisy Seed has, and is driven the way the
 * firmware drives it: service() between audio blocks of 48 samples. */
#include "../core/engine.h"
#include "../daisy/speaker.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

using namespace els;
static double secs() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

int main(int argc, char** argv) {
  Controls c; double seconds = 60, memMB = 64; const char* out = "out.wav"; uint32_t seed = 1; float sr = 48000; int block = 48; double tour = 0, spk = 0, spkCeil = 0.5, unplug = 0;
  for (int i = 1; i + 1 < argc; i += 2) {
    const char* k = argv[i]; const double v = atof(argv[i + 1]);
    if (!strcmp(k, "--lat")) c.lat = (float)v; else if (!strcmp(k, "--lon")) c.lon = (float)v;
    else if (!strcmp(k, "--season")) c.season = (float)v; else if (!strcmp(k, "--doy")) c.season = (float)((v - 0.5) / 365);
    else if (!strcmp(k, "--time")) c.tod = (float)(v / 24); else if (!strcmp(k, "--density")) c.density = (float)v;
    else if (!strcmp(k, "--volume")) c.volume = (float)v; else if (!strcmp(k, "--dub")) c.dub = v != 0;
    else if (!strcmp(k, "--seconds")) seconds = v; else if (!strcmp(k, "--mem")) memMB = v;
    else if (!strcmp(k, "--seed")) seed = (uint32_t)v; else if (!strcmp(k, "--sr")) sr = (float)v;
    else if (!strcmp(k, "--tour")) tour = v;
    else if (!strcmp(k, "--speaker")) spk = v;          /* 1: render what the speaker is sent */
    else if (!strcmp(k, "--ceiling")) spkCeil = v;      /* the speaker limiter's ceiling */
    else if (!strcmp(k, "--unplug")) unplug = v;        /* pull the headphones out, and push them back, every N seconds */
    else if (!strcmp(k, "--out")) out = argv[i + 1];
    else { fprintf(stderr, "unknown option %s\n", k); return 2; }
  }
  const size_t memBytes = (size_t)(memMB * 1024 * 1024);
  void* mem = malloc(memBytes);
  static Engine eng;
  EngineConfig cfg; cfg.sampleRate = sr; cfg.mem = mem; cfg.memBytes = memBytes; cfg.seed = seed;
  eng.init(cfg); eng.setControls(c);

  Speaker speaker; SpeakerConfig sc; sc.sampleRate = sr; sc.ceiling = (float)spkCeil; speaker.init(sc); speaker.set(spk != 0);
  double worstStep = 0, antiphase = 0; int switches = 0;
  if (spk != 0) { float z[64] = {0}, z2[64] = {0}; for (int i = 0; i < 200; i++) speaker.process(z, z2, 48); }   /* let the voicing settle in, as it has long since on the box */
  const long total = (long)(seconds * sr);
  std::vector<int16_t> pcm((size_t)total * 2);
  float l[64], r[64];
  double tServ = 0, tProc = 0, worstServ = 0, pk = 0, sqL = 0, sqR = 0, sqM = 0, sqS = 0; long clipped = 0, zc = 0; float prev = 0;
  double winSq = 0, quietest = 1e9, loudest = 0; long winN = 0;
  for (long done = 0; done < total; done += block) {
    const int n = (int)(total - done < block ? total - done : block);
    if (tour > 0) {   /* --tour N: someone turning the knobs, a new place and hour every N seconds, the dub in and out */
      static const float STOPS[][4] = { { 44, -72.5f, 0.44f, 0.22f }, { -3, -60, 0.3f, 0.95f }, { 64.1f, -21.9f, 0.5f, 0.5f }, { 35.7f, 139.5f, 0.55f, 0.8f },
        { -33.9f, 151.2f, 0.85f, 0.25f }, { 30, -40, 0.5f, 0.6f }, { 1.3f, 36.8f, 0.1f, 0.27f }, { 44.4f, -110.6f, 0.6f, 0.4f }, { -77.5f, 166, 0.97f, 0.5f } };
      const int k = (int)(done / sr / tour); const float* p = STOPS[k % 9];
      c.lat = p[0]; c.lon = p[1]; c.season = p[2]; c.tod = p[3]; c.dub = (k % 3) == 2; eng.setControls(c);
    }
    double t0 = secs(); eng.service(); double t1 = secs(); eng.process(l, r, n); double t2 = secs();
    if (unplug > 0) speaker.set(((long)(done / sr / unplug)) % 2 == 1);
    speaker.process(l, r, n);
    { static bool was = speaker.active(); static int quiet = 0;   /* the two blocks after a switch must be silent */
      if (speaker.active() != was) { was = speaker.active(); quiet = 2; switches++; }
      if (quiet > 0) { quiet--; for (int i = 0; i < n; i++) { if (fabs(l[i]) > worstStep) worstStep = fabs(l[i]); if (fabs(r[i]) > worstStep) worstStep = fabs(r[i]); } } }
    for (int i = 0; i < n; i++) antiphase += (double)(l[i] - r[i]) * (l[i] - r[i]);
    tServ += t1 - t0; tProc += t2 - t1; if (t1 - t0 > worstServ) worstServ = t1 - t0;
    for (int i = 0; i < n; i++) {
      const float a = l[i], b = r[i];
      if (fabsf(a) > pk) pk = fabsf(a); if (fabsf(b) > pk) pk = fabsf(b);
      if (fabsf(a) >= 0.999f || fabsf(b) >= 0.999f) clipped++;
      sqL += a * a; sqR += b * b; sqM += 0.25 * (a + b) * (a + b); sqS += 0.25 * (a - b) * (a - b);
      if ((a > 0) != (prev > 0)) zc++; prev = a;
      winSq += a * a + b * b; if (++winN == (long)sr) { const double w = sqrt(winSq / (2 * winN)); if (w < quietest) quietest = w; if (w > loudest) loudest = w; winSq = 0; winN = 0; }
      pcm[(size_t)(done + i) * 2] = (int16_t)lrintf(fmaxf(-1, fminf(1, a)) * 32767);
      pcm[(size_t)(done + i) * 2 + 1] = (int16_t)lrintf(fmaxf(-1, fminf(1, b)) * 32767);
    }
  }
  FILE* f = fopen(out, "wb");
  if (!f) { fprintf(stderr, "cannot write %s\n", out); return 1; }
  const uint32_t bytes = (uint32_t)(pcm.size() * 2), rate = (uint32_t)sr;
  auto u32 = [&](uint32_t v) { fwrite(&v, 4, 1, f); }; auto u16 = [&](uint16_t v) { fwrite(&v, 2, 1, f); };
  fwrite("RIFF", 1, 4, f); u32(36 + bytes); fwrite("WAVEfmt ", 1, 8, f); u32(16); u16(1); u16(2); u32(rate); u32(rate * 4); u16(4); u16(16);
  fwrite("data", 1, 4, f); u32(bytes); fwrite(pcm.data(), 2, pcm.size(), f); fclose(f);

  const Stats& s = eng.stats(); const Env e = eng.env();
  auto db = [](double x) { return 20 * log10(x + 1e-12); };
  printf("%s\n", out);
  printf("  place   %.2f, %.2f  biome %s  doy %d  hour %.2f  sun %.1f deg  %.0f F  rain %.2f  gust %.2f\n",
    c.lat, c.lon, eng.biomeName(), (int)e.rdoy, e.hour, s.sunEl, s.tF, s.rain, s.gust);
  printf("  cast    %d agents; %u phrases rendered, %u dropped, %u arena overflows; peak %d voices at once\n",
    s.agents, s.phrases, s.dropped, s.overflows, s.peakVoices);
  printf("  level   peak %.1f dBFS  rms L %.1f R %.1f  mid %.1f side %.1f  1-s windows %.1f .. %.1f dB  clipped samples %ld  zero-cross %.0f /s\n",
    db(pk), db(sqrt(sqL / total)), db(sqrt(sqR / total)), db(sqrt(sqM / total)), db(sqrt(sqS / total)), db(quietest), db(loudest), clipped, zc / seconds);
  printf("  memory  arena peak %.1f of %.1f MB, pool peak %.1f of %.1f MB\n",
    s.arenaPeak / 1048576.0, s.arenaBytes / 1048576.0, s.poolPeak / 1048576.0, s.poolBytes / 1048576.0);
  printf("  time    audio graph %.2f%% of real time, rendering+scheduler %.2f%%, longest single service() %.1f ms (this machine)\n",
    100 * tProc / seconds, 100 * tServ / seconds, 1000 * worstServ);
  if (spk != 0) printf("  speaker voicing: ceiling %.2f, left and right identical: %s\n", spkCeil, antiphase == 0 ? "yes" : "NO");
  if (unplug > 0) printf("  headphones pulled and pushed every %.0f s: %d switches, loudest sample at a switch %.6f\n", unplug, switches, worstStep);
  free(mem);
  return 0;
}
