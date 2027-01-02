// One clarinet and its player, from the breath to the pressure 1 m away.
//
//   Note -> Tube (reed and air column) -> the open holes and the bell, down to
//           (at least 88.2 kHz)            the output's rate -> Tone (the ring, and hollower low notes)
#pragma once

#include <vector>

#include "Player.h"
#include "Tone.h"
#include "Tube.h"

namespace clarinet {

inline constexpr int kLifeSteps = 2;            // of the tube's, between looks at what `Life` does. With 4, each step of a vibrato rattled key G5
inline constexpr double kSoftestStep = 3.3;    // octaves of level for each 1 of loudness: 20 dB, as the tables have it
inline constexpr double kLifeRetunes = 1.5e-5;  // a ratio, 0.08 cents: less than that isn't worth a new filter

class Clarinet {
 public:
  static constexpr double kLeastRate = 88000;   // of the tube: see docs/PLAN.md

  // The only call that allocates.
  void prepare(double outputRate, double leastRate = kLeastRate);
  int factor() const { return times; }                    // the tube's rate over the output's
  int latency() const { return times > 1 ? kReach : 0; }  // in output samples

  // From silence. midi, the note that sounds: see `playable`. loudness: 0 pp, 0.5 mf, 1 ff.
  // ratio: how far the pitch is from the fingering's own.
  void start(int instrument, int midi, double loudness, double ratio = 1, const Style& style = {}, std::uint32_t seed = 1);
  // While it sounds: reached over `seconds`.
  void moveTo(double loudness, double ratio, double seconds);
  // To another note in the same breath: other fingers, no tongue. Only while `blowing`.
  void slurTo(int midi, double loudness, double ratio = 1);
  void setBreath(double amount) { breath = amount; tone().setAir(style.noise * breath); }   // of the breath that is heard: 1 as real players'
  void setWander(double amount) { style.wander = life.wander = amount; for (Tone& t : tones) t.setWander(amount); }
  void setVibrato(const Vibrato& v) { style.vibrato = life.vibrato = v; }
  void setNoise(double amount) { style.noise = amount; tube.setNoise(amount * noiseShare); tone().setAir(amount * breath); }   // 1 as real players'
  void stop(double seconds) { note.stop(seconds); }
  bool blowing() const { return alive && note.blowing(); }
  // False once a stopped note has rung out, and before the first.
  bool sounding() const { return alive; }

  // Pressure at 1 m, Pa.
  void render(float* out, int frames);

 private:
  static constexpr int kReach = 20;        // output samples to each side of the filter that lowers the rate
  void hearFrom(const AirColumn& column);
  void blowNoise(double loudness);
  void live();
  double withLife(double loudness) const { return std::clamp(loudness + life.loudness, 0.0, 1.0); }
  void finger(int midi, double loudness, double ratio);
  Tone& tone() { return tones[mine]; }
  double rate = 48000;
  int times = 2;
  Note note;
  Tube tube;
  // Two of what follows the tube. In a slur each fingering's sound goes its own way, and one fades into the other.
  Tone tones[2];
  int mine = 0;                             // the one for the note now
  double slid = 1, slideBy = 0;             // 0 to 1 from the last fingering's sound to this one's, per output sample
  double lastGain = 1, breath = 1;
  struct { bool waits = false; int midi = 0; double loudness = 0, ratio = 1; } next;   // a slur asked for during a slur
  Style style;
  Life life;
  double base = 0.5, lived = 1, tuned = 1, faint = 1;   // the loudness asked for; what `life` does to the pitch now, and when the tube last followed; and to the level below pp
  int instrument = 0, midi = 60;
  double hzNow = 440, hzGoal = 440;
  bool alive = false;
  double ratioNow = 1, ratioGoal = 1;
  int ratioSteps = 0;
  unsigned steps = 0;
  bool retune = false;
  std::vector<float> lower, holes, outsides[2], past;   // the filters' last taps come first
  int size = 0, at = 0;
  float wave[Tube::kStep] = {};
  int used = Tube::kStep;
  double gain = 1, gainStep = 0, noiseShare = 1;            // now, and by how much it moves per output sample
  int quiet = 0;                            // output samples since anything was heard
  struct Settled {                          // the high-pass that removes the steady part
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    double process(double x, double b0, double a1, double a2) {
      const double y = b0 * (x - 2 * x1 + x2) - a1 * y1 - a2 * y2;
      x2 = x1; x1 = x; y2 = y1; y1 = y;
      return y;
    }
  } heard[2];
  double b0 = 1, a1 = 0, a2 = 0;
};

}  // namespace clarinet
