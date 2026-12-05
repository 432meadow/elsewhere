/* host/stress.cpp — the engine, pushed where a listener would not think to push it.
 *   cells    every one of the grid's 259,200 cells is visited: no place may break the cast builder
 *   wrap     the 32-bit sample clock is started 20 s short of its 24.8-hour wrap: phrases must go on being
 *            scheduled and played straight through it
 *   fuzz     ten minutes of someone wrenching every knob at random, with values no ADC could give
 *            (not-a-number, infinities, 1e30) thrown in: the output must stay finite and inside full scale
 *   slow     a processor so slow that every phrase takes 1.5 s to render, with the dub on: no beat of the dub
 *            may be laid down late (and with the old 0.7 s horizon, for comparison, they are)
 *   poison   a not-a-number put into a feedback path: silence, the lines cleared by the main loop, sound again
 *   memory   the same scene in 64, 32, 16 and 8 MB, and in too little to start at all
 * exit status is the number of failures. */
#include "../core/engine.h"
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <vector>
using namespace els;

static Engine eng;
struct Out { double pk = 0; long bad = 0; double sq = 0; long n = 0; };
static void run(double seconds, Out& o, void (*knobs)(double t, Controls& c) = nullptr, Controls* c = nullptr) {
  float l[48], r[48]; const long total = (long)(seconds * 48000);
  for (long done = 0; done < total; done += 48) {
    if (knobs) { knobs(done / 48000.0, *c); eng.setControls(*c); }
    eng.service(); eng.process(l, r, 48);
    for (int i = 0; i < 48; i++) { if (!(l[i] == l[i]) || !(r[i] == r[i]) || fabsf(l[i]) > 1.0001f || fabsf(r[i]) > 1.0001f) o.bad++;
      if (fabsf(l[i]) > o.pk) o.pk = fabsf(l[i]); o.sq += l[i] * l[i]; o.n++; }
  }
}
static Out slowOut;
static void slowRender(void*) { float l[48], r[48];   /* 1.5 s go by while one phrase is rendered */
  for (int k = 0; k < 1500; k++) { eng.process(l, r, 48);
    for (int i = 0; i < 48; i++) if (!(l[i] == l[i]) || fabsf(l[i]) > 1.0001f || fabsf(r[i]) > 1.0001f) slowOut.bad++; } }
static float frand() { return (float)rand() / RAND_MAX; }
static void wrench(double t, Controls& c) {
  static double next = 0; if (t < next) return;
  if (fmod(t, 40) >= 8) { next = t - fmod(t, 40) + 40; return; }   /* eight frantic seconds, then thirty-two with the knobs left where they fell */
  next = t + 0.02 + 0.6 * frand() * frand();
  const int k = rand() % 9; const float x = frand();
  static const float EVIL[] = { NAN, INFINITY, -INFINITY, 1e30f, -1e30f, 1e-30f, -0.0f, 90, -90, 180, -180, 360, 1, 0 };
  const float e = EVIL[rand() % 14]; const bool evil = rand() % 12 == 0;
  if (k == 0) c.lat = evil ? e : -90 + 180 * x; else if (k == 1) c.lon = evil ? e : -180 + 360 * x;
  else if (k == 2) c.season = evil ? e : x; else if (k == 3) c.tod = evil ? e : x;
  else if (k == 4) c.density = evil ? e : x; else if (k == 5) c.volume = evil ? e : x;
  else if (k == 6) c.dub = !c.dub; else if (k == 7) { c.lat = -90 + 180 * x; c.lon = -180 + 360 * frand(); }
  else { c.lat += 0.3f * (x - 0.5f); c.lon += 0.3f * (frand() - 0.5f); }   /* a hand trembling on a boundary */
}

int main(int argc, char** argv) {
  const double scale = argc > 1 ? atof(argv[1]) : 1;   /* 0.1 for a quick pass under the sanitizers */
  int fails = 0; srand(11);
  /* the engine's block sits between two guard bands; nothing may ever write outside what it was given */
  const size_t MB = 1024 * 1024, G = 65536; unsigned char* raw = (unsigned char*)malloc(64 * MB + 2 * G); void* mem = raw + G;
  memset(raw, 0xA5, G); memset(raw + G + 64 * MB, 0xA5, G);
  auto guards = [&](size_t used) { long bad = 0; for (size_t i = 0; i < G; i++) if (raw[i] != 0xA5) bad++;
    unsigned char* end = raw + G + used; for (size_t i = 0; i < G && end + i < raw + 2 * G + 64 * MB; i++) if (end[i] != 0xA5) bad++; return bad; };
  { EngineConfig cfg; cfg.mem = mem; cfg.memBytes = 64 * MB; cfg.settleSeconds = 0; eng.init(cfg);
    int most = 0, none = 0, mostAt[2] = { 0, 0 }; long cells = 0; Controls c; c.season = 0.4f;
    for (int j = 0; j < 360; j++) for (int i = 0; i < 720; i++) { c.lat = -90 + (j + 0.5f) * 0.5f; c.lon = -180 + (i + 0.5f) * 0.5f;
      eng.setControls(c); eng.service(); const int a = eng.stats().agents; cells++;
      if (a > most) { most = a; mostAt[0] = j; mostAt[1] = i; } if (a == 0) none++; }
    const bool ok = eng.stats().castCut == 0 && most <= Engine::MAXA;
    printf("cells   %ld places visited: largest cast %d agents (at %.2f, %.2f; room for %d), %d places with no voices at all (the bed still plays), cast builder overflowed %u times  %s\n",
      cells, most, -90 + (mostAt[0] + 0.5) * 0.5, -180 + (mostAt[1] + 0.5) * 0.5, (int)Engine::MAXA, none, eng.stats().castCut, ok ? "ok" : "FAIL"); if (!ok) fails++; }
  { EngineConfig cfg; cfg.mem = mem; cfg.memBytes = 64 * MB; cfg.startSample = 0xFFFFFFFFu - 20u * 48000u; eng.init(cfg);
    Controls c; c.lat = 44; c.lon = -72.5f; c.season = 0.436f; c.tod = 5.2f / 24; c.density = 1; eng.setControls(c);
    Out a, b; run(20, a); const uint32_t before = eng.stats().phrases; run(60 * scale + 20, b); const uint32_t after = eng.stats().phrases - before;
    const bool ok = a.bad == 0 && b.bad == 0 && after > 20 * scale && b.sq / b.n > 1e-6 && eng.now() > 4294967296.0 / 48000;
    printf("wrap    clock now %.1f s (wrapped at %.1f): %u phrases before the wrap, %u after, rms after %.1f dBFS, bad samples %ld  %s\n",
      eng.now(), 4294967296.0 / 48000, before, after, 10 * log10(b.sq / b.n + 1e-20), a.bad + b.bad, ok ? "ok" : "FAIL"); if (!ok) fails++; }
  { EngineConfig cfg; cfg.mem = mem; cfg.memBytes = 64 * MB; eng.init(cfg); Controls c; Out o; run(600 * scale, o, wrench, &c);
    const Stats& s = eng.stats(); const bool ok = o.bad == 0 && s.resets == 0;
    printf("fuzz    %.0f s of random knobs: %u places visited, %u phrases, %u dropped, %u arena overflows, peak %d voices, peak %.3f, bad samples %ld, audio resets %u  %s\n",
      600 * scale, s.siteChanges, s.phrases, s.dropped, s.overflows, s.peakVoices, o.pk, o.bad, s.resets, ok ? "ok" : "FAIL"); if (!ok) fails++; }
  { uint32_t late[2], phr[2]; long bad = 0; double t[2];
    for (int k = 0; k < 2; k++) { EngineConfig cfg; cfg.mem = mem; cfg.memBytes = 64 * MB; cfg.afterRender = slowRender; if (k) cfg.dubHorizon = 0.7f; eng.init(cfg);
      Controls c; c.lat = 35.7f; c.lon = 139.5f; c.season = 0.546f; c.tod = 19 / 24.f; c.density = 1; c.dub = true; eng.setControls(c);
      slowOut = Out(); Out o; while (eng.now() < 240 * scale) run(0.05, o);   /* four minutes of the engine's own time */ late[k] = eng.stats().dubLate; phr[k] = eng.stats().phrases; t[k] = eng.now(); if (!k) bad = o.bad + slowOut.bad; }
    const bool ok = late[0] == 0 && bad == 0 && phr[0] > 10 * scale;
    printf("slow    every render takes 1.5 s, dub on: %u phrases in %.0f s, dub beats laid down late %u, bad samples %ld (with a 0.7 s horizon: %u late in %.0f s)  %s\n",
      phr[0], t[0], late[0], bad, late[1], t[1], ok ? "ok" : "FAIL"); if (!ok) fails++; }
  { EngineConfig cfg; cfg.mem = mem; cfg.memBytes = 64 * MB; eng.init(cfg);
    Controls c; c.lat = 35.7f; c.lon = 139.5f; c.season = 0.546f; c.tod = 19 / 24.f; c.density = 1; c.dub = true; eng.setControls(c);
    Out a, b, d; run(10, a); eng.testPoison(); run(1, b); const uint32_t resets = eng.stats().resets; run(20, d);
    const bool ok = a.bad + b.bad + d.bad == 0 && resets == 1 && eng.stats().resets == 1 && d.sq / d.n > 1e-6;
    printf("poison  a not-a-number in the echo: audio resets %u, bad samples %ld, rms afterwards %.1f dBFS  %s\n",
      eng.stats().resets, a.bad + b.bad + d.bad, 10 * log10(d.sq / d.n + 1e-20), ok ? "ok" : "FAIL"); if (!ok) fails++; }
  for (double mb : { 64.0, 32.0, 16.0, 8.0, 2.0 }) {
    memset((unsigned char*)mem + (size_t)(mb * MB), 0xA5, G);
    EngineConfig cfg; cfg.mem = mem; cfg.memBytes = (size_t)(mb * MB); eng.init(cfg);
    Controls c; c.lat = 35.7f; c.lon = 139.5f; c.season = 0.546f; c.tod = 19 / 24.f; c.density = 1; c.dub = true; eng.setControls(c);
    Out o; run(60 * scale, o); const Stats& s = eng.stats();
    const long gb = guards((size_t)(mb * MB)); const bool ok = gb == 0 && o.bad == 0 && (mb < 4 ? (!eng.ok() && o.pk == 0) : (eng.ok() && s.phrases > 0));
    printf("memory  %2.0f MB: %s, %u phrases, %u dropped, %u rendered at reduced rate, peak %.3f, guard bytes touched %ld  %s\n", mb,
      eng.ok() ? "started" : "refused to start (silent)", s.phrases, s.dropped, s.overflows, o.pk, gb, ok ? "ok" : "FAIL"); if (!ok) fails++; }
  free(raw);
  return fails;
}
