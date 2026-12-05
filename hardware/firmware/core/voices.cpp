/* voices.cpp — where the generated code lives: every species' gen()/act()
 * (gen/voices.inc), and the tables taken from the site (gen/tables.inc,
 * gen/grid.inc). regenerate with `make gen`; nothing here is written by hand
 * except the lookups at the bottom. */
#include "rt.h"

namespace els {

num SR = 48000;
Arena* g_arena = nullptr;
float g_sink = 0;
uint32_t g_rng = 0x1234567u;
JsSite site; JsWeather weather; JsP P; JsMigr MIGR;
num MOONF = 0.5; Str dayStr = str_("day");

#ifdef ELS_FASTMATH
/* single-precision approximations for the target. the phase is reduced in
   double (the H7's FPU is double-precision), the polynomial runs in float */
num fsin(num x) {
  const num k = std::floor(x * (1 / (2 * PI_)) + 0.5);
  float r = (float)(x - k * (2 * PI_));          /* -pi..pi */
  if (r > 1.5707963f) r = 3.1415927f - r; else if (r < -1.5707963f) r = -3.1415927f - r;
  const float r2 = r * r;
  return r * (1.0f + r2 * (-0.16666667f + r2 * (0.0083333310f + r2 * (-0.00019840874f + r2 * 2.7525562e-6f))));
}
num fcos(num x) { return fsin(x + 1.5707963267948966); }
num fpow(num a, num b) { return a <= 0 ? std::pow(a, b) : (num)powf((float)a, (float)b); }
num fexp(num x) { return (num)expf((float)x); }
#endif

num actSpec(const ActSpec& o, const Env& e) {
  if (o.doy0 >= 0 && !inDoy(e.doy, o.doy0, o.doy1)) return 0;
  if (o.tMin == o.tMin && e.tF < o.tMin) return 0;
  if (o.tMax == o.tMax && e.tF > o.tMax) return 0;
  if (o.sunMax == o.sunMax && e.el > o.sunMax) return 0;   /* nightjars stop at sunrise */
  const num v = o.dawn * e.dawn + o.day * e.day + o.dusk * e.dusk + o.night * e.night;
  return v < 1 ? v : 1;
}

#include "gen/voices.inc"
#include "gen/tables.inc"
#include "gen/grid.inc"

static Sp g_sp[N_SPECIES + 1];
static bool g_spInit = false;
static void spInit() { if (g_spInit) return; g_spInit = true; for (int i = 0; i < N_SPECIES; i++) g_sp[i].d = &SPECIES[i]; }
const SpDef* speciesTable(int* n) { spInit(); if (n) *n = N_SPECIES; return SPECIES; }
Sp& SP_(Str id) {
  spInit();
  for (int i = 0; i < N_SPECIES; i++) if (SPECIES[i].id == id.h) return g_sp[i];
  return g_sp[N_SPECIES];   /* an unknown voice: silent */
}
num act_of_(Str id, const Env& e) {
  const SpDef* d = SP_(id).d; if (!d) return 0;
  return d->actfn ? d->actfn(e) : actSpec(d->A, e);
}
const uint32_t* castList(Str table, Str key) {
  for (const CastRow& r : CAST_ROWS) if (r.table == table.h && r.key == key.h) return r.ids;
  return nullptr;
}
const KV* kvFind(const KV* t, Str k) { for (; t->k; ++t) if (t->k == k.h) return t; return nullptr; }
bool strIn(const uint32_t* set, Str s) { for (; *set; ++set) if (*set == s.h) return true; return false; }
const Tables& tables() {
  static const Tables T = { BIOME_FAMILY, TEMP_SWING, TEMP_ALT, BED_VEG, IR_SPEC, DUB_STATE, DUB_EAT, DUB_LONG, FOG_P, KG_RAIN,
    CHORUS_LOCK, RAIN_US, DUB_VOICINGS, (int)(sizeof(DUB_VOICINGS) / sizeof(DUB_VOICINGS[0])), CS_FAMS, GEOTHERMAL,
    WINTER_HARDY, WADERS, KG_NAMES, BIOME_NAMES, REALM_NAMES, KG_STR, GRID_PAL, GRID_RLE, GRID_ROW, GRID_NX, GRID_NY, GRID_DEG };
  return T;
}

}  // namespace els
