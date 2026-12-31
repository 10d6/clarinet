// What the player does: how to blow each note at a loudness, and how a note is
// started and stopped. Follows instrument-research's clarinet_play.py.
#pragma once

#include <algorithm>
#include <cmath>

#include "Tube.h"

namespace clarinet {

inline double nominalHz(int midi) { return 440 * std::exp2((midi - 69) / 12.0); }

inline bool playable(int instrument, int midi) {
  return instrument >= 0 && instrument < kInstruments && midi >= kRanges[instrument].lowest && midi <= kRanges[instrument].highest;
}

inline const AirColumn& columnOf(int instrument, int midi) { return kRanges[instrument].columns[midi - kRanges[instrument].lowest]; }

// The lowest breath (Pa) that sounds a note with the lips this far open (mm).
inline double threshold(int instrument, int midi, double opening) {
  const Lips& lips = kLips[instrument];
  const int* t = kRanges[instrument].threshold[midi - kRanges[instrument].lowest];
  int i = 0;
  while (i < lips.openings - 2 && opening > lips.opening[i + 1]) ++i;
  // Where a note never sounds, three quarters of what shuts the reed: as far as the search went.
  const auto at = [&](int k) { return t[k] ? t[k] : 0.75e-3 * kReeds[instrument].stiffness * lips.opening[k]; };
  const double part = std::clamp((opening - lips.opening[i]) / (lips.opening[i + 1] - lips.opening[i]), 0.0, 1.0);
  return at(i) + (at(i + 1) - at(i)) * part;
}

// loudness: 0 = pp, 0.5 = mf, 1 = ff.
inline Hold holdFor(int instrument, int midi, double loudness) {
  const Setting* s = kSettings[instrument][columnOf(instrument, midi).clarion];
  const double y = std::clamp(loudness, 0.0, 1.0) * 2;
  const int i = y < 1 ? 0 : 1;
  const double part = y - i, opening = s[i].opening + (s[i + 1].opening - s[i].opening) * part;
  const double margin = s[i].margin * std::pow(s[i + 1].margin / s[i].margin, part);
  return {threshold(instrument, midi, opening) * (1 + margin), opening * 1e-3};
}

// How a note is begun and held. The defaults are a machine's: nothing random.
struct Style {
  double tongue = 1;   // 0 breathed, over 30 ms; 1 as the research tongues
  double noise = 0;    // breath noise: 1 as in the research
};
inline constexpr double kBreathedRise = 0.03;   // s

inline double risen(double x) { return 0.5 - 0.5 * std::cos(kPi * std::clamp(x, 0.0, 1.0)); }

// One note in time. `next` gives the breath and lips at each step of the control rate.
class Note {
 public:
  void setRate(double controlRate) { rate = controlRate; }

  void start(int instrument_, int midi_, double loudness, const Style& style) {
    instrument = instrument_;
    midi = midi_;
    now = goal = holdFor(instrument, midi, loudness);
    left = 0;
    time = 0;
    stopping = -1;
    const double t = std::clamp(style.tongue, 0.0, 1.0);
    rise = kBreathedRise * std::pow(kTongueRise / kBreathedRise, t);
    extra = t * kTongueExtra * (1 - std::clamp(loudness, 0.0, 1.0));
  }

  void moveTo(double loudness, double seconds) {
    goal = holdFor(instrument, midi, loudness);
    left = std::max(static_cast<int>(std::lround(seconds * rate)), 1);
  }

  void stop(double seconds) {
    if (stopping >= 0) return;
    stopping = 0;
    fall = std::max(seconds, 1 / rate);
  }
  bool blowing() const { return stopping < fall; }

  Hold next() {
    time += 1 / rate;
    if (left > 0) {
      now.breath += (goal.breath - now.breath) / left;
      now.opening += (goal.opening - now.opening) / left;
      --left;
    }
    Hold h = now;
    h.breath *= risen(time / rise) * (1 + extra * std::exp(-time / kTongueFade));
    if (stopping >= 0) {
      stopping += 1 / rate;
      h.breath *= 1 - risen(stopping / fall);
    }
    return h;
  }

 private:
  double rate = 3000;
  int instrument = 0, midi = 60;
  Hold now, goal;
  int left = 0;
  double time = 0, rise = 0.004, extra = 0;
  double stopping = -1, fall = 0;
};

}  // namespace clarinet
