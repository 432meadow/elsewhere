/* host/knobtest.cpp — the knob handling in daisy/knobs.h, driven by a pretend ADC.
 *   1. every knob held still in noise for a minute, sitting right on a grid-cell boundary:
 *      the grid cell must not change once, and the season must not move.
 *   2. each knob swept end to end reaches what its ends are named to mean, and the centres are right.
 *   3. a slow steady turn of the longitude knob: no step bigger than a degree or two, little lag.
 *   4. the button: a 5 ms bounce is ignored, a held press counts. */
#include "../daisy/knobs.h"
#include "../daisy/speaker.h"
#include <cstdio>
#include <cstdlib>
using namespace els;

struct Fake : KnobSource {
  float v[K_COUNT] = { 0.8f, 0.6f, 0.75f, 0.3f, 0.45f, 0.2f }; bool b = false; float noise = 0.0015f;
  float raw(int i) override { float x = v[i] + noise * (2.0f * rand() / RAND_MAX - 1); return x < 0 ? 0 : x > 1 ? 1 : x; }
  bool button() override { return b; }
};

int main() {
  int fails = 0; srand(7);
  { Fake f; Knobs k; KnobConfig c; k.init(c);
    f.v[K_LON] = 0.5f; f.v[K_LAT] = 0.5f;          /* on the greenwich and equator cell boundaries */
    Controls c0 = k.read(f); for (int n = 0; n < 500; n++) c0 = k.read(f);
    auto cell = [](const Controls& x) { float lon = x.lon; if (lon >= 180) lon -= 360;
      return (int)((x.lat + 90) / 0.5f) * 720 + (int)((lon + 180) / 0.5f); };
    int changes = 0, last = cell(c0); float seasonSpan = 0, s0 = c0.season;
    for (int n = 0; n < 60000; n++) { const Controls x = k.read(f); const int ce = cell(x); if (ce != last) { changes++; last = ce; }
      const float ds = fabsf(x.season - s0); if (ds > seasonSpan) seasonSpan = ds; }
    printf("knobs held still on a cell boundary for 60 s of noise (+-%.1f LSB of 12 bits): %d scene changes, season moved %.5f  %s\n",
      f.noise * 4096, changes, seasonSpan, changes == 0 && seasonSpan < 1e-6f ? "ok" : "FAIL");
    if (changes || seasonSpan >= 1e-6f) fails++; }
  { /* a real pot keeps some resistance at its stops: at 1.5 % short of each rail every knob must still give its end */
    Fake f; Knobs k; KnobConfig c; k.init(c); for (float& x : f.v) x = 0.5f; k.read(f);
    for (float& x : f.v) x = 0.015f; Controls a; for (int n = 0; n < 1000; n++) a = k.read(f);
    for (float& x : f.v) x = 0.985f; Controls b; for (int n = 0; n < 1000; n++) b = k.read(f);
    const bool ok = a.volume == 0 && a.density == 0 && a.lat == -90 && a.lon == -180 && a.season == 0 && a.tod == 0
      && b.volume == 1 && b.density == 1 && b.lat == 90 && b.lon == 180 && b.season > 0.999f && (b.tod == 0 || b.tod > 0.999f);
    printf("pots that stop 1.5 %% short of the rails still reach both ends of every knob  %s\n", ok ? "ok" : "FAIL"); if (!ok) fails++; }
  { Fake f; Knobs k; KnobConfig c; k.init(c); for (float& x : f.v) x = 0;
    Controls a; for (int n = 0; n < 1000; n++) a = k.read(f);
    for (float& x : f.v) x = 0.5f; Controls m; for (int n = 0; n < 1000; n++) m = k.read(f);
    for (float& x : f.v) x = 1; Controls b; for (int n = 0; n < 1000; n++) b = k.read(f);
    const bool ok = a.lat == -90 && b.lat == 90 && fabsf(m.lat) < 1 && a.lon == -180 && b.lon == 180 && fabsf(m.lon) < 1.5f
      && a.season == 0 && b.season > 0.999f && fabsf(m.season - 0.5f) < 0.01f
      && (a.tod < 0.002f || a.tod > 0.998f) && (b.tod < 0.002f || b.tod > 0.998f) && fabsf(m.tod - 0.5f) < 0.005f
      && a.volume == 0 && b.volume == 1 && fabsf(m.volume - 0.25f) < 0.02f && a.density == 0 && b.density == 1;
    printf("left / centre / right:  lat %.1f / %.1f / %.1f   lon %.1f / %.1f / %.1f   day of year %.0f / %.0f / %.0f\n"
           "                        hour %.2f / %.2f / %.2f   volume %.2f / %.2f / %.2f  %s\n",
      a.lat, m.lat, b.lat, a.lon, m.lon, b.lon, 1 + a.season * 365, 1 + m.season * 365, 1 + b.season * 365,
      a.tod * 24, m.tod * 24, b.tod * 24, a.volume, m.volume, b.volume, ok ? "ok" : "FAIL"); if (!ok) fails++; }
  { Fake f; Knobs k; KnobConfig c; k.init(c); f.v[K_LON] = 0.1f; float prev = k.read(f).lon, worst = 0;
    for (int n = 0; n < 8000; n++) { f.v[K_LON] = 0.1f + 0.8f * n / 8000; const float lon = k.read(f).lon, d = fabsf(lon - prev); if (d > worst) worst = d; prev = lon; }
    const float lag = fabsf(prev - (-180 + 360 * 0.9f));
    printf("longitude turned steadily for 8 s (36 degrees a second): largest step %.2f deg, lag at the end %.1f deg  %s\n",
      worst, lag, worst < 2 && lag < 5 ? "ok" : "FAIL"); if (!(worst < 2 && lag < 5)) fails++; }
  { Fake f; Knobs k; KnobConfig c; k.init(c); k.read(f);
    f.b = true; bool bounced = false; for (int n = 0; n < 5; n++) bounced |= k.read(f).dub;
    f.b = false; for (int n = 0; n < 50; n++) bounced |= k.read(f).dub;
    f.b = true; bool held = false; for (int n = 0; n < 40; n++) held = k.read(f).dub;
    printf("button: 5 ms bounce %s, held press %s  %s\n", bounced ? "counted" : "ignored", held ? "counted" : "missed", !bounced && held ? "ok" : "FAIL");
    if (bounced || !held) fails++; }
  { /* the jack's sense line. unplugged while a 38 Hz sub pulse on the ring lifts the line high for 40 % of every cycle;
       then plugged in (a clean high); then a 20 ms glitch low while plugged; then a line that never says anything */
    JackSense j(60); bool start = j.plug(); int tUnplug = -1;
    for (int ms = 0; ms < 2000; ms++) { const bool high = fmodf(ms, 26.3f) < 10.5f; if (!j.poll(high) && tUnplug < 0) tUnplug = ms; }
    const bool stayed = !j.plug(); int tPlug = -1;
    for (int ms = 0; ms < 500; ms++) if (j.poll(true) && tPlug < 0) tPlug = ms;
    bool glitch = false; for (int ms = 0; ms < 20; ms++) glitch |= !j.poll(false); for (int ms = 0; ms < 300; ms++) glitch |= !j.poll(true);
    JackSense f(60); bool floats = true; for (int ms = 0; ms < 5000; ms++) floats &= f.poll(true);
    const bool ok = start && tUnplug > 0 && tUnplug < 600 && stayed && tPlug > 0 && tPlug < 100 && !glitch && floats;
    printf("jack sense: starts as plug; unplugged under sub-bass on the line, seen after %d ms and held; plug seen after %d ms;\n"
           "            20 ms glitch %s; a line stuck high stays on the stereo fallback: %s  %s\n",
      tUnplug, tPlug, glitch ? "counted" : "ignored", floats ? "yes" : "NO", ok ? "ok" : "FAIL"); if (!ok) fails++; }
  return fails;
}
