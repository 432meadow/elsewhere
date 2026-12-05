/* knobs.h — six ordinary pots and a latching button, behind one small door.
 *
 * the engine never sees an ADC. it sees KnobSource::raw(i) in 0..1, and what
 * comes out of Knobs::read() as Controls. if a knob is ever read some other
 * way, only a new KnobSource is written.
 *
 * each knob: calibrate to its real travel, smooth (one pole), then a dead band,
 * so ADC noise cannot walk a value back and forth across a scene boundary.
 * what the two ends of each knob mean is a named constant in KnobConfig.
 *
 * portable: no libDaisy in here, so the host can test it (host/knobtest.cpp).
 */
#pragma once
#include <cmath>
#include "../core/engine.h"

namespace els {

enum { K_VOLUME, K_DENSITY, K_LAT, K_LON, K_SEASON, K_TIME, K_COUNT };

struct KnobSource {
  virtual float raw(int knob) = 0;      /* 0..1 of the ADC's range */
  virtual bool button() = 0;            /* the latching dub button: true = pushed in */
  virtual ~KnobSource() {}
};

struct KnobConfig {
  /* ---- what the ends of each knob mean: fully left, fully right ---- */
  float latLeft = -90, latRight = 90;       /* south pole .. north pole */
  float latPole = 0.02f;                    /* this much travel at each end is the pole itself */
  float lonLeft = -180, lonRight = 180;     /* Greenwich at centre; the seam is the mid-Pacific date line */
  float seasonLeft = 0, seasonRight = 1;    /* 1 January .. 31 December, as a fraction of the year */
  float timeLeft = 0.0f, timeRight = 1.0f;  /* fractions of a day: midnight, through noon at centre, to midnight */
  float volumeCurve = 2;                    /* a linear pot made to sound even: volume = travel ^ this */

  /* ---- how the knobs are read ---- */
  float pollHz = 1000;                      /* how often read() is called */
  float smoothMs = 40;                      /* smoothing time constant */
  float band = 0.0035f;                     /* dead band, as a fraction of travel (about 1.3 degrees of longitude) */
  float lo = 0.02f, hi = 0.98f;             /* the last 2 % of travel at each end counts as the end: a pot's track has some resistance
                                               left at its stops (up to a per cent or so), and midnight, 31 December, silence and
                                               density 0 must all be reachable on any pot */
  int buttonDebounce = 20;                  /* polls the button must hold before it counts */
};

class Knobs {
 public:
  void init(const KnobConfig& c) { cfg_ = c; k_ = 1 - std::exp(-1000.0f / (c.pollHz * c.smoothMs)); first_ = true; }

  /* call at pollHz. returns the controls the engine should have now */
  Controls read(KnobSource& src) {
    for (int i = 0; i < K_COUNT; i++) {
      float x = (src.raw(i) - cfg_.lo) / (cfg_.hi - cfg_.lo); x = x < 0 ? 0 : x > 1 ? 1 : x;
      if (first_) { f_[i] = out_[i] = x; continue; }
      f_[i] += (x - f_[i]) * k_;
      const float d = f_[i] - out_[i];
      if (d > cfg_.band) out_[i] = f_[i] - cfg_.band; else if (d < -cfg_.band) out_[i] = f_[i] + cfg_.band;
      /* the ends must still be reachable through the dead band */
      if (f_[i] < cfg_.band) out_[i] = 0; else if (f_[i] > 1 - cfg_.band) out_[i] = 1;
    }
    const bool b = src.button();
    if (first_) { dub_ = b; cnt_ = 0; }
    else if (b != dub_) { if (++cnt_ >= cfg_.buttonDebounce) { dub_ = b; cnt_ = 0; } } else cnt_ = 0;
    first_ = false;

    Controls c;
    c.volume = std::pow(out_[K_VOLUME], cfg_.volumeCurve);
    c.density = out_[K_DENSITY];
    { float y = (out_[K_LAT] - cfg_.latPole) / (1 - 2 * cfg_.latPole); y = y < 0 ? 0 : y > 1 ? 1 : y;
      c.lat = cfg_.latLeft + (cfg_.latRight - cfg_.latLeft) * y; }
    c.lon = cfg_.lonLeft + (cfg_.lonRight - cfg_.lonLeft) * out_[K_LON];
    { const float s = cfg_.seasonLeft + (cfg_.seasonRight - cfg_.seasonLeft) * out_[K_SEASON]; c.season = s > 0.9999f ? 0.9999f : s; }
    { float t = cfg_.timeLeft + (cfg_.timeRight - cfg_.timeLeft) * out_[K_TIME]; t -= std::floor(t); c.tod = t >= 1 ? 0 : t; }
    c.dub = dub_;
    return c;
  }
  float value(int i) const { return out_[i]; }

 private:
  KnobConfig cfg_; float k_ = 0.02f; bool first_ = true;
  float f_[K_COUNT] = {}, out_[K_COUNT] = {};
  bool dub_ = false; int cnt_ = 0;
};

}  // namespace els
