// What the tube model leaves out of the sound, put back outside it: nothing here
// reaches the reed. Fitted to two real B flat clarinets together (TinySOL and the
// University of Iowa's) and to Iowa's bass; see docs/PLAN.md, PR 5.
//
// - A ring at a fixed pitch, whatever the note: about 3.4 kHz on the B flat, 2 kHz
//   on the bass. The model's mouthpiece is a plain cylinder; a real one has a chamber.
// - Weaker even harmonics in the low register, the hollow sound of a clarinet.
#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

#include "Tables.h"
#include "Tube.h"

namespace clarinet {

struct Band { double hz, db, q; };
// Two bells and a high shelf. The first two overlap: the hump they make on the B flat is 18 dB, not 25, and on the bass 8.
inline constexpr Band kRing[kInstruments][3] = {
  {{1865, -11.1, 0.97}, {3339, 25.0, 0.99}, {6400, 17.6, 1.20}},
  {{1865, -11.1, 0.97}, {3339, 25.0, 0.99}, {6400, 17.6, 1.20}},
  {{945, -11.1, 0.68}, {2573, 18.0, 0.55}, {2500, -13.3, 1.20}},
};

// How much weaker the 2nd harmonic is than the model's, dB. The 4th gets about a third of it.
inline double evensDown(int instrument, int midi) {
  if (instrument == kBass) return midi < 57 ? 5 : 0;
  const int written = midi - (instrument == kA ? 49 : 50);   // semitones above the lowest
  if (written > 18) return 0;                                // the clarion's are right as they are
  const double x[] = {0, 3, 6, 17, 18}, y[] = {6, 9, 17, 14, 17};
  int i = 0;
  while (i < 3 && written > x[i + 1]) ++i;
  return y[i] + (y[i + 1] - y[i]) * (written - x[i]) / (x[i + 1] - x[i]);
}

class Tone {
 public:
  // The only call that allocates.
  void prepare(double sampleRate) {
    rate = sampleRate;
    past.assign(static_cast<std::size_t>(rate / kLowestHz) + 8, 0.f);
  }

  void start(int instrument, int midi, double hz) {
    std::fill(past.begin(), past.end(), 0.f);
    at = 0;
    amount = (1 - std::pow(10, -evensDown(instrument, midi) / 20)) / 0.75;
    setPitch(hz);
    // The sound waits for the middle of the smoothing below, by whole samples so that it isn't dulled,
    // and as long throughout the note; with room for a bend down.
    wait = amount > 0 ? static_cast<int>(std::ceil(period / 12 * 1.13)) : 0;
    for (int i = 0; i < 3; ++i) {
      const Band& b = kRing[instrument][i];
      const double a = std::pow(10, b.db / 40), w = 2 * kPi * std::min(b.hz, 0.45 * rate) / rate, c = std::cos(w), s = std::sin(w) / (2 * b.q);
      Section& t = sections[i];
      double a0;
      if (i < 2) {
        a0 = 1 + s / a;
        t = {(1 + s * a) / a0, -2 * c / a0, (1 - s * a) / a0, -2 * c / a0, (1 - s / a) / a0};
      } else {
        const double r = 2 * std::sqrt(a) * s;
        a0 = (a + 1) - (a - 1) * c + r;
        t = {a * ((a + 1) + (a - 1) * c + r) / a0, -2 * a * ((a - 1) + (a + 1) * c) / a0, a * ((a + 1) + (a - 1) * c - r) / a0, 2 * ((a - 1) - (a + 1) * c) / a0, ((a + 1) - (a - 1) * c - r) / a0};
      }
    }
  }

  // The pitch that sounds.
  void setPitch(double hz) { period = std::min(rate / std::max(hz, kLowestHz), static_cast<double>(past.size() - 8) * 0.75); }

  double process(double x) {
    if (amount > 0) {
      past[static_cast<std::size_t>(at)] = static_cast<float>(x);
      // The sound and itself half a period ago: the odd harmonics cancel. Smoothed over a sixth of a period, which
      // leaves all of the 2nd harmonic, a third of the 4th and none of the 6th. Less of that.
      const double apart = std::min(period / 12, static_cast<double>(wait)), half = period / 2;
      const double evens = 0.125 * (ago(wait - apart) + ago(wait + apart) + ago(wait - apart + half) + ago(wait + apart + half)) + 0.25 * (ago(wait) + ago(wait + half));
      x = past[index(wait)] - amount * evens;
      if (++at == static_cast<int>(past.size())) at = 0;
    }
    for (Section& s : sections) {
      const double y = s.b0 * x + s.z1;
      s.z1 = s.b1 * x - s.a1 * y + s.z2;
      s.z2 = s.b2 * x - s.a2 * y;
      x = std::abs(y) < 1e-12 ? 0 : y;
    }
    return x;
  }

 private:
  static constexpr double kLowestHz = 30;
  struct Section { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0; };
  std::size_t index(int back) const { const int i = at - back; return static_cast<std::size_t>(i < 0 ? i + static_cast<int>(past.size()) : i); }
  double ago(double back) const {
    const int i = static_cast<int>(back);
    const double f = back - i, a = past[index(i)];
    return a + (past[index(i + 1)] - a) * f;
  }
  double rate = 48000, amount = 0, period = 100;
  int wait = 0, at = 0;
  std::vector<float> past;
  Section sections[3];
};

}  // namespace clarinet
