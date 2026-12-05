/* natives.inc — the site's dsp primitives, ported by hand, line for line.
 * (index.html, "dsp": lpA hpA bpA noiseA normA scaleA addTo env3 gapN cat
 * tone rasp pulses, and A(), the activity curve.) included by the generated
 * voices.inc right after `struct Obj`, whose fields are the option keys. */

/* in-place one-pole filters + a biquad bandpass, as on the site */
static inline Buf lpA(Buf x, num fc) {
  const num a = std::exp(-2 * PI_ * fc / SR); num y = 0;
  for (int i = 0; i < x.n; i++) { y = a * y + (1 - a) * x.p[i]; x.p[i] = (float)y; }
  return x;
}
static inline Buf hpA(Buf x, num fc) {
  const num a = std::exp(-2 * PI_ * fc / SR); num lp = 0;
  for (int i = 0; i < x.n; i++) { lp = a * lp + (1 - a) * x.p[i]; x.p[i] = (float)(x.p[i] - lp); }
  return x;
}
static inline Buf bpA(Buf x, num fc, num q = NAN_) {
  const num w = 2 * PI_ * (fc < SR * 0.45 ? fc : SR * 0.45) / SR, al = std::sin(w) / (2 * q),
            b0 = al, b2 = -al, a0 = 1 + al, a1 = -2 * std::cos(w), a2 = 1 - al;
  Buf y = f32_(x.n); num x1 = 0, x2 = 0, y1 = 0, y2 = 0;
  const num ia0 = 1 / a0;
  for (int i = 0; i < x.n; i++) { const num xi = x.p[i], v = (b0 * xi + b2 * x2 - a1 * y1 - a2 * y2) * ia0;
    x2 = x1; x1 = xi; y2 = y1; y1 = v; y.p[i] = (float)v; }
  return y;
}
static inline Buf noiseA(num n) { Buf x = f32_(n);
  for (int i = 0; i < x.n; i++) x.p[i] = (float)(rnd() * 2 - 1); return x; }
static inline Buf normA(Buf x, num peak = 1) { float m = 0;
  for (int i = 0; i < x.n; i++) { const float a = std::fabs(x.p[i]); if (a > m) m = a; }
  if (m > 0) { const float g = (float)(peak / m); for (int i = 0; i < x.n; i++) x.p[i] *= g; } return x; }
static inline Buf scaleA(Buf x, num g) { const float gf = (float)g; for (int i = 0; i < x.n; i++) x.p[i] *= gf; return x; }
static inline Buf addTo(Buf dst, Buf src, num at = 0) {
  const int a = (int)at; int n = dst.n - a; if (src.n < n) n = src.n;
  for (int i = 0; i < n; i++) if (a + i >= 0) dst.p[a + i] += src.p[i];
  return dst;
}
static inline Buf env3(Buf x, num atk, num rel, num decay = 0) {
  const int n = x.n;
  int na = (int)(atk * SR); if (na < 1) na = 1;
  int nr = (int)(rel * SR); if (nr < 1) nr = 1;
  for (int i = 0; i < na && i < n; i++) x.p[i] *= (float)((num)i / na);
  for (int i = 0; i < nr && i < n; i++) x.p[n - 1 - i] *= (float)((num)i / nr);
  if (tru_(decay)) for (int i = 0; i < n; i++) x.p[i] *= (float)(1 - decay * ((num)i / n));
  return x;
}
static inline Buf gapN(num d) { const num n = trunc_(d * SR); return f32_(n > 1 ? n : 1); }

/* cat(a, b, ...parts): any mix of buffers and lists of buffers */
static inline int catLen_() { return 0; }
template<class... R> static inline int catLen_(const Buf& b, const R&... r);
template<class... R> static inline int catLen_(const List<Buf>& l, const R&... r) { int n = 0; for (const Buf& b : l) n += b.n; return n + catLen_(r...); }
template<class... R> static inline int catLen_(const Buf& b, const R&... r) { return b.n + catLen_(r...); }
static inline void catPut_(float*) {}
template<class... R> static inline void catPut_(float* at, const Buf& b, const R&... r);
template<class... R> static inline void catPut_(float* at, const List<Buf>& l, const R&... r) {
  for (const Buf& b : l) { if (b.n) std::memcpy(at, b.p, (size_t)b.n * sizeof(float)); at += b.n; } catPut_(at, r...); }
template<class... R> static inline void catPut_(float* at, const Buf& b, const R&... r) {
  if (b.n) std::memcpy(at, b.p, (size_t)b.n * sizeof(float)); catPut_(at + b.n, r...); }
template<class... R> static inline Buf cat(const R&... r) {
  Buf x = f32_(catLen_(r...));
  if (x.n == catLen_(r...)) catPut_(x.p, r...);   /* (a clipped allocation means the arena overflowed) */
  return x;
}

/* the bird-note primitive: a whistle following a pitch contour */
static Buf tone(num dur, const List<List<num>>& pts, const Obj& o = Obj()) {
  num nn = trunc_(dur * SR); if (!(nn > 8)) nn = 8;
  Buf x = f32_(nn); const int n = x.n;
  const List<num> harm = tru_(o.harm) ? o.harm : mk_(1.0, 0.12);
  num hsum = 0; for (num a : harm) hsum += a;
  const num vibR = tru_(o.vib) ? o.vib[0] : 0, vibC = tru_(o.vib) ? o.vib[1] : 0;
  num ph = 0, fsum = 0; int seg = 0;
  const num w0 = 2 * PI_ / SR, ihs = 1 / hsum;
  const int nh = harm.n;
  for (int i = 0; i < n; i++) {
    const num tf = (num)i / n;
    while (seg < pts.n - 2 && tf > pts.p[seg + 1][0]) seg++;
    const num t0 = pts[seg][0], f0 = pts[seg][1], t1 = pts[seg + 1][0], f1 = pts[seg + 1][1];
    num u = (tf - t0) / (t1 - t0 > 1e-6 ? t1 - t0 : 1e-6); u = u < 0 ? 0 : u > 1 ? 1 : u;
    num f = f0 + (f1 - f0) * u;
    if (vibR != 0) f *= fpow(2, vibC / 1200 * fsin(vibR * w0 * i));
    fsum += f; ph += w0 * f;
    num s = 0;
    for (int k = 0; k < nh; k++) s += harm.p[k] * fsin((k + 1) * ph);
    x.p[i] = (float)(s * ihs);
  }
  if (tru_(o.noise)) {
    const num fm = fsum / n;
    Buf nz = normA(bpA(noiseA(n), tru_(o.nfc) ? o.nfc : fm * 1.4, tru_(o.nq) ? o.nq : 1.2));
    for (int i = 0; i < n; i++) x.p[i] = (float)(x.p[i] * (1 - o.noise) + nz.p[i] * o.noise);
  }
  return env3(x, def_(o.atk) ? o.atk : 0.006, def_(o.rel) ? o.rel : 0.03, def_(o.decay) ? o.decay : 0.25);
}
/* a noisy rasp/buzz: bandpassed noise, optional AM, sine-window */
static Buf rasp(num dur, num fc, num q = NAN_, const Obj& o = Obj()) {
  num nn = trunc_(dur * SR); if (!(nn > 8)) nn = 8;
  Buf x = bpA(noiseA(nn), fc, def_(q) ? q : 1); const int n = x.n;
  if (tru_(o.am)) { const num d = def_(o.amd) ? o.amd : 1, ph = ru(0, 6.28), w = 2 * PI_ * o.am / SR;
    for (int i = 0; i < n; i++) x.p[i] *= (float)fpow(0.5 + 0.5 * fsin(w * i + ph), d); }
  const num win = def_(o.win) ? o.win : 0.7;
  for (int i = 0; i < n; i++) x.p[i] *= (float)fpow(fsin(PI_ * i / n), win);
  return normA(x);
}
/* a train of short pulses (rattles, drums, clatter);
   accel > 1 : the train slows down, < 1 : it speeds up */
template<class F> static Buf pulses(num count, num rate, F mk, const Obj& o = Obj()) {
  const num accel = def_(o.accel) ? o.accel : 1, jit = def_(o.jit) ? o.jit : 0.05;
  List<Buf> parts = List<Buf>::empty();
  for (num k = 0; k < count; k++) {
    Buf pulse = mk(k); parts.push(pulse);
    const num per = (1 / rate) * fpow(accel, k / (count - 1 > 1 ? count - 1 : 1));
    const num g = per * (1 + ru(-jit, jit)) - pulse.n / SR;
    parts.push(gapN(g > 0.001 ? g : 0.001));
  }
  return cat(parts);
}

/* A(o): the activity curve of a species, as a function of the hour's env */
struct ActA {
  ActSpec s;
  num operator()(const Env& e) const { return actSpec(s, e); }
};
static inline ActA A(const Obj& o) {
  ActA a;
  a.s.doy0 = tru_(o.doy) ? (int16_t)o.doy[0] : -1; a.s.doy1 = tru_(o.doy) ? (int16_t)o.doy[1] : -1;
  a.s.tMin = (float)o.tMin; a.s.tMax = (float)o.tMax; a.s.sunMax = (float)o.sunMax;
  a.s.dawn = def_(o.dawn) ? (float)o.dawn : 0; a.s.day = def_(o.day) ? (float)o.day : 0;
  a.s.dusk = def_(o.dusk) ? (float)o.dusk : 0; a.s.night = def_(o.night) ? (float)o.night : 0;
  return a;
}
