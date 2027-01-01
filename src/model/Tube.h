// The reed and the air column together: what makes the note.
//
// The reed is one mass on a spring, with the lips' opening as its rest. The
// slit's flow is solved exactly each sample. The air column is a filter
// (Tables.h): the waves that left the reed, through it, are what comes back.
// Follows instrument-research's clarinet_synth.py, plain().
#pragma once

#include <cmath>
#include <cstdint>
#include <vector>

#include "Tables.h"

namespace clarinet {

inline constexpr double kPi = 3.14159265358979323846;

inline double nominalHz(int midi) { return 440 * std::exp2((midi - 69) / 12.0); }

// A table read at another speed, with the gain that keeps its response: speed 2 is
// a tube of half the length. `to` gets `count` taps, the last one first.
void readTable(const float* table, int length, double speed, float* to, int count);

// Sum of a[i] b[i], added up in the same order in every build.
float dot(const float* a, const float* b, int count);

// The breath and the lips at one moment.
struct Hold {
  double breath = 0;       // Pa in the mouth
  double opening = 6e-4;   // m between the lips' reed and the mouthpiece, at rest
  double nudge = 0;        // how much the breath swings at the note's own pitch, a fraction
  double gain = 1;         // on the sound outside: evens the notes out. Not for the tube
  double sound = 0;        // how strong that is before the gain, for the breath noise to go by. Nor this
};

class Tube {
 public:
  static constexpr int kStep = 32;            // samples usually run at a time
  static constexpr double kPlayersNoise = 0.22;   // of the research's, which had to do without Tone.h's lift
  static constexpr double kLowestRatio = 0.5, kHighestRatio = 2;

  // The only call that allocates.
  void prepare(double rate);
  double sampleRate() const { return fs; }

  // From rest. ratio: how much higher than the fingering's own pitch.
  void start(int instrument, const AirColumn& column, double ratio, const Hold& hold, std::uint32_t seed);
  void setRatio(double ratio);
  // Other fingers, while the reed plays on: what comes back fades from this air column's to the next over `seconds`.
  // Not again until `slurring` is over.
  void slurTo(const AirColumn& column, double ratio, double seconds);
  bool slurring() const { return fade < 1; }
  void setNoise(double amount) { noise = amount * kPlayersNoise * kBreathNoise; }

  // The next `count` samples, with breath and lips on their way to `to`.
  // wave: what leaves the reed, Pa. pressure (optional): in the mouthpiece.
  void run(const Hold& to, float* wave, int count = kStep, double* pressure = nullptr);

 private:
  double fs = 0;
  const Reed* reed = nullptr;
  const AirColumn* air = nullptr;
  std::vector<float> back;                    // the air column, its last tap first
  std::vector<float> left;                    // and the one a slur leaves
  double fade = 1, fadeBy = 0;                // from `left` to `back`
  int leftTaps = 0;
  std::vector<float> past;                    // the waves, twice over, so that any stretch is in one piece
  int taps = 0, size = 0, at = 0;
  double ratioNow = 0;
  double phase = 0, turnBy = 0;               // of the nudge
  double h = 0, before = 0, p = 0;            // the reed's opening now and a sample ago; pressure
  Hold now;
  double noise = 0;
  std::uint32_t random = 1;
  static constexpr int kSmooth = 8;           // samples the breath noise is averaged over
  float recent[kSmooth] = {};
  int turn = 0;
  double white();
};

}  // namespace clarinet
