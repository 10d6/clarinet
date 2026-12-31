// Holds the C++ clarinet to the research model (tests/reference/), and checks
// that notes speak, end and stay finite. Where a later PR improves on the
// research, change the limit or the reference on purpose and say so.
//   clarinet_model_test <repo>          the tests
//   clarinet_model_test <repo> all      and slower ones, for changes to the sound
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "../src/model/Clarinet.h"

using namespace clarinet;

static const char* const kNames[kInstruments] = {"bb", "a", "bass"};
static int failures = 0;
static void check(bool ok, const std::string& what) {
  if (!ok) { std::printf("FAIL  %s\n", what.c_str()); ++failures; }
}

using Rows = std::vector<std::vector<std::string>>;
static Rows table(const std::string& path) {
  std::ifstream in(path);
  Rows rows;
  std::string line;
  while (std::getline(in, line)) {
    if (line.empty() || line[0] == '#') continue;
    std::stringstream s(line);
    std::vector<std::string> row;
    for (std::string cell; std::getline(s, cell, ',');) row.push_back(cell);
    rows.push_back(row);
  }
  return rows;
}

static int instrumentOf(const std::string& s) { return s == "bb" ? kBFlat : s == "a" ? kA : kBass; }
static double loudnessOf(const std::string& s) { return s == "pp" ? 0 : s == "mf" ? 0.5 : 1; }
static double part(std::vector<double> v, double p) { std::sort(v.begin(), v.end()); return v.empty() ? 0 : v[static_cast<std::size_t>(p * static_cast<double>(v.size() - 1))]; }
static std::string name(int k, int midi, double loudness) { return std::string(kNames[k]) + " " + std::to_string(midi) + "@" + std::to_string(loudness).substr(0, 4); }

// Strengths at evenly spaced frequencies, through a Blackman window as in the research.
static constexpr std::size_t kPoints = 1u << 17;
static std::vector<double> spectrum(const float* x, int length) {
  const std::size_t n = kPoints;
  std::vector<std::complex<double>> a(n);
  double mean = 0;
  for (int i = 0; i < length; ++i) mean += static_cast<double>(x[i]) / length;
  for (std::size_t i = 0, j = 0; i < n; ++i) {
    const double t = 2 * kPi * static_cast<double>(i) / length;
    a[j] = i < static_cast<std::size_t>(length) ? (x[i] - mean) * (0.42 - 0.5 * std::cos(t) + 0.08 * std::cos(2 * t)) : 0;
    std::size_t bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
  }
  std::vector<std::complex<double>> turns(n / 2);
  for (std::size_t k = 0; k < n / 2; ++k) turns[k] = std::polar(1.0, -2 * kPi * static_cast<double>(k) / static_cast<double>(n));
  for (std::size_t len = 2; len <= n; len *= 2)
    for (std::size_t i = 0; i < n; i += len)
      for (std::size_t k = 0; k < len / 2; ++k) {
        const auto u = a[i + k], v = a[i + k + len / 2] * turns[k * (n / len)];
        a[i + k] = u + v;
        a[i + k + len / 2] = u - v;
      }
  std::vector<double> out(n / 2);
  for (std::size_t i = 0; i < n / 2; ++i) out[i] = std::abs(a[i]) / (length * 0.21);
  return out;
}

struct Heard { bool right = false; double hz = 0, level = 0; std::vector<double> h; };

// Pitch near `expected`, level and harmonics of a held sound. It is the right note
// if it is within a semitone and there is nothing at the lower notes it could drop to.
static Heard hear(const float* x, int n, double expected, double rate) {
  Heard out;
  const auto s = spectrum(x, n);
  const double df = rate / static_cast<double>(kPoints);
  const auto top = [&](double lo, double hi) {
    const auto a = s.begin() + static_cast<long>(lo / df), b = s.begin() + static_cast<long>(hi / df) + 2;
    return static_cast<std::size_t>(std::max_element(a, b) - s.begin());
  };
  const std::size_t i = top(expected * 0.945, expected * 1.058);
  const double l = std::log(s[i - 1] + 1e-30), m = std::log(s[i] + 1e-30), r = std::log(s[i + 1] + 1e-30);
  out.hz = (static_cast<double>(i) + 0.5 * (l - r) / (l - 2 * m + r)) * df;
  double sum = 0, most = 0;
  const int count = std::max(12, static_cast<int>(12000 / out.hz));
  for (int k = 1; k <= count; ++k) {
    const double a = k * out.hz < 0.45 * rate ? s[top(k * out.hz - 6 * df, k * out.hz + 6 * df)] : 0;
    out.h.push_back(a);
    sum += a * a / 2;
    most = std::max(most, a);
  }
  const double between = std::max(s[top(out.hz * 0.3, out.hz * 0.7)], s[top(out.hz * 1.2, out.hz * 1.8)]);
  out.right = s[i] > 1e-3 && s[i] > 0.03 * most && between < 0.1 * s[i] && s[i] > s[i - 1] && s[i] > s[i + 1];
  out.level = 10 * std::log10(sum / 4e-10 + 1e-30);
  for (auto& a : out.h) a = 20 * std::log10(a / most + 1e-9);
  return out;
}

static std::vector<float> play(Clarinet& c, double rate, double seconds, int k, int midi, double loudness, const Style& style, std::uint32_t seed = 1, double ratio = 1) {
  std::vector<float> out(static_cast<std::size_t>(seconds * rate));
  c.start(k, midi, loudness, ratio, style, seed);
  c.render(out.data(), static_cast<int>(out.size()));
  return out;
}
static Heard ending(const std::vector<float>& x, double rate, double hz, double seconds = 0.35) {
  const int n = static_cast<int>(seconds * rate);
  return hear(x.data() + x.size() - n, n, hz, rate);
}

// The reed and the air column alone, sample for sample, at the research's rate.
static void traces(const std::string& root) {
  const auto rows = table(root + "/tests/reference/traces.csv");
  for (std::size_t c = 1; c < rows[0].size(); ++c) {
    char who[8] = "";
    int midi = 0;
    double breath = 0, opening = 0;
    std::sscanf(rows[0][c].c_str(), "%7[^_]_%d_%lfpa_%lfmm", who, &midi, &breath, &opening);
    const int k = instrumentOf(who), length = std::stoi(rows.back()[0]) + 1;
    Tube tube;
    tube.prepare(kTableRate);
    tube.start(k, columnOf(k, midi), 1, {0, opening * 1e-3}, 1);
    std::vector<double> p(static_cast<std::size_t>(length));   // the research's first sample is silence
    for (int i = 1; i < length; ++i) {
      float wave;
      tube.run({breath * risen(i / (0.004 * kTableRate)), opening * 1e-3}, &wave, 1, &p[static_cast<std::size_t>(i)]);
    }
    double off[2] = {}, all[2] = {};         // the first 40 ms, and the rest
    for (std::size_t r = 1; r < rows.size(); ++r) {
      const std::size_t i = std::stoul(rows[r][0]), late = static_cast<double>(i) > 0.04 * kTableRate;
      const double want = std::stod(rows[r][c]);
      off[late] += (want - p[i]) * (want - p[i]);
      all[late] += want * want;
    }
    const double first = std::sqrt(off[0] / all[0]), rest = std::sqrt(off[1] / all[1]);
    std::printf("trace %-24s %.5f %% apart, then %.5f %%\n", rows[0][c].c_str(), 100 * first, 100 * rest);
    // Later on, some loud notes are chaotic: the A's C4 (57) drifts 2 % from itself if the breath changes by 1 part in 10 million.
    check(first < 0.001 && rest < 0.1, "the reed follows the research: " + rows[0][c]);
  }
}

// Every note held at pp, mf and ff.
static void notes(const std::string& root, double rate) {
  const auto rows = table(root + "/tests/reference/notes.csv");
  Clarinet c;
  c.prepare(rate);
  for (int k = 0; k < kInstruments; ++k) {
    std::vector<double> d[3];
    std::string worst[3], missing, more;
    double most[3] = {};
    int sound = 0, all = 0;
    for (std::size_t r = 1; r < rows.size(); ++r) {
      if (instrumentOf(rows[r][0]) != k) continue;
      const int midi = std::stoi(rows[r][1]);
      const double loudness = loudnessOf(rows[r][2]);
      const bool expected = rows[r][3] == "1";
      const Heard h = ending(play(c, rate, 3, k, midi, loudness, {0, 0}), rate, nominalHz(midi));
      if (h.right && !expected) more += " " + name(k, midi, loudness);
      if (!expected) continue;
      ++all;
      if (!h.right) { missing += " " + name(k, midi, loudness); continue; }
      ++sound;
      double sum = 0;
      int n = 0;
      for (int j = 0; j < 12; ++j) {
        const double want = std::stod(rows[r][static_cast<std::size_t>(8 + j)]);
        if ((j + 1) * h.hz > 5000 || want < -40) continue;
        sum += std::pow(h.h[static_cast<std::size_t>(j)] - want, 2);
        ++n;
      }
      const double v[3] = {std::abs(1200 * std::log2(h.hz / std::stod(rows[r][6]))), std::abs(h.level - std::stod(rows[r][7])), std::sqrt(sum / n)};
      for (int j = 0; j < 3; ++j) {
        d[j].push_back(v[j]);
        if (v[j] > most[j]) { most[j] = v[j]; worst[j] = name(k, midi, loudness); }
      }
    }
    std::printf("%s at %.0f Hz (tube at %.0f): %d of %d sound; median, 90 %%, worst: pitch %.2f %.2f %.2f cents (%s), level %.2f %.2f %.2f dB (%s), harmonics %.2f %.2f %.2f dB rms (%s); missing:%s; extra:%s\n",
                kNames[k], rate, rate * c.factor(), sound, all, part(d[0], .5), part(d[0], .9), most[0], worst[0].c_str(), part(d[1], .5), part(d[1], .9), most[1], worst[1].c_str(),
                part(d[2], .5), part(d[2], .9), most[2], worst[2].c_str(), missing.c_str(), more.c_str());
    check(missing.empty(), std::string(kNames[k]) + ": every note that sounds in the research sounds here");
    check(part(d[0], .5) < 1 && part(d[0], .9) < 3 && most[0] < 6, std::string(kNames[k]) + ": pitch is the research's");
    check(part(d[1], .5) < 0.5 && part(d[1], .9) < 1.5 && most[1] < 2.5, std::string(kNames[k]) + ": level is the research's");
    check(part(d[2], .5) < 1.2 && part(d[2], .9) < 2.5, std::string(kNames[k]) + ": tone is the research's");
  }
}

// The notes the research's player can't be trusted with: PRs 3 and 7 are to mend these.
static bool fragile(int k, int midi) { return midi >= (k == kBass ? 68 : 80); }

// As it is played: tongued or breathed, with breath noise, on many random starts.
static void speaks(double rate, int seeds) {
  Clarinet c;
  c.prepare(rate);
  for (int k = 0; k < kInstruments; ++k)
    for (double tongue : {0.0, 1.0}) {
      int right = 0, all = 0, solid = 0;
      std::map<std::string, int> wrong;
      for (int midi = kRanges[k].lowest; midi <= kRanges[k].highest; ++midi)
        for (double loudness : {0.0, 0.25, 0.5, 0.75, 1.0})
          for (int seed = 1; seed <= seeds; ++seed) {
            ++all;
            if (ending(play(c, rate, 1.0, k, midi, loudness, {tongue, 1}, static_cast<std::uint32_t>(all)), rate, nominalHz(midi), 0.25).right) { ++right; continue; }
            ++wrong[name(k, midi, loudness)];
            if (!fragile(k, midi)) ++solid;
          }
      std::printf("%s at %.0f Hz, %s: %d of %d right; wrong:", kNames[k], rate, tongue > 0 ? "tongued" : "breathed", right, all);
      for (auto& w : wrong) std::printf(" %s x%d", w.first.c_str(), w.second);
      std::printf("\n");
      check(solid == 0, std::string(kNames[k]) + ": every note below the fragile top ones speaks, on every start");
    }
}

// Bends set at the start, and made while the note sounds: is it still the note, and in tune?
static void bends(double rate, int step) {
  Clarinet c;
  c.prepare(rate);
  for (int k = 0; k < kInstruments; ++k) {
    std::vector<double> off, movedOff;
    std::string lost;
    for (int midi = kRanges[k].lowest; midi <= kRanges[k].highest; midi += step)
      for (double loudness : {0.0, 0.5, 1.0}) {
        if (fragile(k, midi)) continue;
        const double plain = ending(play(c, rate, 1.2, k, midi, loudness, {0, 1}), rate, nominalHz(midi)).hz;
        for (double semitones : {-2.0, 2.0}) {
          const double ratio = std::exp2(semitones / 12);
          const Heard set = ending(play(c, rate, 1.2, k, midi, loudness, {0, 1}, 1, ratio), rate, plain * ratio);
          std::vector<float> x(static_cast<std::size_t>(rate * 1.2));
          c.start(k, midi, loudness, 1, {0, 1}, 1);
          c.render(x.data(), static_cast<int>(0.6 * rate));
          c.moveTo(loudness, ratio, 0.2);
          c.render(x.data(), static_cast<int>(x.size()));
          const Heard moved = ending(x, rate, plain * ratio);
          if (set.right) off.push_back(std::abs(1200 * std::log2(set.hz / plain / ratio)));
          if (moved.right) movedOff.push_back(std::abs(1200 * std::log2(moved.hz / plain / ratio)));
          if (!set.right || !moved.right) lost += " " + name(k, midi, loudness) + (semitones > 0 ? "+2" : "-2");
        }
      }
    std::printf("%s bent 2 semitones: off by %.1f cents (median), %.1f at most; made while sounding %.1f, %.1f; lost:%s\n", kNames[k], part(off, .5), part(off, 1), part(movedOff, .5), part(movedOff, 1), lost.c_str());
    check(lost.empty(), std::string(kNames[k]) + ": bends keep the note");
    check(part(off, 1) < 25 && part(movedOff, 1) < 25, std::string(kNames[k]) + ": bends are near where they should be");   // PR 3 tunes them
  }
}

// From pp to ff and back while sounding, and how notes end.
static void swellsAndEnds(double rate, int step) {
  Clarinet c;
  c.prepare(rate);
  for (int k = 0; k < kInstruments; ++k) {
    std::string lost;
    double longest = 0;
    for (int midi = kRanges[k].lowest; midi <= kRanges[k].highest; midi += step) {
      if (fragile(k, midi)) continue;
      std::vector<float> x(static_cast<std::size_t>(rate * 0.6));
      const int n = static_cast<int>(x.size());
      c.start(k, midi, 0, 1, {1, 1}, 3);
      c.render(x.data(), n);
      c.moveTo(1, 1, 0.3);
      c.render(x.data(), n);
      if (!ending(x, rate, nominalHz(midi), 0.25).right) lost += " " + name(k, midi, 1);
      c.moveTo(0, 1, 0.3);
      c.render(x.data(), n);
      if (!ending(x, rate, nominalHz(midi), 0.25).right) lost += " " + name(k, midi, 0);
      for (double loudness : {0.0, 1.0}) {
        c.start(k, midi, loudness, 1, {1, 1}, 5);
        c.render(x.data(), n);
        c.stop(0.1);
        int i = 0;
        bool finite = true;
        for (; c.sounding() && i < 2 * n; ++i) {
          float y;
          c.render(&y, 1);
          finite = finite && std::isfinite(y);
        }
        longest = std::max(longest, i / rate);
        check(finite, "stays finite: " + name(k, midi, loudness));
      }
    }
    std::printf("%s swells: lost:%s; notes ring for %.2f s at most after a release of 0.1 s\n", kNames[k], lost.c_str(), longest);
    check(lost.empty(), std::string(kNames[k]) + ": loudness moves while a note sounds");
    check(longest < 0.6, std::string(kNames[k]) + ": every note ends");
  }
}

int main(int argc, char** argv) {
  const std::string root = argc > 1 ? argv[1] : ".", what = argc > 2 ? argv[2] : "";
  const bool all = what == "all";
  traces(root);
  notes(root, 48000);
  speaks(48000, all ? 12 : 1);
  bends(48000, all ? 1 : 5);
  swellsAndEnds(48000, all ? 1 : 3);
  if (all) {   // the other rates hosts run at
    for (double rate : {44100.0, 88200.0, 96000.0}) notes(root, rate);
    speaks(44100, 4);
  }
  if (!failures) std::printf("OK\n");
  return failures != 0;
}
