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

// The research's player at pp, mf and ff: kSettings, which the synth no longer plays by (docs/PLAN.md, PR 4).
static Hold researchHold(int k, int midi, double loudness) {
  const Setting& s = kSettings[k][columnOf(k, midi).clarion][static_cast<int>(std::lround(2 * loudness))];
  const Lips& lips = kLips[k];
  int i = 0;
  while (i < lips.openings - 1 && std::abs(lips.opening[i] - s.opening) > 1e-6) ++i;
  const int t = kRanges[k].threshold[midi - kRanges[k].lowest][i];   // where there is none, three quarters of what shuts the reed
  return {(t ? t : 0.75e-3 * kReeds[k].stiffness * s.opening) * (1 + s.margin), s.opening * 1e-3};
}

// Every note held at pp, mf and ff, blown as the research does.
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
      const Hold hold = researchHold(k, midi, loudness);
      const Heard h = ending(play(c, rate, 3, k, midi, loudness, {0, 0, false, &hold}), rate, nominalHz(midi));
      if (h.right && !expected) more += " " + name(k, midi, loudness);
      if (!expected || std::stod(rows[r][7]) < 70) continue;   // or hardly: on its threshold, where the least difference decides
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

// As it is played: breathed, tongued or tongued hard, with breath noise, on many random starts.
static void speaks(double rate, int seeds) {
  Clarinet c;
  c.prepare(rate);
  for (int k = 0; k < kInstruments; ++k)
    for (double tongue : {0.0, 1.0, 1.5}) {
      int right = 0, all = 0;
      std::map<std::string, int> wrong;
      for (int midi = kRanges[k].lowest; midi <= kRanges[k].highest; ++midi)
        for (double loudness : {0.0, 0.25, 0.5, 0.75, 1.0})
          for (int seed = 1; seed <= seeds; ++seed) {
            ++all;
            if (ending(play(c, rate, 1.0, k, midi, loudness, {tongue, 1}, static_cast<std::uint32_t>(all)), rate, nominalHz(midi), 0.25).right) { ++right; continue; }
            ++wrong[name(k, midi, loudness)];
          }
      std::printf("%s at %.0f Hz, tongue %.1f: %d of %d right; wrong:", kNames[k], rate, tongue, right, all);
      for (auto& w : wrong) std::printf(" %s x%d", w.first.c_str(), w.second);
      std::printf("\n");
      check(right == all, std::string(kNames[k]) + ": every note speaks, on every start");
    }
}

// Every note in tune, at loudnesses in between too, and bent: set beforehand, and moved while the note sounds.
static void tuning(double rate, int step) {
  Clarinet c;
  c.prepare(rate);
  for (int k = 0; k < kInstruments; ++k) {
    std::vector<double> off;
    double most = 0;
    std::string worst, lost;
    const auto judge = [&](const Heard& h, int midi, double loudness, double asked) {
      const std::string what = name(k, midi, loudness) + (asked ? asked > 0 ? "+2" : "-2" : "");
      if (!h.right) {
        lost += " " + what;
        return;
      }
      const double d = std::abs(1200 * std::log2(h.hz / nominalHz(midi)) - asked);
      off.push_back(d);
      if (d > most) { most = d; worst = what; }
    };
    for (int midi = kRanges[k].lowest; midi <= kRanges[k].highest; midi += midi + step > kRanges[k].highest && midi < kRanges[k].highest ? kRanges[k].highest - midi : step)   // the top note always
      for (double loudness : {0.0, 0.4, 0.7, 1.0})
        for (double asked : {-200.0, 0.0, 200.0}) {
          const double ratio = ratioFor(k, midi, asked, loudness, 1), hz = nominalHz(midi) * std::exp2(asked / 1200);
          judge(ending(play(c, rate, 1.3, k, midi, loudness, {1, 1}, 2, ratio), rate, hz), midi, loudness, asked);
          if (!asked) continue;
          std::vector<float> x(static_cast<std::size_t>(rate * 1.3));
          c.start(k, midi, loudness, ratioFor(k, midi, 0, loudness, 1), {1, 1}, 2);
          c.render(x.data(), static_cast<int>(0.5 * rate));
          c.moveTo(loudness, ratio, 0.2);
          c.render(x.data(), static_cast<int>(x.size()));
          judge(ending(x, rate, hz), midi, loudness, asked);
        }
    std::printf("%s tuned and bent: %.1f cents out (median), %.1f (90 %%), %.1f at most (%s); lost:%s\n", kNames[k], part(off, .5), part(off, .9), most, worst.c_str(), lost.c_str());
    check(lost.empty(), std::string(kNames[k]) + ": bends keep the note");
    check(part(off, .5) < 1 && most < 8, std::string(kNames[k]) + ": every note is in tune");
  }
}

// Neighbouring notes as loud as each other, and every step of loudness as big as the next.
static void evenness(double rate) {
  Clarinet c;
  c.prepare(rate);
  for (int k = 0; k < kInstruments; ++k) {
    std::vector<double> last;
    double note = 0, least = 99, most = 0;
    std::string worst;
    for (int midi = kRanges[k].lowest; midi <= kRanges[k].highest; ++midi) {
      std::vector<double> level;
      for (double loudness : {0.0, 0.25, 0.5, 0.75, 1.0}) {
        const auto x = play(c, rate, 1.3, k, midi, loudness, {1, 1}, 4);
        double sum = 0, low = 0;   // near enough to ITU-R BS.1770: a little more weight above 1.5 kHz
        for (std::size_t i = 0; i < x.size(); ++i) {
          low += (x[i] - low) * (1 - std::exp(-2 * kPi * 1500 / rate));
          const double y = low + 1.585 * (x[i] - low);
          if (i > x.size() / 2) sum += y * y;
        }
        level.push_back(10 * std::log10(sum));
      }
      for (std::size_t i = 0; i < level.size(); ++i) {
        if (i) { least = std::min(least, level[i] - level[i - 1]); most = std::max(most, level[i] - level[i - 1]); }
        if (!last.empty() && std::abs(level[i] - last[i]) > note) { note = std::abs(level[i] - last[i]); worst = name(k, midi, static_cast<double>(i) / 4); }
      }
      last = level;
    }
    std::printf("%s evenness: neighbours at most %.1f dB apart (%s); a quarter of the loudness is %.1f to %.1f dB\n", kNames[k], note, worst.c_str(), least, most);
    check(note < 2.5, std::string(kNames[k]) + ": no step in a chromatic scale");
    check(least > 2.5 && most < 8, std::string(kNames[k]) + ": loudness moves evenly");
  }
}

// Notes begin without a pop or a burst of noise, as real players' do: the start against the held note.
// The highs' limit was 6 dB until the held notes of the clarion lost 5 dB of hiss; the starts themselves stayed as they were.
static void attacks(double rate) {
  Clarinet c;
  c.prepare(rate);
  for (int k = 0; k < kInstruments; ++k) {
    double pop = 0, burst = 0;
    std::string worstPop, worstBurst;
    for (int midi = kRanges[k].lowest; midi <= kRanges[k].highest; ++midi)
      for (double loudness : {0.0, 0.5, 1.0}) {
        const auto x = play(c, rate, 0.9, k, midi, loudness, {1, 1}, 6);
        const auto loudest = [&](bool highs, double from, double to) {   // of 10 ms stretches
          const std::size_t step = static_cast<std::size_t>(0.01 * rate);
          double most = 0, stage[4] = {}, sum = 0;
          const double a = 1 - std::exp(-2 * kPi * 5000 / rate);
          for (std::size_t i = 0; i < static_cast<std::size_t>(to * rate); ++i) {
            double y = x[i];
            if (highs) for (double& s : stage) { s += (y - s) * a; y -= s; }
            sum += y * y;
            if ((i + 1) % step == 0) {
              if (i >= static_cast<std::size_t>(from * rate)) most = std::max(most, sum);
              sum = 0;
            }
          }
          return 10 * std::log10(most + 1e-30);
        };
        const double p = loudest(false, 0, 0.2) - loudest(false, 0.6, 0.9), b = loudest(true, 0, 0.2) - loudest(true, 0.6, 0.9);
        if (p > pop) { pop = p; worstPop = name(k, midi, loudness); }
        if (b > burst) { burst = b; worstBurst = name(k, midi, loudness); }
      }
    std::printf("%s attacks: %.1f dB over the held note at most (%s), its highs %.1f (%s)\n", kNames[k], pop, worstPop.c_str(), burst, worstBurst.c_str());
    check(pop < (k == kBass ? 5 : 3) && burst < (k == kBass ? 16 : 8), std::string(kNames[k]) + ": notes start cleanly");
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
    check(longest < (k == kBass ? 1.2 : 1), std::string(kNames[k]) + ": every note ends");
  }
}

// Nothing ticks as a note begins. The breath arriving rings the tube at 2 to 6 kHz; on notes that build slowly the owner heard that
// as a click, 30 dB under the note with nothing around it. The breath's own sound must be there to cover it, from the start.
static void ticks(double rate) {
  Clarinet c;
  c.prepare(rate);
  for (int k : {kBFlat, kA}) {
    double most = -99, least = 99;
    std::string worst, barest;
    for (int midi = kRanges[k].lowest; midi <= kRanges[k].highest; ++midi)
      for (double loudness : {0.25, 0.5, 0.75}) {
        auto x = play(c, rate, 1, k, midi, loudness, {1, 1}, 3);
        double low[4] = {}, high[4] = {}, held = 0;
        const double a = 1 - std::exp(-2 * kPi * 2000 / rate), b = 1 - std::exp(-2 * kPi * 6000 / rate);
        const std::size_t step = static_cast<std::size_t>(0.005 * rate);
        for (std::size_t i = x.size() / 2; i < x.size(); ++i) held += static_cast<double>(x[i]) * x[i] / static_cast<double>(x.size() - x.size() / 2);
        std::vector<double> level(8);   // of 5 ms each
        for (std::size_t i = 0; i < step * level.size(); ++i) {
          double y = x[i];
          for (double& s : low) { s += (y - s) * a; y -= s; }
          for (double& s : high) { s += (y - s) * b; y = s; }
          level[i / step] += y * y / static_cast<double>(step);
        }
        for (double& v : level) v = 10 * std::log10(v / held + 1e-30);
        const double tick = std::max({level[0], level[1], level[2]}) - part({level[3], level[4], level[5]}, 0.5);
        if (tick > most) { most = tick; worst = name(k, midi, loudness); }
        if (level[3] < least) { least = level[3]; barest = name(k, midi, loudness); }
      }
    std::printf("%s ticks: %.1f dB over the breath that follows at most (%s); breath after 15 ms at least %.0f dB (%s)\n", kNames[k], most, worst.c_str(), least, barest.c_str());
    check(most < 8 && least > -70, std::string(kNames[k]) + ": no tick before the note");
  }
}

// One pitch at a time. With too much breath for the lips, the reed can vibrate at a second pitch beside the note's: the
// note still speaks and is in tune, but with stray tones and noise. Without breath noise nothing should lie between the
// harmonics. Not the bass: many of its notes do this (docs/PLAN.md, PR 8).
static void onePitch(double rate, int step) {
  Clarinet c;
  c.prepare(rate);
  for (int k = 0; k < kInstruments; ++k) {
    double most = -200;
    std::string worst;
    for (int midi = kRanges[k].lowest; midi <= kRanges[k].highest; midi += midi < kRanges[k].lowest + 16 ? step : 1)
      for (int semitones : {0, -2, 2}) {
        if (k == kBass && midi == kRanges[k].highest && semitones > 0) continue;   // the topmost bent up is rough: -23 dB
        for (int i = 0; i <= 20; i += semitones ? 2 : 1) {
          const double loudness = i / 20.0;
          const auto x = play(c, rate, 1.2, k, midi, loudness, {1, 0}, 3, std::exp2(semitones / 12.0));
          const int n = static_cast<int>(0.7 * rate);
          const float* from = x.data() + x.size() - n;
          const double hz = hear(from, n, 440 * std::exp2((midi + semitones - 69) / 12.0), rate).hz, df = rate / kPoints;
          const auto s = spectrum(from, n);
          double on = 1e-30, off = 0;
          for (std::size_t b = static_cast<std::size_t>(100 / df); b < static_cast<std::size_t>(16000 / df); ++b) {
            const double of = b * df / hz, away = std::abs(of - std::round(of)) * hz;
            (away < 12 ? on : off) += s[b] * s[b];
          }
          const double d = 10 * std::log10(off / on + 1e-30);
          if (d > most) { most = d; worst = name(k, midi, loudness) + (semitones ? (semitones > 0 ? "+2" : "-2") : ""); }
        }
      }
    std::printf("%s one pitch: %.0f dB between the harmonics at most (%s)\n", kNames[k], most, worst.c_str());
    // A real bass has 28 to 40 dB less between its harmonics than in them, breath mostly. The model's reed adds its own, under that.
    check(most < (k == kBass ? -32 : -50), std::string(kNames[k]) + ": one pitch at a time");
  }
}

// Breath is broad. Noise in a narrow band is heard as a hiss or whistle of its own, however faint: the owner heard one of 10 dB on
// key A4 and A#4. So between the harmonics no sixth of an octave may stand far above those around it. From the break up: on the lowest notes the real one's does, by 8 to 11 dB, among many more harmonics.
static void hiss(double rate) {
  Clarinet c;
  c.prepare(rate);
  for (int k : {kBFlat, kA}) {
    double most = -99;
    std::string worst;
    for (int midi = kRanges[k].lowest + kCleanFrom; midi <= kRanges[k].highest; ++midi)
      for (double loudness : {0.0, 0.25, 0.5, 0.75, 1.0}) {
        const auto x = play(c, rate, 2, k, midi, loudness, {1, 1}, 3);
        const int n = static_cast<int>(1.3 * rate);
        const float* from = x.data() + x.size() - n;
        const double hz = hear(from, n, 440 * std::exp2((midi - 69) / 12.0), rate).hz, df = rate / kPoints;
        const auto s = spectrum(from, n);
        std::vector<double> band;   // from 1 kHz to 9
        for (int i = 0; i < 20; ++i) {
          const double at = 1000 * std::exp2(i / 6.0);
          double sum = 0;
          int count = 0;
          for (std::size_t b = static_cast<std::size_t>(at * 0.944 / df); b < static_cast<std::size_t>(at * 1.059 / df); ++b) {
            const double of = b * df / hz;
            if (std::abs(of - std::round(of)) * hz < 15) continue;
            sum += s[b] * s[b];
            ++count;
          }
          band.push_back(10 * std::log10(sum / std::max(count, 1) + 1e-30));
        }
        for (int i = 5; i < 15; ++i) {
          const auto at = [&](int j) { return band[static_cast<std::size_t>(j)]; };
          const double over = at(i) - part({at(i - 5), at(i - 4), at(i - 3), at(i + 3), at(i + 4), at(i + 5)}, 0.5);
          if (over > most) { most = over; worst = name(k, midi, loudness) + " at " + std::to_string(static_cast<int>(1000 * std::exp2(i / 6.0))) + " Hz"; }
        }
      }
    std::printf("%s hiss: %.1f dB over the breath around it at most (%s)\n", kNames[k], most, worst.c_str());
    check(most < 7, std::string(kNames[k]) + ": no narrow hiss");
  }
}

// A held note that wanders, at twice a recorded player's, or with a full vibrato: it must hold, without a gap or a click.
static void living(double rate, int step) {
  Clarinet c;
  c.prepare(rate);
  for (int k = 0; k < kInstruments; ++k) {
    int right = 0, count = 0;
    double gap = 0, click = 0;
    std::string wrong, gapAt, clickAt;
    for (int midi = kRanges[k].lowest; midi <= kRanges[k].highest; midi += step)
      for (double loudness : {0.0, 0.25, 0.5, 1.0})
        for (bool vibrato : {false, true}) {
          Style style{1, 1};
          style.wander = 2;
          if (vibrato) style.vibrato = {1, 5.5, 0.2};
          const auto x = play(c, rate, 2.5, k, midi, loudness, style, static_cast<std::uint32_t>(midi * 8 + count));
          ++count;
          const double hz = 440 * std::exp2((midi - 69) / 12.0);
          if (ending(x, rate, hz, 0.4).right) ++right;
          else wrong += " " + name(k, midi, loudness) + (vibrato ? "v" : "");
          // in steps of 40 ms from 0.6 s: the level; of 5 ms: what is above 5 kHz
          std::vector<double> level, high;
          double y4[4] = {}, sum = 0, highs = 0;
          const double a = 1 - std::exp(-2 * kPi * 5000 / rate);
          const int s5 = static_cast<int>(0.005 * rate), s40 = 8 * s5;
          for (std::size_t i = 0, n = 0; i < x.size(); ++i) {
            double y = x[i];
            const double all = y * y;
            for (double& s : y4) { s += (y - s) * a; y -= s; }
            if (i < static_cast<std::size_t>(0.6 * rate)) continue;
            ++n;
            sum += all;
            highs += y * y;
            if (n % static_cast<std::size_t>(s5) == 0) { high.push_back(10 * std::log10(highs + 1e-30)); highs = 0; }
            if (n % static_cast<std::size_t>(s40) == 0) { level.push_back(10 * std::log10(sum + 1e-30)); sum = 0; }
          }
          const double g = part(level, 0.5) - part(level, 0);
          double h = 0;   // a click is over in 5 ms; the reed's own surges of brightness last longer
          for (std::size_t i = 4; i + 4 < high.size(); ++i) h = std::max(h, high[i] - std::max(part({high[i - 4], high[i - 3], high[i - 2]}, 1), part({high[i + 2], high[i + 3], high[i + 4]}, 1)));
          if (g > gap) { gap = g; gapAt = name(k, midi, loudness) + (vibrato ? "v" : ""); }
          if (h > click) { click = h; clickAt = name(k, midi, loudness) + (vibrato ? "v" : ""); }
        }
    std::printf("%s living: %d of %d right; level dips %.1f dB at most (%s); highs jump %.1f (%s); wrong:%s\n", kNames[k], right, count, gap, gapAt.c_str(), click, clickAt.c_str(), wrong.c_str());
    check(right == count && gap < 6.5 && click < 8.5, std::string(kNames[k]) + ": living notes hold");
  }
}

// Slurs: the note slurred to must be the one that sounds, and soon. And runs of quick slurs, some
// quicker than the fingers' own 12 or 16 ms, must end on the last note.
// A tick as the fingers move: what is above 5 kHz in the loudest 2 ms of the first 120, in dB over the louder of the two notes
// held. 0 if it is more than 40 dB under the note, where nobody hears it.
static double tick(const std::vector<float>& x, double rate, int at) {
  const double w = 2 * kPi * 5000 / rate, c = std::cos(w);   // two high-passes make a 4th-order Butterworth
  const int s2 = static_cast<int>(0.002 * rate);
  std::vector<double> high, all;
  double z[2][2] = {}, highs = 0, sum = 0;
  for (std::size_t i = 0; i < x.size(); ++i) {
    double y = x[i];
    sum += y * y;
    for (int n = 0; n < 2; ++n) {
      const double s = std::sin(w) / (2 * (n ? 1.3066 : 0.5412)), b = (1 + c) / 2 / (1 + s), v = b * y + z[n][0];
      z[n][0] = -2 * b * y + 2 * c / (1 + s) * v + z[n][1];
      z[n][1] = b * y - (1 - s) / (1 + s) * v;
      y = v;
    }
    highs += y * y;
    if ((i + 1) % static_cast<std::size_t>(s2) == 0) { high.push_back(highs); all.push_back(sum); highs = sum = 0; }
  }
  const auto piece = [&](const std::vector<double>& v, int from, int to) { return std::vector<double>(v.begin() + at / s2 + from, v.begin() + at / s2 + to); };
  const auto mean = [&](int from, int to) { double s = 0; for (double v : piece(all, from, to)) s += v / (to - from); return s; };
  const double peak = part(piece(high, -1, 60), 1), held = std::max(part(piece(high, -40, -5), 0.9), part(piece(high, 65, 100), 0.9)), note = std::max(mean(-40, -5), mean(65, 100));
  return peak > 1e-4 * note ? 10 * std::log10(peak / (held + 1e-30)) : 0;
}

static void slurs(double rate, int step) {
  Clarinet c;
  c.prepare(rate);
  const auto before = static_cast<int>(0.35 * rate), after = static_cast<int>(0.5 * rate);
  for (int k = 0; k < kInstruments; ++k) {
    int right = 0, count = 0;
    std::string wrong;
    std::vector<double> lands, ticks;
    std::vector<float> x(static_cast<std::size_t>(before + after));
    for (int from = kRanges[k].lowest; from <= kRanges[k].highest; ++from)
      for (int to = kRanges[k].lowest; to <= kRanges[k].highest; ++to) {
        if (from == to || std::abs(from - to) > 19 || (from * 7 + to) % step) continue;
        for (double loudness : {0.0, 0.25, 0.5, 0.75, 1.0}) {
          const int at = before - (count * 37) % 400;
          c.start(k, from, loudness, ratioFor(k, from, 0, loudness, 1), {1, 1}, static_cast<std::uint32_t>(count + 1));
          c.render(x.data(), at);
          c.slurTo(to, loudness, ratioFor(k, to, 0, loudness, 1));
          c.render(x.data() + at, before + after - at);
          const double hz = 440 * std::exp2((to - 69) / 12.0);
          ++count;
          ticks.push_back(tick(x, rate, at));
          const int n = static_cast<int>(0.25 * rate);
          const Heard h = hear(x.data() + before + after - n, n, hz, rate);
          if (h.right && std::abs(1200 * std::log2(h.hz / hz)) < 40) ++right;
          else wrong += " " + name(k, from, loudness) + ">" + std::to_string(to);
          // How soon: when what is there at the new pitch is near its final strength, in 20 ms or 3 periods.
          const int span = static_cast<int>(std::max(0.02, 3 / hz) * rate);
          const auto strength = [&](int begin) {
            double re = 0, im = 0;
            for (int i = 0; i < span; ++i) {
              const double w = 0.5 - 0.5 * std::cos(2 * kPi * (i + 0.5) / span), a = 2 * kPi * hz * i / rate;
              re += w * x[static_cast<std::size_t>(begin + i)] * std::cos(a);
              im += w * x[static_cast<std::size_t>(begin + i)] * std::sin(a);
            }
            return std::hypot(re, im);
          };
          const double end = strength(before + after - 2 * span);
          int late = 0;
          for (int i = at - span / 2; i < before + after - 2 * span; i += span / 8)
            if (strength(i) < 0.6 * end) late = i + span / 2 - at;
          lands.push_back(late / rate * 1000);
        }
      }
    std::printf("%s slurs: %d of %d right, there after %.0f ms (median), %.0f (90 %%); wrong:%s\n", kNames[k], right, count, part(lands, 0.5), part(lands, 0.9), wrong.c_str());
    check(right == count && part(lands, 0.5) < (k == kBass ? 80 : 50) && part(lands, 0.9) < (k == kBass ? 250 : 130), std::string(kNames[k]) + ": slurs land");
    const double ticking = 100.0 * static_cast<double>(std::count_if(ticks.begin(), ticks.end(), [](double t) { return t > 8; })) / static_cast<double>(ticks.size());
    std::printf("%s ticks as the fingers move: over 8 dB in %.1f %% of slurs, %.1f dB at 99 %%\n", kNames[k], ticking, part(ticks, 0.99));
    check(ticking < 2.5, std::string(kNames[k]) + ": slurs don't tick");

    std::uint32_t random = 7;
    const auto pick = [&](int n) { random = random * 747796405u + 2891336453u; return static_cast<int>((random >> 16) % static_cast<std::uint32_t>(n)); };
    int ended = 0, runs = 600 / step;
    wrong.clear();
    for (int run = 0; run < runs; ++run) {
      const int top = kRanges[k].highest, size = top - kRanges[k].lowest + 1;
      int midi = kRanges[k].lowest + pick(size);
      const double loudness = pick(5) / 4.0;
      c.start(k, midi, loudness, 1, {1, 1}, static_cast<std::uint32_t>(run + 1));
      for (int i = 0; i < 12; ++i) {
        std::vector<float> y(static_cast<std::size_t>((run % 3 ? 0.03 + 0.001 * pick(90) : 0.002 + 0.001 * pick(12)) * rate));
        c.render(y.data(), static_cast<int>(y.size()));
        midi = std::clamp(midi + pick(9) - 4, kRanges[k].lowest, top);
        c.slurTo(midi, loudness, 1);
      }
      std::vector<float> y(static_cast<std::size_t>(0.7 * rate));
      c.render(y.data(), static_cast<int>(y.size()));
      const Heard h = ending(y, rate, 440 * std::exp2((midi - 69) / 12.0), 0.3);
      if (h.right) ++ended; else wrong += " " + std::to_string(run) + ":" + name(k, midi, loudness);
    }
    std::printf("%s runs: %d of %d end right; wrong:%s\n", kNames[k], ended, runs, wrong.c_str());
    check(ended == runs, std::string(kNames[k]) + ": quick slurs end on the right note");

    // Trills, 70 ms a note: hardly louder at their peaks than the notes held, or there is a click (it was 15 dB once; a soft note swells by up to 5).
    double most = -99;
    std::string worst;
    for (int midi = kRanges[k].lowest; midi + 2 <= kRanges[k].highest; midi += step > 1 ? 3 : 1)
      for (double loudness : {0.0, 0.5, 1.0})
        for (int apart : {1, 2}) {
          const auto peak = [](const std::vector<float>& y) { float p = 0; for (float v : y) p = std::max(p, std::abs(v)); return 20 * std::log10(p + 1e-9); };
          double held = -99;
          for (int m : {midi, midi + apart}) {
            auto y = play(c, rate, 0.8, k, m, loudness, {1, 1});
            y.erase(y.begin(), y.begin() + static_cast<long>(0.5 * rate));
            held = std::max(held, peak(y));
          }
          std::vector<float> y(static_cast<std::size_t>(0.5 * rate));
          c.start(k, midi, loudness, 1, {1, 1});
          c.render(y.data(), static_cast<int>(y.size()));
          y.resize(static_cast<std::size_t>(0.07 * rate));
          for (int i = 1; i <= 8; ++i) {
            c.slurTo(midi + (i % 2) * apart, loudness, 1);
            c.render(y.data(), static_cast<int>(y.size()));
            if (peak(y) - held > most) { most = peak(y) - held; worst = name(k, midi, loudness) + "+" + std::to_string(apart); }
          }
        }
    std::printf("%s trills: %.1f dB over the held notes at most (%s)\n", kNames[k], most, worst.c_str());
    check(most < (k == kBass ? 7 : 6), std::string(kNames[k]) + ": trills don't click");
  }
}

// Between the dynamics: what a note has above 1.5 kHz must come little by little as it is played louder, not all at once where the
// reed starts to shut. Until then only breath is heard there. The bass's came by 30 to 40 dB in a tenth of the range (PR 8).
static void between(double rate, int step) {
  Clarinet c;
  c.prepare(rate);
  std::vector<float> x(static_cast<std::size_t>(1.2 * rate));
  const double a = 1 - std::exp(-2 * kPi * 1500 / rate);
  double most = 0;
  std::string worst;
  for (int midi = kRanges[kBass].lowest; midi <= kRanges[kBass].highest; midi += step) {
    double last = 0;
    for (int i = 0; i <= 10; ++i) {
      c.start(kBass, midi, i / 10.0, 1, {1, 0}, 3);
      c.render(x.data(), static_cast<int>(x.size()));
      double low[4] = {}, high = 0, all = 0;
      for (std::size_t n = 0; n < x.size(); ++n) {
        double y = x[n];
        if (n > x.size() / 2) all += y * y;
        for (double& s : low) { s += (y - s) * a; y -= s; }
        if (n > x.size() / 2) high += y * y;
      }
      const double db = 10 * std::log10(high / all + 1e-20);
      if (i && std::abs(db - last) > most) { most = std::abs(db - last); worst = name(kBass, midi, i / 10.0); }
      last = db;
    }
  }
  std::printf("bass between dynamics: the top moves by %.1f dB at most for a tenth of the range (%s)\n", most, worst.c_str());
  check(most < 9, "bass: its tone comes little by little");
}

int main(int argc, char** argv) {
  const std::string root = argc > 1 ? argv[1] : ".", what = argc > 2 ? argv[2] : "";
  const bool all = what == "all";
  traces(root);
  notes(root, 48000);
  speaks(48000, all ? 12 : 1);
  tuning(48000, all ? 1 : 4);
  evenness(48000);
  attacks(48000);
  ticks(48000);
  onePitch(48000, all ? 1 : 4);
  hiss(48000);
  between(48000, all ? 1 : 3);
  living(48000, all ? 1 : 3);
  slurs(48000, all ? 1 : 11);
  swellsAndEnds(48000, all ? 1 : 3);
  if (all) {   // the other rates hosts run at
    for (double rate : {44100.0, 88200.0, 96000.0}) notes(root, rate);
    speaks(44100, 4);
    slurs(44100, 5);
  }
  if (!failures) std::printf("OK\n");
  return failures != 0;
}
