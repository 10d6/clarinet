// What the tube model leaves out of the sound, put back outside it: nothing here
// reaches the reed. Fitted to two real B flat clarinets together (TinySOL and the
// University of Iowa's) and to Iowa's bass; see docs/PLAN.md, PR 5.
//
// - A ring at a fixed pitch, whatever the note: about 3.4 kHz on the B flat, 2 kHz
//   on the bass. The model's mouthpiece is a plain cylinder; a real one has a chamber.
// - Weaker even harmonics in the low register, the hollow sound of a clarinet.
// - What a real clarinet has above 6 kHz, where the model has next to nothing: faint tones,
//   and breath noise all the way up.
// - Each note's own colour: every harmonic as strong as the real clarinet's (Voicing.h). The
//   three above are the general shape; this is the rest. Without it the model sounds close
//   but not the same; with it the owner couldn't tell them apart.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "Player.h"
#include "Tables.h"
#include "Tube.h"
#include "Voicing.h"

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

// What each harmonic does by itself as a note is held, in dB rms (Player.h's Life has what they do together). Measured on
// Iowa's B flat, less what the model's breath noise makes of the same measurement: in the low register the even ones move by
// about 1 and the odd hardly; in the clarion, the more the higher. `n`: which harmonic, from 2.
inline double harmonicWander(bool clarion, double n) {
  if (clarion) return std::min(0.35 * (n - 1), 1.7);
  if (n > 8) return 1.5;
  return static_cast<int>(std::lround(n)) % 2 == 0 ? 0.8 + 0.06 * n : 0.12 * (n - 1);
}

// The tones above the ring are its own harmonics: the ring, squared and cubed. Levels are against the ring's.
inline constexpr double kSquared[kInstruments] = {0.045, 0.045, 0.018}, kCubed[kInstruments] = {0.010, 0.010, 0.004};

// Breath noise. The tube's own is 20 to 40 dB short below 2 kHz, where the real clarinet's is even
// from 200 Hz up to `corner`, and `above` times that further up. Level against the note's once it is there, at mf. The
// second level is for the clarion.
struct Breath { double level, clarion, corner, above, from; };   // from: Hz, below which there is less. A bass's is strongest from 0.7 to 3 kHz
inline constexpr Breath kBreath[kInstruments] = {{0.028, 0.0135, 4000, 0.4, 200}, {0.028, 0.0135, 4000, 0.4, 200}, {0.074, 0.045, 4000, 0.24, 600}};
// How much more or less than that, in dB, at ff and at pp. Recorded, it gains 3 to 6 dB on the note from mf to ff. From mf to
// pp it keeps its place, as far as the room's hiss lets one tell; but so much was too much to the owner's ear.
inline constexpr double kBreathLoud = 4, kBreathSoft = -12;
// It is never even: recorded, it wanders by 1 to 2 dB over a tenth of a second and by about as much more slowly, below the
// corner and above it each in its own way. Even, it is heard as hiss. dB, and s.
struct Flutter { double db, seconds; };
inline constexpr Flutter kFlutter[2] = {{0.8, 0.1}, {1.0, 0.4}};

// A start has more air below 5 kHz than the held note: by 4 to 6 dB on Iowa's clarinet, and 10 on the first three notes of the
// clarion. How much more, as a fraction, and how fast it goes, s.
inline constexpr double kPuff = 0.7, kPuffOverBreak = 3.5, kPuffFades = 0.1;

// Above this the model of the bass sizzles, 20 dB over the real one at 10 to 17 kHz.
inline constexpr double kSizzleHz = 8000;

class Tone {
 public:
  // The only call that allocates.
  void prepare(double sampleRate) {
    rate = sampleRate;
    for (int i = 0; i < 2; ++i) flutterBy[i] = 1 - std::exp(-kVoiceEvery / (kFlutter[i].seconds * rate));
    puffFades = std::exp(-1 / (kPuffFades * rate));
    begin = 1 - std::exp(-kVoiceEvery / (kVoiceBegins * rate));
    glide = 1 - std::exp(-kVoiceEvery / (0.015 * rate));
    soon = 1 - std::exp(-1 / (0.001 * rate));
    quick = 1 - std::exp(-1 / (0.008 * rate));
    noiseScale = 1.7320508 * std::sqrt(rate / 48000);   // the same amount per Hz at any rate
    past.assign(static_cast<std::size_t>(rate / kLowestHz) + 8, 0.f);
  }

  void setAir(double amount) { air = amount; }        // of the breath noise: 1 as real players'
  // Takes over from another note's of the same instrument, in a slur: the sound goes on, so what it has heard does too.
  // With an empty delay line the slur would click as it filled.
  void follow(const Tone& last) {
    std::copy(last.past.begin(), last.past.end(), past.begin());
    at = last.at;
    for (int i = 0; i < 3; ++i) sections[i] = last.sections[i];
    for (int i = 0; i < 2; ++i) { above[i] = last.above[i]; hiss[i] = last.hiss[i]; sizzle[i] = last.sizzle[i]; }
    ring = last.ring;
    blowing = last.blowing;
    for (int b = 0; b < 2; ++b) {
      for (int i = 0; i < 2; ++i) flutter[b][i] = last.flutter[b][i];
      fluttering[b] = last.fluttering[b];
      flutterGoal[b] = last.flutterGoal[b];
    }
    puff = last.puff;   // no tongue, no puff
    ringLevel = last.ringLevel;
    begun = kSlurBegins;
    voice();
  }
  // How hard the player blows now, as the strength of the sound that gives once it is there. The breath is heard from the
  // moment the player blows, before the note is: a real one's is nearly as strong 50 ms before the tone as in it.
  void setBlowing(double b) { blown = b; }
  void setWander(double amount) {
    const bool had = wander > 0;
    wander = amount;
    if (had != (wander > 0)) voice();
  }
  void setLoudness(double l) { loudGoal = std::clamp(l, 0.0, 1.0); }

  void start(int instrument, int midi, double hz, double loudness, std::uint32_t seed, bool voiced = true) {
    kind = instrument;
    lowest4 = instrument != kBass && midi - kRanges[instrument].lowest < 4;
    setLoudness(loudness);
    loud = loudGoal;
    breath = midi < (instrument == kBass ? 57 : instrument == kA ? 68 : 69) ? kBreath[kind].level : kBreath[kind].clarion;
    random = seed * 747796405u + 2891336453u;
    blowing = blown = ringLevel = 0;
    for (auto& band : flutter) for (double& f : band) f = white() / noiseScale * 1.7320508;
    const int clarion = instrument == kBass ? 57 : instrument == kA ? 68 : 69;
    puff = midi >= clarion && midi < clarion + 3 ? kPuffOverBreak : kPuff;
    std::fill(past.begin(), past.end(), 0.f);
    at = 0;
    amount = (1 - std::pow(10, -evensDown(instrument, midi) / 20)) / 0.75;
    setPitch(hz);
    // The sound waits for the middle of the smoothing below, by whole samples so that it isn't dulled,
    // and as long throughout the note; with room for a bend down.
    wait = amount > 0 ? static_cast<int>(std::ceil(period / 12 * 1.13)) : 0;
    ring = pass(kRing[instrument][1].hz, 0.8, kBand);
    for (int i = 0; i < 2; ++i) above[i] = pass(4600, i ? 1.31 : 0.54, kHigh);   // together, a 4th-order Butterworth
    hiss[0] = pass(kBreath[instrument].from, 0.7, kHigh);
    hiss[1] = pass(kBreath[instrument].corner, 0.6, kLow);
    for (int i = 0; i < 2; ++i) sizzle[i] = pass(kSizzleHz, i ? 1.31 : 0.54, kLow);
    voicing = voiced ? &kVoicing[instrument][midi - kRanges[instrument].lowest] : nullptr;
    own = 440 * std::exp2((midi - 69) / 12.0);
    bands = 0;
    for (double f = own; bands < kVoiceBands && (bands < kVoiceHarmonics || f < kVoiceTop); ++bands) {
      places[bands] = f;
      voices[bands] = {};
      drifting[bands] = harmonicWander(midi >= (instrument == kBass ? 57 : instrument == kA ? 68 : 69), f / own);
      drifts[bands].start(kWanderTime, rate * kWanderBands / (kVoiceEvery * 30.0), random);   // about 30 bands take turns
      f = bands + 1 < kVoiceHarmonics ? f + own : bands + 1 == kVoiceHarmonics ? (kVoiceHarmonics + 0.5) * own * std::exp2(1.0 / 12) : f * std::exp2(1.0 / 6);
    }
    begun = 0;
    voice();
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
  void setPitch(double hz) { pitch = hz; period = std::min(rate / std::max(hz, kLowestHz), static_cast<double>(past.size() - 8) * 0.75); }

  double process(double x) {
    past[static_cast<std::size_t>(at)] = static_cast<float>(x);   // even if unused now: a slur may want it
    if (amount > 0) {
      // The sound and itself half a period ago: the odd harmonics cancel. Smoothed over a sixth of a period, which
      // leaves all of the 2nd harmonic, a third of the 4th and none of the 6th. Less of that.
      const double apart = std::min(period / 12, static_cast<double>(wait)), half = period / 2;
      const double evens = 0.125 * (ago(wait - apart) + ago(wait + apart) + ago(wait - apart + half) + ago(wait + apart + half)) + 0.25 * (ago(wait) + ago(wait + half));
      x = past[index(wait)] - amount * evens;
    }
    if (++at == static_cast<int>(past.size())) at = 0;
    for (Section& s : sections) x = s.run(x);
    if (kind == kBass) x = sizzle[1].run(sizzle[0].run(x));

    const double r = ring.run(x);
    ringLevel += (std::abs(r) - ringLevel) * quick;
    const double shape = std::clamp(r / (ringLevel + 1e-9), -4.0, 4.0);
    x += above[1].run(above[0].run(ringLevel * shape * shape * (kSquared[kind] + kCubed[kind] * shape)));

    if (++count >= kVoiceEvery) {
      count = 0;
      for (int i = 0; i < movings; ++i) voices[moving[i]].become(goals[moving[i]]);
      movings = 0;
      gentle = true;
      loud += (loudGoal - loud) * glide;
      for (int band = 0; band < 2; ++band) {
        double db = 0;
        for (int i = 0; i < 2; ++i) {
          double& f = flutter[band][i];
          f += -f * flutterBy[i] + std::sqrt(2 * flutterBy[i]) * white() / noiseScale * 1.7320508;
          db += kFlutter[i].db * f;
        }
        flutterGoal[band] = std::exp2(db * 0.1660964);
      }
      begun = begun > 0.9995 ? 1 : begun + (1 - begun) * begin;
      // Wandering, a few bands a time; all of them if there is more to do.
      if (wander > 0) {
        for (int i = 0; i < kWanderBands && used > 0; ++i) {
          turn = (turn + 1) % used;
          drifts[active[turn]].next(random);
          tuneBell(active[turn]);
        }
        breathe();
      }
      if (begun < 1 || voicedBegun < 1 || std::abs(loud - voicedLoud) > (wander > 0 ? 0.03 : 0.004) || std::abs(pitch / voicedPitch - 1) > 0.0005) voice();
      gentle = false;
    }
    for (int i = 0; i < movings; ++i) voices[moving[i]].go(steps[moving[i]]);
    for (int i = 0; i < used; ++i) x = voices[active[i]].run(x);

    blowing += (blown - blowing) * soon;
    for (int i = 0; i < 2; ++i) fluttering[i] += (flutterGoal[i] - fluttering[i]) * soon;
    const Breath& b = kBreath[kind];
    const double w = hiss[0].run(white()), low = hiss[1].run(w);
    const double noise = above4k * (w - low) * fluttering[1] + (above4k + (1 - above4k) * (1 + puff)) * low * fluttering[0];
    puff *= puffFades;
    // A little of the noise comes in pulses, with the note.
    return x + noise * breath * louder * air * (blowing + 0.1 * x);
  }

 private:
  static constexpr double kLowestHz = 30;
  struct Section {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void become(const Section& s) { b0 = s.b0; b1 = s.b1; b2 = s.b2; a1 = s.a1; a2 = s.a2; }
    void go(const Section& by) { b0 += by.b0; b1 += by.b1; b2 += by.b2; a1 += by.a1; a2 += by.a2; }
    double run(double x) {
      double y = b0 * x + z1;
      if (std::abs(y) < 1e-15) y = 0;
      z1 = b1 * x - a1 * y + z2;
      z2 = b2 * x - a2 * y;
      return y;
    }
  };
  // The bells that give each harmonic its strength, for the loudness and pitch of now.
  void voice() {
    voicedLoud = loud;
    voicedPitch = pitch;
    voicedBegun = begun;
    breathe();
    used = 0;
    if (!voicing) return;
    movings = 0;
    for (int i = 0; i < bands; ++i)
      if (tuneBell(i)) active[used++] = i;
  }
  void breathe() {
    // The bass's clarion gains none from mf to ff, recorded.
    louder = std::pow(10, (loud > 0.5 ? (kind == kBass && breath == kBreath[kBass].clarion ? 0 : kBreathLoud) * (2 * loud - 1) : kBreathSoft * (1 - 2 * loud)) / 20);
    // The B flat's four lowest notes have 8 dB less of the breath's top, except when loud.
    above4k = kBreath[kind].above * (lowest4 ? 0.4 + 0.6 * std::max(2 * loud - 1, 0.0) : 1);
  }
  // One of the bells. False if it isn't needed.
  bool tuneBell(int i) {
    const int from = loud < 0.5 ? 0 : 1;
    const double part = loud * 2 - from;
    const bool harmonic = i < kVoiceHarmonics;
    const double f = harmonic ? places[i] * pitch / own : places[i];   // the harmonics' follow a bend
    double db = voicing->gain[from][i] * (1 - part) + voicing->gain[from + 1][i] * part;
    if (db > 0) db *= begun;   // a note's start holds every frequency for a moment: raised, that is a burst
    const bool wanders = wander > 0 && i > 0;
    if (wanders) db += wander * drifting[i] * drifts[i].value();
    if (f > 0.45 * rate || (!wanders && std::abs(voicing->gain[0][i]) < 0.3 && std::abs(voicing->gain[1][i]) < 0.3 && std::abs(voicing->gain[2][i]) < 0.3)) return false;
    const double a = std::exp2(db * 0.0830482), w = 2 * kPi * f / rate, c = std::cos(w), s = std::sin(w) / (2 * (harmonic ? 1.2 * (i + 1) : 6.5)), a0 = 1 / (1 + s / a);
    Section& t = goals[i];
    t.b0 = (1 + s * a) * a0; t.b1 = t.a1 = -2 * c * a0; t.b2 = (1 - s * a) * a0; t.a2 = (1 - s / a) * a0;
    // While the note sounds it goes there in small steps: at once is a click, under a strong fundamental.
    if (gentle) {
      const Section& v = voices[i];
      constexpr double part = 1.0 / kVoiceEvery;
      steps[i].b0 = (t.b0 - v.b0) * part; steps[i].b1 = (t.b1 - v.b1) * part; steps[i].b2 = (t.b2 - v.b2) * part;
      steps[i].a1 = (t.a1 - v.a1) * part; steps[i].a2 = (t.a2 - v.a2) * part;
      moving[movings++] = i;
    } else {
      voices[i].become(t);
    }
    return true;
  }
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
  static constexpr double kSlurBegins = 0;   // how much of a raised harmonic is there as a slur begins
  static constexpr double kVoiceBegins = 0.05;   // s
  static constexpr int kWanderBands = 4;    // looked at each time
  static constexpr int kVoiceEvery = 64;    // samples between looks at the loudness and pitch
  const Voicing* voicing = nullptr;
  Section voices[kVoiceBands], goals[kVoiceBands], steps[kVoiceBands];   // now; where to; by how much a sample
  int moving[kVoiceBands + kWanderBands] = {}, movings = 0;
  bool gentle = false;
  double places[kVoiceBands] = {}, own = 440, pitch = 440, loud = 0.5, loudGoal = 0.5, voicedLoud = 0.5, voicedPitch = 440, glide = 0.1, breath = 0, above4k = 0.4;
  double begun = 1, voicedBegun = 1, begin = 0.03;   // 0 to 1 as a note begins
  double wander = 0, drifting[kVoiceBands] = {};
  Drift drifts[kVoiceBands];
  int turn = 0;
  int active[kVoiceBands] = {}, bands = 0, used = 0, count = 0;
  double flutter[2][2] = {}, flutterBy[2] = {}, fluttering[2] = {1, 1}, flutterGoal[2] = {1, 1};   // below the corner and above it
  double puff = 0, puffFades = 0.9998, soon = 0.02;
  double blowing = 0, blown = 0, ringLevel = 0, quick = 0.002, louder = 1, air = 1, noiseScale = 1.732;
  int kind = 0;
  bool lowest4 = false;
  std::uint32_t random = 1;
};

}  // namespace clarinet
