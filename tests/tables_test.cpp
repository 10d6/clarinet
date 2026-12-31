// Checks src/model/Tables without the research repo: that they are complete and
// physically sensible, and that the reference numbers cover the same notes.
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>

#include "../src/model/Tables.h"

using namespace clarinet;

static constexpr double kPi = 3.14159265358979323846;
static const char* const kNames[kInstruments] = {"bb", "a", "bass"};
static int failures = 0;
static void check(bool ok, int instrument, int midi, const char* what) {
  if (!ok) { std::printf("FAIL  %s, note %d: %s\n", instrument >= 0 ? kNames[instrument] : "all", midi, what); ++failures; }
}

static double nominalHz(int midi) { return 440 * std::exp2((midi - 69) / 12.0); }

static std::complex<double> response(const float* taps, int count, double hz) {
  std::complex<double> sum = 0;
  for (int i = 0; i < count; ++i) sum += static_cast<double>(taps[i]) * std::polar(1.0, -2 * kPi * hz * i / kTableRate);
  return sum;
}

int main(int argc, char** argv) {
  const std::string root = argc > 1 ? argv[1] : ".";
  int notes = 0;
  for (int k = 0; k < kInstruments; ++k) {
    const Range& range = kRanges[k];
    const Reed& reed = kReeds[k];
    const Lips& lips = kLips[k];
    bool clarion = false;
    for (int midi = range.lowest; midi <= range.highest; ++midi, ++notes) {
      const AirColumn& c = range.columns[midi - range.lowest];
      check(c.midi == midi, k, midi, "every semitone, in order");
      check(c.clarion || !clarion, k, midi, "one low register, then one clarion");
      clarion = c.clarion;

      double sum = 0;
      for (int i = 0; i < reed.reflectionTaps; ++i) sum += c.reflection[i];
      check(c.reflection[0] == 0, k, midi, "nothing comes back at once");
      check(std::abs(sum + 1) < 1e-4, k, midi, "a steady flow is not held up: the taps add up to -1");

      double most = 0;
      for (double hz = 20; hz < 20000; hz *= 1.01) most = std::max(most, std::abs(response(c.reflection, reed.reflectionTaps, hz)));
      check(most < 1.02, k, midi, "the tube returns no more than it was given");

      // Pressure at the reed over flow has a peak at the note. The reed's own give (`compliance`) pulls it down a little.
      double best = 0, at = 0;
      for (double cents = -200; cents <= 200; cents += 5) {
        const double hz = nominalHz(midi) * std::exp2(cents / 1200);
        const auto r = response(c.reflection, reed.reflectionTaps, hz);
        const auto z = reed.zc * (1.0 + r) / (1.0 - r);
        const double size = std::abs(1.0 / (1.0 / z + std::complex<double>(0, 2 * kPi * hz * reed.compliance)));
        if (size > best) best = size, at = cents;
      }
      check(std::abs(at) < 80, k, midi, "a resonance sits at the note");
      check(best > 3 * reed.zc, k, midi, "and is strong enough to play");

      const double heard = std::abs(response(c.radiation, kRadiationTaps, nominalHz(midi)));
      check(heard > 1e-5 && heard < 0.1, k, midi, "a little of it is heard outside");

      int last = 0;
      for (int i = 0; i < lips.openings; ++i) {
        const int t = range.threshold[midi - range.lowest][i];
        if (!t) continue;
        const double shut = reed.stiffness * lips.opening[i] * 1e-3;   // the breath that closes the slit
        check(t > 0.25 * shut && t < 0.75 * shut, k, midi, "a threshold between a quarter and three quarters of what shuts the reed");
        check(t > last, k, midi, "wider lips need more breath");
        last = t;
      }
    }
    check(clarion, k, range.highest, "the top note is in the clarion");
    for (const auto& reg : kSettings[k])
      for (const Setting& s : reg)
        check(s.margin > 0 && s.margin < 2 && s.opening >= lips.opening[0] && s.opening <= lips.opening[lips.openings - 1], k, 0, "the player stays within the thresholds' openings");
  }

  std::ifstream file(root + "/tests/reference/notes.csv");
  std::string line;
  int rows = 0, silent = 0;
  while (std::getline(file, line)) {
    char name[8] = "", loudness[4] = "";
    int midi = 0, sounds = 0;
    double breath = 0, opening = 0, hz = 0;
    if (std::sscanf(line.c_str(), "%7[^,],%d,%3[^,],%d,%lf,%lf,%lf", name, &midi, loudness, &sounds, &breath, &opening, &hz) < 6) continue;
    int k = 0;
    while (k < kInstruments && std::strcmp(name, kNames[k])) ++k;
    if (k == kInstruments) { check(false, -1, midi, "an instrument that exists"); continue; }
    ++rows;
    silent += !sounds;
    check(midi >= kRanges[k].lowest && midi <= kRanges[k].highest, k, midi, "a reference within the range");
    if (sounds) check(std::abs(1200 * std::log2(hz / nominalHz(midi))) < 100, k, midi, "the reference is the right note");
  }
  check(rows == 3 * notes, -1, 0, "a reference for every note at pp, mf and ff");

  if (!failures) std::printf("OK: %d fingerings, %d reference notes (%d don't sound in the research model)\n", notes, rows, silent);
  return failures != 0;
}
