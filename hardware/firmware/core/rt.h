/* rt.h — the small runtime the translated voices run on.
 *
 * the site's species code is javascript that renders a phrase into a
 * Float32Array. tools/transpile.js turns it into C++ that leans on what is
 * here: `num` is a JS number (double), Buf is a Float32Array, List<T> a JS
 * array, Str a string reduced to its 32-bit hash, and "undefined" is NaN (or
 * a null Buf/List). all memory comes from one bump arena that the engine
 * resets before each phrase, so rendering never touches the heap and never
 * runs inside the audio callback.
 *
 * portable C++17, no platform headers.
 */
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cstddef>
#include <type_traits>
#include <initializer_list>
#include <tuple>

namespace els {

typedef double num;
static const num NAN_ = NAN, INF_ = INFINITY, PI_ = 3.141592653589793;
extern num SR;   /* the render sample rate (the site's `SR`) */

/* ------------------------------------------------------------ arena ---- */
struct Arena {
  char* base = nullptr; size_t cap = 0, top = 0, peak = 0; bool overflow = false;
  void init(void* mem, size_t bytes) { base = (char*)mem; cap = bytes; top = 0; peak = 0; overflow = false; }
  void reset() { top = 0; overflow = false; }
  void* alloc(size_t n) {
    n = (n + 7) & ~(size_t)7;
    if (n > cap - top) {   /* out of room: the phrase is discarded by the engine; stay in bounds meanwhile */
      overflow = true; top = 0;
      if (n > cap) n = cap;
    }
    void* p = base + top; top += n; if (top > peak) peak = top; return p;
  }
};
extern Arena* g_arena;
inline void* aalloc(size_t n) { return g_arena->alloc(n); }
inline size_t amax(size_t n) { return n > g_arena->cap / 2 ? g_arena->cap / 2 : n; }

/* ------------------------------------------------- undefined / null ---- */
struct Nul { operator num() const { return NAN_; } };
static const Nul NUL_{};
template<class T> inline T undef_() { return T(); }
template<> inline num undef_<num>() { return NAN_; }

/* ------------------------------------------------------------- Str ----- */
struct Str {
  uint32_t h = 0;
  constexpr Str() {}
  constexpr explicit Str(uint32_t v) : h(v) {}
  Str(Nul) {}
  constexpr bool operator==(Str o) const { return h == o.h; }
  constexpr bool operator!=(Str o) const { return h != o.h; }
  /* strings are only ever compared, or added together to make a seed */
  Str operator+(Str o) const { return Str((h * 16777619u) ^ (o.h + 0x9e3779b9u)); }
  Str operator+(num v) const { return *this + Str((uint32_t)(int32_t)(v * 10)); }
  template<class... A> Str slice(A...) const { return *this; }
};
constexpr Str str_(const char* s) {
  uint32_t h = 2166136261u;
  for (; *s; ++s) { h ^= (uint8_t)*s; h *= 16777619u; }
  return Str(h ? h : 1u);
}

/* ------------------------------------------------------------- Buf ----- */
extern float g_sink;
struct Buf {
  float* p = nullptr; int n = 0;
  Buf() {}
  Buf(Nul) {}
  Buf(float* p_, int n_) : p(p_), n(n_) {}
  float& operator[](num i) const { int k = (int)i; if ((unsigned)k >= (unsigned)n) { g_sink = NAN; return g_sink; } return p[k]; }
  Buf subarray(num a = 0, num b = INF_) const {
    int n0 = n; int ia = a < 0 ? 0 : a > n0 ? n0 : (int)a; int ib = b > n0 ? n0 : b < ia ? ia : (int)b;
    return Buf(p + ia, ib - ia); }
  Buf slice(num a = 0, num b = INF_) const;
  void set(Buf src, num at = 0) const { int a = (int)at; for (int i = 0; i < src.n && a + i < n; i++) if (a + i >= 0) p[a + i] = src.p[i]; }
  Buf fill(num v) const { for (int i = 0; i < n; i++) p[i] = (float)v; return *this; }
};
inline Buf f32_(num n) {
  size_t k = !(n > 0) ? 0 : (size_t)n; k = amax(k * sizeof(float)) / sizeof(float);
  Buf b((float*)aalloc(k * sizeof(float) + 8), (int)k); std::memset(b.p, 0, k * sizeof(float)); return b;
}
inline Buf f32_(Buf src) { Buf b = f32_(src.n); if (src.n) std::memcpy(b.p, src.p, (size_t)b.n * sizeof(float)); return b; }
inline Buf Buf::slice(num a, num b) const { return f32_(subarray(a, b)); }

/* ------------------------------------------------------------ List ----- */
template<class T> struct List {
  T* p = nullptr; int n = 0, cap = 0; bool d = false;
  List() {}
  List(Nul) {}
  static List empty() { List l; l.d = true; return l; }
  void grow(int want) {
    if (want <= cap) return;
    int nc = cap ? cap * 2 : 8; if (nc < want) nc = want;
    T* q = (T*)aalloc(sizeof(T) * (size_t)nc);
    for (int i = 0; i < n; i++) q[i] = p[i];
    p = q; cap = nc; d = true;
  }
  num push() { return n; }
  template<class U, class... R> num push(const U& v, const R&... r) { grow(n + 1); p[n++] = T(v); return push(r...); }
  /* push(...list) — a spread */
  template<class... R> num push(const List<T>& l, const R&... r) { grow(n + l.n); for (int i = 0; i < l.n; i++) p[n++] = l.p[i]; return push(r...); }
  T& operator[](num i) const { static T sink; int k = (int)i; if ((unsigned)k >= (unsigned)n) { sink = undef_<T>(); return sink; } return p[k]; }
  T* begin() const { return p; }
  T* end() const { return p + n; }
  bool includes(const T& v) const { for (int i = 0; i < n; i++) if (p[i] == v) return true; return false; }
  num indexOf(const T& v) const { for (int i = 0; i < n; i++) if (p[i] == v) return i; return -1; }
  List slice(num a = 0, num b = INF_) const {
    List l = empty(); int ia = a < 0 ? (int)(n + a < 0 ? 0 : n + a) : (int)(a > n ? n : a), ib = b > n ? n : (int)b;
    for (int i = ia; i < ib; i++) l.push(p[i]); return l; }
  List concat(const List& o) const { List l = slice(); for (int i = 0; i < o.n; i++) l.push(o.p[i]); return l; }
  List reverse() { for (int i = 0; i < n / 2; i++) { T t = p[i]; p[i] = p[n - 1 - i]; p[n - 1 - i] = t; } return *this; }
  T pop() { return n ? p[--n] : undef_<T>(); }
  T shift() { if (!n) return undef_<T>(); T v = p[0]; for (int i = 1; i < n; i++) p[i - 1] = p[i]; n--; return v; }
  template<class F> auto map(F f) const -> List<decltype(f(p[0], 0.0))> {
    List<decltype(f(p[0], 0.0))> l; l.d = true; for (int i = 0; i < n; i++) l.push(f(p[i], (num)i)); return l; }
  template<class F> void forEach(F f) const { for (int i = 0; i < n; i++) f(p[i], (num)i); }
  template<class F> List filter(F f) const { List l = empty(); for (int i = 0; i < n; i++) if (f(p[i], (num)i)) l.push(p[i]); return l; }
  template<class F> bool some(F f) const { for (int i = 0; i < n; i++) if (f(p[i], (num)i)) return true; return false; }
  template<class F> List sort(F cmp) {   /* insertion sort: these lists are a handful long */
    for (int i = 1; i < n; i++) { T v = p[i]; int j = i - 1; while (j >= 0 && cmp(p[j], v) > 0) { p[j + 1] = p[j]; j--; } p[j + 1] = v; }
    return *this; }
  template<class F> bool every(F f) const { for (int i = 0; i < n; i++) if (!f(p[i], (num)i)) return false; return true; }
};
template<class T> struct El_ { typedef typename std::conditional<std::is_arithmetic<T>::value, num, T>::type type; };
template<class T, class... R> inline List<typename El_<T>::type> mk_(const T& a, const R&... r) {
  List<typename El_<T>::type> l; l.d = true; l.grow((int)sizeof...(R) + 1); l.push(a, r...); return l;
}
template<class T, class... R> inline List<T> concat_(const List<T>& a, const R&... r) {
  List<T> l = a.slice(); (void)std::initializer_list<int>{ (l.push(r), 0)... }; return l;
}
inline Buf f32_(const List<num>& l) { Buf b = f32_(l.n); for (int i = 0; i < b.n; i++) b.p[i] = (float)l.p[i]; return b; }

inline num len_(const Buf& b) { return b.n; }
template<class T> inline num len_(const List<T>& l) { return l.n; }

/* ------------------------------------------- truthiness, definedness ---- */
inline bool tru_(bool b) { return b; }
inline bool tru_(num x) { return x == x && x != 0; }
inline bool tru_(float x) { return x == x && x != 0; }
inline bool tru_(int x) { return x != 0; }
inline bool tru_(const Buf& b) { return b.p != nullptr; }
inline bool tru_(Str s) { return s.h != 0; }
inline bool tru_(Nul) { return false; }
template<class T> inline bool tru_(const List<T>& l) { return l.d; }
template<class T> inline bool tru_(const T&) { return true; }   /* objects, closures */
inline bool def_(num x) { return x == x; }
inline bool def_(float x) { return x == x; }
inline bool def_(bool) { return true; }
inline bool def_(const Buf& b) { return b.p != nullptr; }
inline bool def_(Str s) { return s.h != 0; }
inline bool def_(Nul) { return false; }
template<class T> inline bool def_(const List<T>& l) { return l.d; }
template<class T> inline bool def_(const T&) { return true; }
template<class A, class F> inline A or_(const A& a, F f) { return tru_(a) ? a : A(f()); }
template<class F> inline num or_(float a, F f) { return tru_(a) ? (num)a : (num)f(); }
template<class F> inline auto or_(bool a, F f) -> decltype(f()) { typedef decltype(f()) R; return a ? R(a) : f(); }
template<class A, class F> inline A nn_(const A& a, F f) { return def_(a) ? a : A(f()); }
template<class F> inline auto and_(bool c, F f) -> decltype(f()) { typedef decltype(f()) R; return c ? f() : R(); }

/* a closure's i-th argument, or undefined / its default when the caller left it out */
template<int I, class... A> inline auto arg_(const A&... a) {
  if constexpr (I < (int)sizeof...(A)) return std::get<I>(std::tie(a...)); else return NUL_;
}
template<int I, class F, class... A> inline auto argd_(F dflt, const A&... a) {
  if constexpr (I < (int)sizeof...(A)) return std::get<I>(std::tie(a...)); else return dflt();
}

/* ------------------------------------------------------------ maths ---- */
/* ELS_FASTMATH swaps in single-precision approximations for the target;
   the host build uses libm, so it is the reference */
#ifdef ELS_FASTMATH
num fsin(num x); num fcos(num x); num fpow(num a, num b); num fexp(num x);
#else
inline num fsin(num x) { return std::sin(x); }
inline num fcos(num x) { return std::cos(x); }
inline num fpow(num a, num b) { return std::pow(a, b); }
inline num fexp(num x) { return std::exp(x); }
#endif
inline num max_(num a) { return a; }
inline num min_(num a) { return a; }
template<class... R> inline num max_(num a, R... r) { num b = max_((num)r...); return (a != a || b != b) ? NAN_ : (a > b ? a : b); }
template<class... R> inline num min_(num a, R... r) { num b = min_((num)r...); return (a != a || b != b) ? NAN_ : (a < b ? a : b); }
inline num max_(const List<num>& l) { num m = -INF_; for (num v : l) m = max_(m, v); return m; }
inline num min_(const List<num>& l) { num m = INF_; for (num v : l) m = min_(m, v); return m; }
inline num abs_(num x) { return std::fabs(x); }
inline num floor_(num x) { return std::floor(x); }
inline num ceil_(num x) { return std::ceil(x); }
inline num round_(num x) { return std::floor(x + 0.5); }
inline num sqrt_(num x) { return std::sqrt(x); }
inline num sign_(num x) { return x > 0 ? 1 : x < 0 ? -1 : x; }
inline num hypot_(num a, num b) { return std::sqrt(a * a + b * b); }
inline num asin_(num x) { return std::asin(x); }
inline num acos_(num x) { return std::acos(x); }
inline num atan_(num x) { return std::atan(x); }
inline num atan2_(num a, num b) { return std::atan2(a, b); }
inline num tan_(num x) { return std::tan(x); }
inline num log_(num x) { return std::log(x); }
inline num log2_(num x) { return std::log2(x); }
inline num log10_(num x) { return std::log10(x); }
inline num tanh_(num x) { return std::tanh(x); }
inline num cbrt_(num x) { return std::cbrt(x); }
inline num mod_(num a, num b) { return std::fmod(a, b); }
inline int32_t i32_(num x) { return (x != x || std::fabs(x) > 9e15) ? 0 : (int32_t)(uint32_t)(int64_t)x; }
inline num trunc_(num x) { return (num)i32_(x); }
inline num bnot_(num x) { return (num)~i32_(x); }
inline num bit_(num a, char op, num b) {
  int32_t x = i32_(a), y = i32_(b);
  switch (op) { case '|': return x | y; case '&': return x & y; case '^': return x ^ y;
    case '<': return (int32_t)((uint32_t)x << (y & 31)); default: return x >> (y & 31); }
}
inline bool isfin_(num x) { return std::isfinite(x); }

/* the render's random source (the site's Math.random) */
extern uint32_t g_rng;
inline num rnd() {   /* mulberry32, as the site seeds its own */
  uint32_t a = (g_rng += 0x6D2B79F5u);
  uint32_t t = (a ^ (a >> 15)) * (1u | a);
  t = (t + ((t ^ (t >> 7)) * (61u | t))) ^ t;
  return (num)((t ^ (t >> 14))) / 4294967296.0;
}
inline num ru(num a, num b) { return a + rnd() * (b - a); }
inline num ri(num a, num b) { return std::floor(ru(a, b + 1)); }
template<class T> inline T pick(const List<T>& l) { return l[std::floor(rnd() * l.n)]; }
struct Mulberry {
  uint32_t a;
  num operator()() { a += 0x6D2B79F5u; uint32_t t = (a ^ (a >> 15)) * (1u | a);
    t = (t + ((t ^ (t >> 7)) * (61u | t))) ^ t; return (num)((t ^ (t >> 14))) / 4294967296.0; }
};
inline Mulberry mulberry32(num seed) { return Mulberry{ (uint32_t)(int64_t)seed }; }
inline num fnv(Str s) { return (num)s.h; }
inline num ru2(Mulberry& r, num a, num b) { return a + r() * (b - a); }
inline num ri2(Mulberry& r, num a, num b) { return std::floor(ru2(r, a, b + 1)); }
inline bool inDoy(num doy, num a, num b) { return a <= b ? (doy >= a && doy <= b) : (doy >= a || doy <= b); }
inline num gauss(num x, num mu, num sig) { num d = (x - mu) / sig; return std::exp(-d * d / 2); }
inline num smooth(num x) { x = x < 0 ? 0 : x > 1 ? 1 : x; return x * x * (3 - 2 * x); }
template<class... A> inline void announce(A...) {}   /* there is no ticker to write to */

/* ------------------------------------------------- what the voices see ---- */
struct Env {   /* the site's envNow(): everything a species needs to decide whether to sing */
  num hour = 12, el = 30, rising = 1, tF = 60, doy = 172, rdoy = 172;
  num dawn = 0, dusk = 0, day = 1, night = 0, twilight = 0, cyc = 0, gust = 0.3, solo = 0;
};
Env envNow();
struct JsWater { num stream = 0, lake = 0, marsh = 0, surf = 0, lakeSurf = 0, gulf = 0, swell = 0; };
struct JsSite {
  num lat = 45, lon = 0, coastDeg = 5, elev = 0, seed = 1;
  Str biome, base, realm, kg, coastType, key, state;
  JsWater water;
  num rocky = 0, farm = 0, town = 0, world = 0, island = 0, isle = 0;
};
struct JsWeather { num wind = 0.35, rain = 0, drip = 0, fog = 0, snow = 0, thunder = 0; };
struct JsP { num density = 0.6, wind = 0.35, space = 0.4, dub = 0, lapse = 0, now = 0, hour = 360, doy = 172; };
struct JsMigr { num big = 1; };
extern JsSite site; extern JsWeather weather; extern JsP P; extern JsMigr MIGR;
extern num MOONF; extern Str dayStr;

/* ------------------------------------------------------------ species ---- */
struct Sp;
struct ActSpec { int16_t doy0, doy1; float tMin, tMax, sunMax, dawn, day, dusk, night; };
struct SpDef {
  uint32_t id; const char* name; uint8_t g;
  float gap0, gap1, dist0, dist1; uint8_t n0, n1;
  float rev; uint8_t flags; int8_t cs;
  ActSpec A; num (*actfn)(const Env&); Buf (*gen)(const Env&, Sp&);
};
enum { SP_ECHO = 1, SP_OMNI = 2, SP_SKY = 4 };
enum { G_BIRD, G_BUG, G_FROG, G_BEAST, G_AIR, G_HUMAN, G_COUNT };
struct Sp {   /* a species' living state: its def, and what its phrases leave behind */
  const SpDef* d = nullptr;
  struct Gap { num a = 0, b = 0; bool set = false;
    Gap& operator=(const List<num>& l) { a = l[0]; b = l[1]; set = true; return *this; } } _gap;
  double _last = -1e9, _per = 0, _refr = 0, _boutUntil = 0;
  uint8_t srDiv = 1;   /* a phrase too long for the arena is rendered at half the rate, and played at half speed */
  Buf gen(const Env& e) { return d && d->gen ? d->gen(e, *this) : Buf(); }
};
Sp& SP_(Str id);
num act_of_(Str id, const Env& e);
num actSpec(const ActSpec& a, const Env& e);

/* --------------------------------------------------- generated tables ---- */
struct CsFam { float p, lat0, lat1, same, decay, refr0, refr1; };
struct CastRow { uint32_t table, key; const uint32_t* ids; };
struct KV { uint32_t k; float v[8]; };
struct GeoField { float fum, mud, boil; int ng; struct { float per0, per1, dur0, dur1; } gy[2]; };
struct SiteRec { uint8_t biome, realm, kg, coastType, coastQ, geo; uint16_t elev, flags; };
enum { SF_STREAM = 1, SF_LAKE = 2, SF_MARSH = 4, SF_SURF = 8, SF_LAKESURF = 16, SF_GULF = 32, SF_SWELL = 64, SF_ROCKY = 128,
       SF_FARM = 256, SF_TOWN = 512, SF_ISLAND = 1024, SF_ISLE = 2048, SF_WORLD = 4096, SF_ICELAND = 8192,
       SF_CALL = 16384, SF_ENCLOSED = 32768 };

/* the tables, behind accessors (defined in voices.cpp, where the generated files live) */
const SpDef* speciesTable(int* n);
/* the water, the weather, the ground (index.html: "scheduled water events", "the geothermal fields") */
Buf ev_waveBuf(num big); Buf ev_swellBuf(num); Buf ev_lapBuf(num); Buf ev_bubbleBuf(num); Buf ev_dripBuf(num);
Buf ev_thunderBuf(num far); Buf ev_geyserBuf(num dur); Buf ev_mudBuf(num); Buf ev_boilBuf(num);
const uint32_t* castList(Str table, Str key);
const KV* kvFind(const KV* t, Str k);
bool strIn(const uint32_t* set, Str s);
struct Tables {
  const KV *biomeFamily, *tempSwing, *tempAlt, *bedVeg, *irSpec, *dubState, *dubEat, *dubLong, *fogP, *kgRain, *chorusLock, *rainUS;
  const float (*dubVoicings)[6]; int nVoicings;
  const CsFam* cs; const GeoField* geo;
  const uint32_t *winterHardy, *waders, *kgNames, *biomeNames, *realmNames; const char* const* kgStr;
  const SiteRec* gridPal; const uint16_t* gridRle; const uint32_t* gridRow; int nx, ny; float deg;
};
const Tables& tables();

}  // namespace els
