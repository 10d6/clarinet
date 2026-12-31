// What the player does: how to blow each note at a loudness, and how a note is
// started and stopped. Follows instrument-research's clarinet_play.py.
#pragma once

#include <algorithm>
#include <cmath>

#include "Tube.h"
#include "Tuning.h"

namespace clarinet {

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

// The bass's top two notes need wider lips than the others and stop if blown harder. So
// they have one loudness, for now (docs/PLAN.md, PR 7).
inline constexpr int kBassTop = 69;
inline constexpr double kBassTopOpening[2] = {1.0, 1.14}, kBassTopMargin = 0.02;   // mm; a fraction

// loudness: 0 = pp, 0.5 = mf, 1 = ff.
inline Hold holdFor(int instrument, int midi, double loudness) {
  const Setting* s = kSettings[instrument][columnOf(instrument, midi).clarion];
  const double y = std::clamp(loudness, 0.0, 1.0) * 2;
  const int i = y < 1 ? 0 : 1;
  const double part = y - i;
  double opening = s[i].opening + (s[i + 1].opening - s[i].opening) * part;
  double margin = s[i].margin * std::pow(s[i + 1].margin / s[i].margin, part);
  if (instrument == kBass && midi >= kBassTop) {
    opening = std::max(opening, kBassTopOpening[midi - kBassTop]);
    margin = std::min(margin, kBassTopMargin);
  }
  return {threshold(instrument, midi, opening) * (1 + margin), opening * 1e-3};
}

// A real player's pitch at pp and ff, in cents from mf: louder is flatter, mostly. Medians of the University of
// Iowa's B flat and bass, low register and clarion (instrument-research's clarinet KB, 6.1).
struct Lean { double soft, loud; };
inline constexpr Lean kLean[kInstruments][2] = {{{15, 2}, {10, 2}}, {{15, 2}, {10, 2}}, {{3, -2}, {6, -8}}};

// The player's tuning: a ratio for `start` and `moveTo` that sounds `asked` cents from the note's
// nominal pitch. steady: 1 = the same at every loudness; 0 = as far off when soft or loud as a real player's.
inline double ratioFor(int instrument, int midi, double asked, double loudness, double steady) {
  const Pitch& p = kPitch[instrument][midi - kRanges[instrument].lowest];
  const double l = std::clamp(loudness, 0.0, 1.0), y = l * 4;
  const int i = std::min(static_cast<int>(y), 3);
  const double off = p.off[i] + (p.off[i + 1] - p.off[i]) * (y - i);
  const Lean& lean = kLean[instrument][columnOf(instrument, midi).clarion];
  const double lets = (1 - steady) * (l < 0.5 ? lean.soft * (1 - 2 * l) : lean.loud * (2 * l - 1));
  return std::exp2((asked + lets - off) / (1 + p.pull) / 1200);
}

// How a note is begun and held. The defaults are a machine's: nothing random.
struct Style {
  double tongue = 1;   // 0 breathed, over 30 ms; 1 as the research tongues; up to 1.5, harder
  double noise = 0;    // breath noise: 1 as in the research
};
inline constexpr double kBreathedRise = 0.03;   // s
// As a note starts the breath swings a little at the note's own pitch, so that it is
// going before another resonance can take over. The research has nothing like it, and its
// top notes often drop to the low register. A device, not something measured on a player.
struct Nudge { double depth, periods, longest; };   // longest: s
inline constexpr Nudge kNudge[kInstruments] = {{0.25, 20, 0.05}, {0.25, 20, 0.05}, {0.5, 20, 0.15}};
inline constexpr double kHardExtra = 0.4;           // more breath in the hardest tongue, a fraction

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
    const double t = std::clamp(style.tongue, 0.0, 1.0), hard = std::clamp(style.tongue - 1, 0.0, 0.5) * 2;
    rise = kBreathedRise * std::pow(kTongueRise / kBreathedRise, t);
    extra = (t * kTongueExtra + hard * kHardExtra) * (1 - std::clamp(loudness, 0.0, 1.0));
    nudgeTime = std::min(kNudge[instrument].periods / nominalHz(midi), kNudge[instrument].longest);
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
      h.breath *= std::max(1 - stopping / fall, 0.0);   // straight down: a gentler start is heard as a late key-up
    }
    h.nudge = kNudge[instrument].depth * std::max(1 - time / nudgeTime, 0.0);
    return h;
  }

 private:
  double rate = 3000;
  int instrument = 0, midi = 60;
  Hold now, goal;
  int left = 0;
  double time = 0, rise = 0.004, extra = 0, nudgeTime = 0.02;
  double stopping = -1, fall = 0;
};

}  // namespace clarinet
