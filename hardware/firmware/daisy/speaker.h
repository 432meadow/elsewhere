/* speaker.h — the end of the master chain: headphones, or the 28 mm speaker.
 *
 * with headphones in, the engine's stereo passes untouched. with them out,
 * the speaker voicing takes over:
 *   - one channel: left and right are summed here (and written to both
 *     outputs, which the resistors then sum again in analog), so nothing
 *     depends on width and nothing can cancel;
 *   - a 12 dB/octave highpass at 280 Hz: a 28 mm cone cannot move what is
 *     below it, and trying only eats its excursion;
 *   - a limiter with a ceiling, to stay under what a 0.5 W speaker takes.
 *
 * switching never clicks: the output fades to silence, the voicing changes
 * while it is silent, and it fades back. amp() says when the speaker
 * amplifier's SD pin should be high; it is low at start-up and all through
 * the silent part of a switch to headphones, and rises only inside silence.
 *
 * portable (no libDaisy), so the desktop build can render it: elsewhere --speaker 1
 */
#pragma once
#include <cmath>

namespace els {

struct SpeakerConfig {
  float sampleRate = 48000;
  float highpassHz = 280, highpassQ = 0.707f;
  float ceiling = 0.5f;       /* limiter ceiling, as a fraction of the codec's full scale. trim on the built box */
  float gain = 1.0f;          /* level into the limiter (the speaker wants the quiet scenes louder than headphones do) */
  float releaseMs = 120;      /* limiter release */
  float fadeMs = 12;          /* fade out, and fade in */
  float holdMs = 40;          /* silence held between them, while the amplifier wakes or sleeps */
};

/* the jack's sense line, read once a millisecond.
 *   plugged in: the switch is open and the line rests firmly high, so "plug" needs the line high
 *               without a break for the whole debounce time.
 *   unplugged:  the line is tied through the switch to the ring, which carries the right channel.
 *               while the stereo mix is still playing, deep bass on the ring can lift the line over
 *               the pin's threshold for part of every cycle, so "no plug" must not wait for an
 *               unbroken low: it is declared once the line has been low for the debounce time in
 *               all, counting up while low and down while high.
 * until the line has said something, it is "plug": the stereo mix is the fallback. */
class JackSense {
 public:
  explicit JackSense(int debounceMs = 60) : n_(debounceMs) {}
  bool plug() const { return plug_; }
  bool poll(bool lineHigh) {
    if (lineHigh) { if (highRun_ < n_) highRun_++; if (low_ > 0) low_--; if (highRun_ >= n_) { plug_ = true; low_ = 0; } }
    else { highRun_ = 0; if (low_ < n_) low_++; if (low_ >= n_) plug_ = false; }
    return plug_;
  }
 private:
  int n_, highRun_ = 0, low_ = 0; bool plug_ = true;
};

class Speaker {
 public:
  void init(const SpeakerConfig& c) {
    cfg_ = c;
    const float w = 2 * 3.14159265f * c.highpassHz / c.sampleRate, cs = std::cos(w), al = std::sin(w) / (2 * c.highpassQ), a0 = 1 + al;
    b0_ = (1 + cs) / 2 / a0; b1_ = -(1 + cs) / a0; b2_ = b0_; a1_ = -2 * cs / a0; a2_ = (1 - al) / a0;
    rel_ = std::exp(-1 / (c.releaseMs * 0.001f * c.sampleRate));
    dFade_ = 1 / (c.fadeMs * 0.001f * c.sampleRate); hold_ = 0;
    active_ = want_ = false; fade_ = 1; z1_ = z2_ = 0; g_ = 1;
  }
  /* true = no headphones: play through the speaker. call from anywhere; the switch happens in process() */
  void set(bool speaker) { want_ = speaker; }
  bool active() const { return active_; }
  /* the amplifier's SD pin. on only while the speaker voicing is the one playing */
  bool amp() const { return active_; }

  void process(float* l, float* r, int n) {
    for (int i = 0; i < n; i++) {
      /* the switch: down to silence, change, wait, back up */
      if (hold_ > 0) hold_--;
      else if (want_ != active_) { fade_ -= dFade_;
        if (fade_ <= 0) { fade_ = 0; active_ = want_; z1_ = z2_ = 0; g_ = 1; hold_ = (int)(cfg_.holdMs * 0.001f * cfg_.sampleRate); } }
      else if (fade_ < 1) { fade_ += dFade_; if (fade_ > 1) fade_ = 1; }
      if (!active_) { l[i] *= fade_; r[i] *= fade_; continue; }
      const float x = 0.5f * (l[i] + r[i]) * cfg_.gain;
      float y = b0_ * x + z1_; z1_ = b1_ * x - a1_ * y + z2_; z2_ = b2_ * x - a2_ * y;
      /* the limiter: the gain drops at once to whatever keeps this sample under the ceiling, and recovers slowly */
      const float a = std::fabs(y), need = a > cfg_.ceiling ? cfg_.ceiling / a : 1;
      g_ = need < g_ ? need : 1 - (1 - g_) * rel_;
      if (g_ > need) g_ = need;
      y *= g_ * fade_;
      l[i] = r[i] = y;
    }
  }

 private:
  SpeakerConfig cfg_;
  float b0_ = 1, b1_ = 0, b2_ = 0, a1_ = 0, a2_ = 0, z1_ = 0, z2_ = 0;
  float g_ = 1, rel_ = 0.999f, fade_ = 1, dFade_ = 0.002f; int hold_ = 0;
  volatile bool want_ = false; bool active_ = false;
};

}  // namespace els
