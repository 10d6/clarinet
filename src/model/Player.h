// What the player does: how to blow each note at a loudness, and how a note is
// started and stopped. Follows instrument-research's clarinet_play.py.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "Loudness.h"
#include "Tube.h"
#include "Tuning.h"

namespace clarinet {

inline bool playable(int instrument, int midi) {
  return instrument >= 0 && instrument < kInstruments && midi >= kRanges[instrument].lowest && midi <= kRanges[instrument].highest;
}

inline const AirColumn& columnOf(int instrument, int midi) { return kRanges[instrument].columns[midi - kRanges[instrument].lowest]; }

inline constexpr int kBreak[kInstruments] = {69, 68, 57};   // the lowest note of the clarion

// The lowest breath (Pa) that sounds a note with the lips this far open (mm).
inline double threshold(int instrument, int midi, double opening) {
  const Lips& lips = kLips[instrument];
  const int* t = kRanges[instrument].threshold[midi - kRanges[instrument].lowest];
  int below = -1, above = -1;   // the nearest openings at which the note sounds: a few have gaps
  for (int i = 0; i < lips.openings; ++i) {
    if (!t[i]) continue;
    if (lips.opening[i] <= opening) below = i;
    else if (above < 0) above = i;
  }
  // Where a note never sounds, three quarters of what shuts the reed: as far as the search went.
  if (below < 0 && above < 0) return 0.75e-3 * kReeds[instrument].stiffness * opening;
  if (below < 0) return t[above];
  if (above < 0) return t[below] * std::max(opening / lips.opening[below], 1.0);   // roughly in proportion
  return t[below] + (t[above] - t[below]) * (opening - lips.opening[below]) / (lips.opening[above] - lips.opening[below]);
}

// How the player goes from softest to loudest, for the low register and the clarion: the lips' opening
// (mm) and the breath over the threshold (a fraction) at effort 0, 0.5 and 1. The research has two sets that
// meet at the break and blows the loud clarion at twice its threshold, which made it 20 dB too bright on top.
// Here loud is wide lips and little more breath, for every note (docs/PLAN.md, PR 4).
struct Effort { double opening[3], margin[3]; };
inline constexpr Effort kEffort[kInstruments][2] = {
  {{{0.30, 0.30, 1.05}, {0.01, 0.20, 0.25}}, {{0.30, 0.60, 1.05}, {0.01, 0.14, 0.18}}},
  {{{0.30, 0.30, 1.05}, {0.01, 0.20, 0.25}}, {{0.30, 0.60, 1.05}, {0.01, 0.14, 0.18}}},
  {{{0.35, 0.60, 1.48}, {0.22, 0.42, 0.50}}, {{0.85, 1.10, 1.48}, {0.20, 0.28, 0.42}}},
};
inline constexpr int kBlend = 4;   // semitones to each side of the break over which one set becomes the other

// The B flat's and A's top four notes turn harsh if blown harder than this; and with the lips wider than this,
// the topmost has no threshold to go by (docs/PLAN.md, PR 4).
inline constexpr int kTopNotes = 4;
inline constexpr double kTopMargin = 0.09, kTopOpening = 0.75;   // a fraction; mm

// From the last note before the break up, too much breath for the lips' opening makes the B flat's and A's reed
// vibrate at a second pitch too: stray tones and noise, without the note failing (docs/PLAN.md, PR 5). The most
// that is clean, a fraction over the threshold, at 0.3 mm and for each mm more. The top notes stand less.
inline constexpr int kCleanFrom = 18;   // semitones above the lowest note
inline bool upper(int instrument, int midi) { return instrument != kBass && midi >= kRanges[instrument].lowest + kCleanFrom; }
// The tube's share of a player's breath noise by loudness: all at ff, and this many dB less at pp. The
// rest is Tone.h's, which is as even as a real one's; the tube's has too much at 3 to 5 kHz and above 12.
inline constexpr double kTubeNoiseSoft = -14;
inline bool quietTube(int instrument, int midi) { return upper(instrument, midi) || (instrument == kBass && midi >= kBreak[kBass]); }
inline constexpr double kUpperNoise = 0.04;   // from the break up, of the breath noise in the tube: the ring and Voicing.h would raise it to a narrow hiss at 3 kHz. Tone.h's breath is enough
inline constexpr double kCleanMargin = 0.03, kCleanSlope = 0.25, kCleanTopSlope = 0.17, kCleanMost = 0.18;

// The bass's reed shuts only with this much breath, a fraction over the threshold, by the lips' opening. Under it the tone has next to
// nothing above 1.5 kHz, and as the player crosses it all of that comes at once; so he is always over it, and soft notes are
// darkened by Voicing.h (docs/PLAN.md, PR 8).
inline double bassShuts(int midi, double opening) {
  if (midi >= kBreak[kBass]) return std::max(0.18 + 0.25 * (opening - 0.9), 0.15);
  return opening < 0.45 ? 0.22 + 1.4 * (opening - 0.35) : std::min(0.36 + 0.3 * (opening - 0.45), 0.44);
}

// The bass's top three notes need the lips at least this far apart, mm, and stand no more breath than this, a fraction over the
// threshold. The topmost's threshold isn't in the research's tables: Pa with the lips 1.1 mm apart, and for each mm more.
inline constexpr int kBassTop = 68;
inline constexpr double kBassTopOpening[3] = {1.15, 1.38, 1.38}, kBassTopMargin[3] = {0.22, 0.12, 0.14};
inline constexpr double kBassTopBreath = 5000, kBassTopSlope = 2635;

inline Hold holdAt(int instrument, int midi, double effort) {
  const Effort &low = kEffort[instrument][0], &high = kEffort[instrument][1];
  const double y = std::clamp(effort, 0.0, 1.0) * 2;
  const int i = y < 1 ? 0 : 1;
  const double part = y - i, x = std::clamp((midi - (kBreak[instrument] - 0.5)) / (2.0 * kBlend) + 0.5, 0.0, 1.0);
  const auto mix = [](double a, double b, double t) { return a + (b - a) * t; };
  double opening = mix(mix(low.opening[i], low.opening[i + 1], part), mix(high.opening[i], high.opening[i + 1], part), x);
  double margin = std::exp(mix(mix(std::log(low.margin[i]), std::log(low.margin[i + 1]), part), mix(std::log(high.margin[i]), std::log(high.margin[i + 1]), part), x));
  if (instrument != kBass && midi > kRanges[instrument].highest - kTopNotes) margin = std::min(margin, kTopMargin);
  if (instrument != kBass && midi == kRanges[instrument].highest) opening = std::min(opening, kTopOpening);
  if (upper(instrument, midi)) {
    const double slope = midi > kRanges[instrument].highest - kTopNotes ? kCleanTopSlope : kCleanSlope;
    margin = std::min({margin, kCleanMargin + slope * (opening - 0.3), kCleanMost});
  }
  if (instrument == kBass) margin = std::max(margin, bassShuts(midi, opening));
  if (instrument == kBass && midi == kBassTop - 1) opening = std::max(opening, 0.9);
  if (instrument == kBass && midi >= kBassTop) {
    opening = std::max(opening, kBassTopOpening[midi - kBassTop]);
    margin = std::min(margin, kBassTopMargin[midi - kBassTop]);
    if (midi == kRanges[kBass].highest) return {(kBassTopBreath + kBassTopSlope * (opening - 1.1)) * (1 + margin), opening * 1e-3};
  }
  return {threshold(instrument, midi, opening) * (1 + margin), opening * 1e-3};
}

// loudness: 0 = pp, 0.5 = mf, 1 = ff. Equal steps sound equally far apart, on every note.
inline Hold holdFor(int instrument, int midi, double loudness) {
  const Loudness& t = kLoudness[instrument][midi - kRanges[instrument].lowest];
  const double y = std::clamp(loudness, 0.0, 1.0) * (kLoudnessSteps - 1);
  const int i = std::min(static_cast<int>(y), kLoudnessSteps - 2);
  Hold h = holdAt(instrument, midi, t.effort[i] + (t.effort[i + 1] - t.effort[i]) * (y - i));
  h.gain = std::pow(10, (t.gain[i] + (t.gain[i + 1] - t.gain[i]) * (y - i)) / 20);
  h.sound = t.sound[i] + (t.sound[i + 1] - t.sound[i]) * (y - i);
  return h;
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

// The pitch that sounds, in Hz, with the tube at this ratio.
inline double soundingHz(int instrument, int midi, double ratio, double loudness) {
  const Pitch& p = kPitch[instrument][midi - kRanges[instrument].lowest];
  const double y = std::clamp(loudness, 0.0, 1.0) * 4;
  const int i = std::min(static_cast<int>(y), 3);
  return nominalHz(midi) * std::exp2(std::log2(ratio) * (1 + p.pull) + (p.off[i] + (p.off[i + 1] - p.off[i]) * (y - i)) / 1200);
}

// Random movement without corners: about 0 by 1 (rms), turning every `seconds` or so.
class Drift {
 public:
  void start(double seconds, double ticksPerSecond, std::uint32_t& random) {
    by = 1 - std::exp(-1 / (seconds * ticksPerSecond));
    size = 2 / std::sqrt(by);
    first = flat(random);
    now = first;
  }
  double value() const { return now; }
  double next(std::uint32_t& random) {
    first += (flat(random) * size - first) * by;
    return now += (first - now) * by;
  }
 private:
  static double flat(std::uint32_t& random) {   // rms 1
    random = random * 747796405u + 2891336453u;
    const std::uint32_t w = ((random >> ((random >> 28) + 4)) ^ random) * 277803737u;
    return (static_cast<double>((w >> 22) ^ w) / 2147483648.0 - 1) * 1.7320508;
  }
  double by = 0.01, size = 20, first = 0, now = 0;
};

// A vibrato of the lips: looser is flatter, and a little louder and brighter. Clarinettists in orchestras hardly use one
// and no recording of one has been measured, so this is a design.
struct Vibrato { double depth = 0, rate = 5, delay = 0.3; };   // 1 is 20 cents either way; Hz; s from the start, then it grows
inline constexpr double kVibratoCents = 20, kVibratoLoudness = 0.05, kVibratoGrows = 0.4;

// A held note is never still. Measured on Iowa's B flat (150 held notes, trends taken out): the level moves by 0.2 dB, 0.4 at pp,
// and the pitch by 0.3 to 1.2 cents, each way for 0.1 to 0.2 s. The level's comes with the odd harmonics' (3rd 0.3 dB, 5th 0.5, 7th 1),
// so it is the player's effort that moves: here, the loudness asked for. Tone.h has what each harmonic does by itself.
inline constexpr double kWanderLoudness = 0.01, kWanderLoudnessSoft = 0.034, kWanderCents = 0.8, kWanderTime = 0.075, kWanderSlowTime = 0.5;

class Life {
 public:
  double loudness = 0, cents = 0;   // what to add now

  void start(double ticksPerSecond, std::uint32_t seed) {
    rate = ticksPerSecond;
    random = seed * 2654435761u + 12345u;
    effort.start(kWanderTime, rate, random);
    slow.start(kWanderSlowTime, rate, random);
    lips.start(kWanderTime, rate, random);
    uneven.start(kWanderSlowTime, rate, random);
    loudness = cents = time = phase = 0;
  }
  bool moves() const { return wander > 0 || vibrato.depth > 0 || loudness != 0 || cents != 0; }
  void tick(double base) {
    time += 1 / rate;
    const double in = wander * std::min(time / 0.2, 1.0), soft = std::max(1 - 2 * base, 0.0);   // the start is the tongue's
    loudness = in * (kWanderLoudness + (kWanderLoudnessSoft - kWanderLoudness) * soft * soft) * (0.85 * effort.next(random) + 0.7 * slow.next(random));
    cents = in * kWanderCents * lips.next(random);
    const double odd = uneven.next(random), grown = std::clamp((time - vibrato.delay) / kVibratoGrows, 0.0, 1.0);
    if (vibrato.depth > 0 && grown > 0) {
      phase += vibrato.rate * (1 + 0.04 * odd) / rate;
      phase -= std::floor(phase);
      const double swing = vibrato.depth * grown * (1 + 0.12 * odd) * std::sin(2 * kPi * phase);
      cents += kVibratoCents * swing;
      loudness -= kVibratoLoudness * swing;
    }
  }
  double wander = 0;
  Vibrato vibrato;

 private:
  double rate = 750, time = 0, phase = 0;
  Drift effort, slow, lips, uneven;
  std::uint32_t random = 1;
};

// How a note is begun and held. The defaults are a machine's: nothing random.
struct Style {
  double tongue = 1;   // 0 breathed, over 30 ms; 1 an ordinary tongue; up to 1.5, with an accent
  double noise = 0;    // breath noise: 1 as much as real players'
  bool tone = true;             // false: the bare model, without Tone.h, for tests
  const Hold* hold = nullptr;   // instead of the tables', for tests and fitting
  bool voiced = true;           // false: without Voicing.h, for fitting
  double wander = 0;            // how unsteady a held note is: 1 as a recorded player's
  Vibrato vibrato{};
};
inline constexpr double kBreathedRise = 0.03, kTonguedRise = 0.016;   // s
inline constexpr double kSoftRise = 0.6;   // and how much longer at pp: there is less air to cover the tube's ringing, and players are gentler
// As a note starts the breath swings a little at the note's own pitch, so that it is
// going before another resonance can take over. The research has nothing like it, and its
// top notes often drop to the low register. A device, not something measured on a player.
struct Nudge { double depth, periods, longest; };   // longest: s
inline constexpr Nudge kNudge[kInstruments] = {{0.25, 35, 0.09}, {0.25, 35, 0.09}, {0.2, 20, 0.15}};
inline constexpr double kBassLowNudge = 0.4, kBassTopNudge = 0.5;   // the bass's low register is slow without, and its top three notes need it
// More breath in the hardest tongue, a fraction. An ordinary one has none: the research's 30 % and 4 ms made the reed
// slap shut as soft notes began, a burst of noise that real players don't make.
inline constexpr double kHardExtra = 0.12;

// A slur: the fingers change over `kSlurFade` while the breath and lips move to the next note's over `kSlurMoves`.
// As long as the research's, but easing in and out: in a straight line, its two corners are ticks. Going down takes longer,
// or the lowest notes tick all the same.
inline constexpr double kSlurFade = 0.012, kSlurFadeDown = 0.016, kSlurMoves = 0.02;   // s
// Going down over the break the clarion would hold on, so the breath eases for a moment, as players' does. The research
// needs 90 % for 60 ms, which nearly silences soft notes; with the ripple below this is enough. More at full loudness.
inline constexpr double kBreakDip[kInstruments] = {0.25, 0.25, 0.25}, kBreakDipLoud[kInstruments] = {0.4, 0.4, 0.4}, kBreakDipTime = 0.03;   // a fraction; s
inline constexpr double kBassLeapDip = 0.85;   // a leap down an octave or more on the bass, unless soft, or 1 in 300 sticks an octave and a half too high
inline constexpr int kDipLeap = 5;   // semitones down, in either register: the same thing happens on leaps
// The breath swings at the new pitch for a while, as at a start. Without it soft notes, blown barely over what they
// need, take up to 0.4 s to grow. It comes in over `kSlurNudgeRise`: any faster is heard as a click.
inline constexpr double kSlurNudge[kInstruments] = {0.2, 0.2, 0.15}, kSlurNudgePeriods = 40, kSlurNudgeRise = 0.02;   // s
inline constexpr double kSlurSmallNudge = 0.12;   // up to a fourth: more rattled the A's reed on its first clarion note
inline constexpr double kSlurStepNudge = 0.07;   // a step needs less, and in trills, runs and glides it never stops and would make them bright
// Loud, the clarion is blown nearly as hard as it stays clean. Landing there the reed rattles for 0.1 s, 15 dB under the note, so
// the player eases off by this much and comes back. Softer it isn't needed, and makes big leaps worse.
inline constexpr double kLandEase = 0.06, kLandTime = 0.2;   // a fraction, at ff; s

inline double risen(double x) { return 0.5 - 0.5 * std::cos(kPi * std::clamp(x, 0.0, 1.0)); }

// One note in time. `next` gives the breath and lips at each step of the control rate.
class Note {
 public:
  void setRate(double controlRate) { rate = controlRate; }

  void start(int instrument_, int midi_, double loudness, const Style& style) {
    instrument = instrument_;
    midi = midi_;
    now = goal = style.hold ? *style.hold : holdFor(instrument, midi, loudness);
    left = slurLeft = 0;
    time = 0;
    stopping = -1;
    dip = 1;
    swing = swingTime = swingNow = 0;
    landed = kLandTime;
    const double t = std::clamp(style.tongue, 0.0, 1.0), hard = std::clamp(style.tongue - 1, 0.0, 0.5) * 2;
    rise = kBreathedRise * std::pow(kTonguedRise / kBreathedRise, t) * (1 + kSoftRise * std::max(1 - 2 * loudness, 0.0));
    extra = hard * kHardExtra * (1 - std::clamp(loudness, 0.0, 1.0));
    nudge = kNudge[instrument].depth;
    if (instrument == kBass && midi < kBreak[kBass]) nudge = kBassLowNudge;
    if (instrument == kBass && midi >= kBassTop) nudge = kBassTopNudge;
    nudgeTime = std::min(kNudge[instrument].periods / nominalHz(midi), kNudge[instrument].longest);
  }

  void moveTo(double loudness, double seconds) {
    goal = holdFor(instrument, midi, loudness);
    left = std::max({static_cast<int>(std::lround(seconds * rate)), slurLeft, 1});   // a slur's own move isn't hurried
  }

  void slurTo(int midi_, double loudness) {
    const bool down = (columnOf(instrument, midi).clarion && !columnOf(instrument, midi_).clarion) || midi - midi_ >= kDipLeap;
    const int leap = std::abs(midi - midi_);
    const double loud = std::clamp(2 * loudness - 1, 0.0, 1.0);
    midi = midi_;
    slurLeft = static_cast<int>(std::lround(kSlurMoves * rate));
    moveTo(loudness, 0);
    now.gain = goal.gain;   // each fingering keeps its own, and Clarinet fades between them
    now.sound = goal.sound;
    if (down && dip >= 1) dip = 0;   // one still going goes on: starting again, here and below, would be a jump
    swings = kSlurNudge[instrument];
    if (instrument == kBass && midi >= kBassTop) swings = kBassTopNudge;
    if (dip <= 0) eases = kBreakDip[instrument] + (kBreakDipLoud[instrument] - kBreakDip[instrument]) * loud;
    if (dip <= 0 && instrument == kBass && leap >= 12) eases += (kBassLeapDip - eases) * std::clamp(5 * loudness - 1, 0.0, 1.0);
    const bool topmost = instrument == kBass && midi == kRanges[kBass].highest;   // it needs all of it, or a quick run can miss it
    if (leap <= 5 && !topmost) swings = std::min(swings, leap <= 2 ? kSlurStepNudge : kSlurSmallNudge);
    swung = swingNow;
    eased = instrument != kBass && columnOf(instrument, midi).clarion ? kLandEase * loud : 0;
    landed = 0;
    swing = 0;
    swingTime = kSlurNudgePeriods / nominalHz(midi);
  }

  void stop(double seconds) {
    if (stopping >= 0) return;
    stopping = 0;
    fall = std::max(seconds, 1 / rate);
  }
  bool blowing() const { return stopping < fall; }

  Hold next() {
    time += 1 / rate;
    if (slurLeft > 0) --slurLeft;
    if (left > 0) {
      now.breath += (goal.breath - now.breath) / left;
      now.opening += (goal.opening - now.opening) / left;
      now.gain += (goal.gain - now.gain) / left;
      now.sound += (goal.sound - now.sound) / left;
      --left;
    }
    Hold h = now;
    h.sound *= std::sqrt(risen(time / rise));   // air is heard as soon as it moves
    h.breath *= risen(time / rise) * (1 + extra * std::exp(-time / kTongueFade));
    if (stopping >= 0) {
      stopping += 1 / rate;
      h.sound *= std::pow(std::max(1 - stopping / fall, 0.0), 2);   // as soon as a real one's goes
      h.breath *= std::max(1 - stopping / fall, 0.0);   // straight down: a gentler start is heard as a late key-up
    }
    h.nudge = nudge * std::max(1 - time / nudgeTime, 0.0);
    if (dip < 1) {
      dip += 1 / (rate * kBreakDipTime);
      h.breath *= 1 - eases * std::sin(kPi * std::min(dip, 1.0));
    }
    if (landed < kLandTime) {
      landed += 1 / rate;
      h.breath *= 1 - eased * risen(landed / 0.02) * std::max(1 - landed / kLandTime, 0.0);
    }
    if (swing < swingTime) {
      swing += 1 / rate;
      const double in = risen(swing / kSlurNudgeRise);
      swingNow = (swung + (swings - swung) * in) * std::max(1 - swing / swingTime, 0.0);
      h.nudge = std::max(h.nudge, swingNow);
      // The top notes squeak if it takes the breath any higher, so there it swings below.
      if (instrument != kBass && midi > kRanges[instrument].highest - kTopNotes) h.breath *= 1 - swingNow;
    }
    return h;
  }

 private:
  double rate = 3000;
  int instrument = 0, midi = 60;
  Hold now, goal;
  int left = 0, slurLeft = 0;
  double landed = kLandTime, eased = 0;
  double nudge = 0;
  double time = 0, rise = 0.004, extra = 0, nudgeTime = 0.02;
  double stopping = -1, fall = 0;
  double dip = 1, swing = 0, swingTime = 0, swings = 0, eases = 0;   // of a slur: how far through the dip, 0 to 1; s; s; how much of each
  double swung = 0, swingNow = 0;   // how much it swung as the slur began, and now
};

}  // namespace clarinet
