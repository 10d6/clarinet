#include "Tube.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace clarinet {

float dot(const float* a, const float* b, int count) {
  constexpr int kLanes = 32;   // as many sums side by side as the browser runs fastest
  float sums[kLanes] = {};
  int i = 0;
  for (; i + kLanes <= count; i += kLanes)
    for (int k = 0; k < kLanes; ++k) sums[k] += a[i + k] * b[i + k];
  float rest = 0;
  for (; i < count; ++i) rest += a[i] * b[i];
  for (int half = kLanes / 2; half; half /= 2)
    for (int k = 0; k < half; ++k) sums[k] += sums[k + half];
  return sums[0] + rest;
}

void readTable(const float* table, int length, double speed, float* to, int count) {
  const float gain = static_cast<float>(speed);
  // A cubic through the four nearest taps.
  const auto between = [gain](float a, float b, float c, float d, float f) {
    return gain * (b + 0.5f * f * (c - a + f * (2 * a - 5 * b + 4 * c - d + f * (3 * (b - c) + d - a))));
  };
  const int inside = std::min(count, static_cast<int>((length - 3) / speed));   // up to here all four exist
  float* last = to + count - 1;
  int n = 0;
  for (; n < count && n * speed < 1; ++n) {
    const float f = static_cast<float>(n * speed);
    last[-n] = between(0, table[0], table[1], table[2], f);
  }
  for (; n < inside; ++n) {
    const double x = n * speed;
    const int i = static_cast<int>(x);
    const float* t = table + i;
    last[-n] = between(t[-1], t[0], t[1], t[2], static_cast<float>(x - i));
  }
  const auto tap = [&](int i) { return i < length ? table[i] : 0.f; };
  for (; n < count; ++n) {
    const double x = n * speed;
    const int i = static_cast<int>(x);
    last[-n] = between(tap(i - 1), tap(i), tap(i + 1), tap(i + 2), static_cast<float>(x - i));
  }
}

void Tube::prepare(double rate) {
  fs = rate;
  int longest = 0;
  for (const Reed& r : kReeds) longest = std::max(longest, r.reflectionTaps);
  size = static_cast<int>(std::ceil(longest * rate / kTableRate / kLowestRatio)) + 2;
  back.assign(static_cast<std::size_t>(size), 0.f);
  left.assign(static_cast<std::size_t>(size), 0.f);
  past.assign(static_cast<std::size_t>(2 * size), 0.f);
  air = nullptr;
}

double Tube::white() {   // size 1 (rms), near enough to normal once it is averaged
  random = random * 747796405u + 2891336453u;
  const std::uint32_t w = ((random >> ((random >> 28) + 4)) ^ random) * 277803737u;
  return (static_cast<double>((w >> 22) ^ w) / 2147483648.0 - 1) * 1.7320508;
}

void Tube::start(int instrument, const AirColumn& column, double ratio, const Hold& hold, std::uint32_t seed) {
  reed = &kReeds[instrument];
  air = &column;
  std::fill(past.begin(), past.end(), 0.f);
  std::fill(recent, recent + kSmooth, 0.f);
  at = turn = 0;
  now = hold;
  h = before = hold.opening;
  p = phase = 0;
  random = seed * 747796405u + 2891336453u;
  ratioNow = 0;
  fade = 1;
  setRatio(ratio);
}

void Tube::slurTo(const AirColumn& column, double ratio, double seconds) {
  std::swap(left, back);
  leftTaps = taps;
  air = &column;
  ratioNow = 0;
  setRatio(ratio);
  if (now.nudge <= 0) phase = 0;   // so that the nudge starts from nothing; one still going goes on
  fade = 0;
  fadeBy = 1 / std::max(seconds * fs, 1.0);
}

void Tube::setRatio(double ratio) {
  ratio = std::clamp(ratio, kLowestRatio, kHighestRatio);
  if (ratio == ratioNow || !air) return;
  ratioNow = ratio;
  turnBy = 2 * kPi * nominalHz(air->midi) * ratio / fs;
  const double speed = kTableRate / fs * ratio;
  taps = std::min(static_cast<int>(std::ceil(reed->reflectionTaps / speed)), size - 1);
  readTable(air->reflection, reed->reflectionTaps, speed, back.data(), taps);
  // A steady flow meets no resistance: the taps add up to exactly -1.
  double sum = 0;
  for (int i = 0; i < taps; ++i) sum += back[static_cast<std::size_t>(i)];
  const float fix = static_cast<float>(-1 / sum);
  for (int i = 0; i < taps; ++i) back[static_cast<std::size_t>(i)] *= fix;
}

void Tube::run(const Hold& to, float* wave, int count, double* pressure) {
  const double w = 2 * kPi * reed->hz / fs, w2 = w * w, a = reed->damping * w / 2;
  const double zc = reed->zc, k = reed->stiffness, moved = zc * k * reed->compliance * fs / 2, width = reed->width;
  const Hold step{(to.breath - now.breath) / count, (to.opening - now.opening) / count, (to.nudge - now.nudge) / count};
  const bool nudged = to.nudge > 0 || now.nudge > 0;
  const float* const filter = back.data();
  for (int i = 0; i < count; ++i) {
    now.breath += step.breath;
    now.opening += step.opening;
    const double rest = now.opening;
    double breath = now.breath;
    if (nudged) {
      now.nudge += step.nudge;
      phase += turnBy;
      breath *= 1 + now.nudge * std::sin(phase);
    }

    // The reed. The stop, where it is shut, is 60 times as stiff and is solved
    // together with the step, so that it stays stable at any rate.
    const double stop = h < 0 ? 30 * w2 : 0;
    const double next = (2 * h - (1 - a + stop) * before - w2 * (h - rest + (breath - p) / k)) / (1 + a + stop);
    const double air_moved = moved * (next - before);
    before = h;
    h = next;

    // What comes back. The first tap is 0, so the wave being made isn't needed.
    double returned = dot(filter, past.data() + at + size - taps + 1, taps - 1);
    if (fade < 1) {
      const double in = 0.5 - 0.5 * std::cos(kPi * fade);
      returned = in * returned + (1 - in) * dot(left.data(), past.data() + at + size - leftTaps + 1, leftTaps - 1);
      fade = std::min(fade + fadeBy, 1.0);
      if (fade > 1 - 1e-9) fade = 1;
    }

    // The slit: it closes gradually, over a share of the lips' opening.
    const double soft = reed->gradual * rest, x = h / soft;
    double open = x > 30 ? h : x < -30 ? 0 : soft * std::log1p(std::exp(x));
    if (noise > 0) {
      recent[turn] = static_cast<float>(white());
      turn = (turn + 1) % kSmooth;
      float sum = 0;
      for (float v : recent) sum += v;
      open *= 1 + noise * sum * 0.35355339;
    }
    const double area = width * open, shut = 2 * returned - air_moved;   // shut: the pressure if nothing flowed
    const double drop = breath - shut, b = zc * area * area, c = std::abs(drop) * area * area;
    const double flow = std::copysign(2 * c / (b + std::sqrt(b * b + 2 * kAirDensity * c) + 1e-30), drop);
    p = shut + zc * flow;

    double out = p - returned;
    if (std::abs(out) < 1e-9) out = 0;       // tiny numbers are slow to multiply
    past[static_cast<std::size_t>(at)] = past[static_cast<std::size_t>(at + size)] = static_cast<float>(out);
    if (++at == size) at = 0;
    wave[i] = static_cast<float>(out);
    if (pressure) pressure[i] = p;
  }
  now = to;
}

}  // namespace clarinet
