/* voicetest — renders every carried species once, with a fixed env and a
 * per-species seed, and prints length / peak / rms / zero-crossing rate.
 * tools/reference.js prints the same from the site's own javascript; `make
 * check` compares the two. this is how the translator is verified. */
#include "../core/rt.h"
#include <cstdio>
#include <cstdlib>
#include <chrono>
using namespace els;
static Env g_env;
namespace els { Env envNow() { return g_env; } }
int main(int argc, char** argv) {
  static Arena arena; const size_t cap = 192u << 20; arena.init(std::malloc(cap), cap); g_arena = &arena;
  SR = 48000;
  g_env.hour = 5.5; g_env.el = 2; g_env.rising = 1; g_env.tF = 68; g_env.doy = 160; g_env.rdoy = 160;
  g_env.dawn = 0.9; g_env.dusk = 0; g_env.day = 0.2; g_env.night = 0; g_env.twilight = 0.9; g_env.cyc = 0; g_env.gust = 0.3;
  site.lat = 44; site.lon = -72.5; site.biome = str_("efor"); site.base = str_("efor"); site.realm = str_("nearctic");
  site.key = str_("44.0,-72.5"); site.coastDeg = 2; site.water.stream = 1; site.water.lake = 1; site.water.marsh = 1;
  int n; const SpDef* sp = speciesTable(&n);
  double total = 0, audio = 0;
  for (int i = 0; i < n; i++) {
    arena.reset(); g_rng = sp[i].id;
    auto t0 = std::chrono::steady_clock::now();
    Buf x = SP_(Str(sp[i].id)).gen(g_env);
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    double pk = 0, ss = 0; long zc = 0; bool bad = false;
    for (int k = 0; k < x.n; k++) { float v = x.p[k]; if (v != v) bad = true; if (std::fabs(v) > pk) pk = std::fabs(v); ss += (double)v * v;
      if (k && (v >= 0) != (x.p[k - 1] >= 0)) zc++; }
    std::printf("%08x %d %.5f %.5f %.1f %s %.1f %zu\n", sp[i].id, x.n, pk, x.n ? std::sqrt(ss / x.n) : 0, x.n ? zc * SR / (2.0 * x.n) : 0,
      bad || arena.overflow ? "BAD" : "ok", ms, arena.peak >> 20);
    total += ms; audio += x.n / SR;
  }
  std::fprintf(stderr, "%d species, %.1f s of audio rendered in %.2f s; arena peak %zu MB\n", n, audio, total / 1000, arena.peak >> 20);
  return 0;
}
