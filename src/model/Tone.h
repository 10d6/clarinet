// What the tube model leaves out of the sound, put back outside it: nothing here
// reaches the reed. Fitted to two real B flat clarinets together (TinySOL and the
// University of Iowa's) and to Iowa's bass; see docs/PLAN.md, PR 5.
//
// - A ring at a fixed pitch, whatever the note: about 3.4 kHz on the B flat (3.9 on its
//   throat notes), 2 kHz on the bass. The model's mouthpiece is a plain cylinder; a real one has a chamber.
// - Weaker even harmonics in the low register, the hollow sound of a clarinet.
// - What a real clarinet has above 6 kHz, where the model has next to nothing: faint tones,
//   and breath noise all the way up.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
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

// The throat notes (written F sharp to B flat, the last before the break) ring higher, and less.
inline constexpr double kThroatRingHz = 3900, kThroatRingDown = 6;
inline bool throat(int instrument, int midi) {
  const int written = midi - (instrument == kA ? 49 : 50);   // semitones above the lowest
  return instrument != kBass && written >= 14 && written <= 18;
}

// The tones above the ring are its own harmonics: the ring, squared and cubed. And the breath
// noise the model lacks (`noiseFrom`, Hz, up to 12 kHz). Levels are against the ring's, and the
// note's; `noiseLoud` is how much more noise there is at full loudness than at half.
struct Air { double squared, cubed, noise, noiseLoud, noiseFrom; };
inline constexpr Air kAir[kInstruments] = {{0.045, 0.010, 0.0062, 3.2, 7000}, {0.045, 0.010, 0.0062, 3.2, 7000}, {0.018, 0.004, 0.0110, 1.8, 3000}};

// Above this the model of the bass sizzles, 20 dB over the real one at 10 to 17 kHz.
inline constexpr double kSizzleHz = 8000;

class Tone {
 public:
  // The only call that allocates.
  void prepare(double sampleRate) {
    rate = sampleRate;
    quick = 1 - std::exp(-1 / (0.008 * rate));
    noiseScale = 1.7320508 * std::sqrt(rate / 48000);   // the same amount per Hz at any rate
    past.assign(static_cast<std::size_t>(rate / kLowestHz) + 8, 0.f);
  }

  void setAir(double amount) { air = amount; }        // of the breath noise: 1 as real players'
  void setLoudness(double l) { louder = std::pow(kAir[kind].noiseLoud, std::max(2 * l - 1, 0.0)); }

  void start(int instrument, int midi, double hz, double loudness, std::uint32_t seed) {
    kind = instrument;
    setLoudness(loudness);
    random = seed * 747796405u + 2891336453u;
    level = ringLevel = 0;
    std::fill(past.begin(), past.end(), 0.f);
    at = 0;
    amount = (1 - std::pow(10, -evensDown(instrument, midi) / 20)) / 0.75;
    setPitch(hz);
    // The sound waits for the middle of the smoothing below, by whole samples so that it isn't dulled,
    // and as long throughout the note; with room for a bend down.
    wait = amount > 0 ? static_cast<int>(std::ceil(period / 12 * 1.13)) : 0;
    ring = pass(kRing[instrument][1].hz, 0.8, kBand);
    for (int i = 0; i < 2; ++i) above[i] = pass(4600, i ? 1.31 : 0.54, kHigh);   // together, a 4th-order Butterworth
    hiss[0] = pass(kAir[instrument].noiseFrom, 0.7, kHigh);
    hiss[1] = pass(12000, 0.7, kLow);
    for (int i = 0; i < 2; ++i) sizzle[i] = pass(kSizzleHz, i ? 1.31 : 0.54, kLow);
    for (int i = 0; i < 3; ++i) {
      Band b = kRing[instrument][i];
      if (i == 1 && throat(instrument, midi)) b = {kThroatRingHz, b.db - kThroatRingDown, b.q};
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
    for (Section& s : sections) x = s.run(x);
    if (kind == kBass) x = sizzle[1].run(sizzle[0].run(x));

    level += (std::abs(x) - level) * quick;
    const double r = ring.run(x);
    ringLevel += (std::abs(r) - ringLevel) * quick;
    const double shape = std::clamp(r / (ringLevel + 1e-9), -4.0, 4.0);
    const Air& a = kAir[kind];
    const double tones = above[1].run(above[0].run(ringLevel * shape * shape * (a.squared + a.cubed * shape)));
    // A little of the noise comes in pulses, with the note.
    const double noise = hiss[1].run(hiss[0].run(white())) * a.noise * louder * air * (level + 0.1 * x);
    return x + tones + noise;
  }

 private:
  static constexpr double kLowestHz = 30;
  struct Section {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    double run(double x) {
      double y = b0 * x + z1;
      if (std::abs(y) < 1e-15) y = 0;
      z1 = b1 * x - a1 * y + z2;
      z2 = b2 * x - a2 * y;
      return y;
    }
  };
  enum Kind { kLow, kBand, kHigh };
  Section pass(double hz, double q, Kind k) const {
    const double w = 2 * kPi * std::min(hz, 0.45 * rate) / rate, c = std::cos(w), s = std::sin(w) / (2 * q), a0 = 1 + s;
    const double b1 = k == kLow ? 1 - c : k == kHigh ? -(1 + c) : 0, b0 = k == kBand ? s : std::abs(b1) / 2;
    return {b0 / a0, b1 / a0, (k == kBand ? -s : b0) / a0, -2 * c / a0, (1 - s) / a0};
  }
  double white() {
    random = random * 747796405u + 2891336453u;
    const std::uint32_t w = ((random >> ((random >> 28) + 4)) ^ random) * 277803737u;
    return (static_cast<double>((w >> 22) ^ w) / 2147483648.0 - 1) * noiseScale;
  }
  std::size_t index(int back) const { const int i = at - back; return static_cast<std::size_t>(i < 0 ? i + static_cast<int>(past.size()) : i); }
  double ago(double back) const {
    const int i = static_cast<int>(back);
    const double f = back - i, a = past[index(i)];
    return a + (past[index(i + 1)] - a) * f;
  }
  double rate = 48000, amount = 0, period = 100;
  int wait = 0, at = 0;
  std::vector<float> past;
  Section sections[3], ring, above[2], hiss[2], sizzle[2];
  double level = 0, ringLevel = 0, quick = 0.002, louder = 1, air = 1, noiseScale = 1.732;
  int kind = 0;
  std::uint32_t random = 1;
};

}  // namespace clarinet
