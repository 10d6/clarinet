#include "Clarinet.h"

#include <algorithm>
#include <cstddef>

namespace clarinet {

static constexpr double kSteadyHz = 25;    // below this is taken out
// A stopped note has rung out when it stays this quiet this long: 90 dB below a soft note, and more
// than a period of the lowest. Air goes on trickling through the tube for longer, unheard.
static constexpr double kRungOut = 1e-6, kRungOutTime = 0.02;   // Pa, s

void Clarinet::prepare(double outputRate, double leastRate) {
  rate = outputRate;
  times = std::clamp(static_cast<int>(std::ceil(leastRate / outputRate - 1e-6)), 1, 4);
  const double fast = rate * times;
  tube.prepare(fast);
  for (Tone& t : tones) t.prepare(rate);
  note.setRate(fast / Tube::kStep);

  // Low-pass, for taking every `times`th sample.
  lower.assign(1, 1.f);
  if (times > 1) {
    const int reach = kReach * times;
    lower.resize(static_cast<std::size_t>(2 * reach + 1));
    const double cut = 0.45 / times;       // of the fast rate
    double sum = 0;
    for (int n = -reach; n <= reach; ++n) {
      const double x = kPi * n / (reach + 1), window = 0.42 + 0.5 * std::cos(x) + 0.08 * std::cos(2 * x);
      const double tap = (n ? std::sin(2 * kPi * cut * n) / (kPi * n) : 2 * cut) * window;
      lower[static_cast<std::size_t>(n + reach)] = static_cast<float>(tap);
      sum += tap;
    }
    for (auto& t : lower) t = static_cast<float>(t / sum);
  }
  holes.assign(static_cast<std::size_t>(std::ceil(kRadiationTaps * fast / kTableRate)), 0.f);
  size = static_cast<int>(holes.size() + lower.size()) - 1;
  for (auto& o : outsides) o.assign(static_cast<std::size_t>(size), 0.f);
  past.assign(static_cast<std::size_t>(2 * size), 0.f);

  const double w = std::tan(kPi * kSteadyHz / rate), q = std::sqrt(2.0);
  b0 = 1 / (1 + q * w + w * w);
  a1 = 2 * (w * w - 1) * b0;
  a2 = (1 - q * w + w * w) * b0;
  alive = false;
}

// What the open holes and the bell do to the wave, and the low-pass, as one filter.
void Clarinet::hearFrom(const AirColumn& column) {
  auto& outside = outsides[mine];
  const int n = static_cast<int>(holes.size());
  readTable(column.radiation, kRadiationTaps, kTableRate / (rate * times), holes.data(), n);
  std::fill(outside.begin(), outside.end(), 0.f);
  for (std::size_t j = 0; j < lower.size(); ++j)
    for (int i = 0; i < n; ++i) outside[static_cast<std::size_t>(i) + j] += holes[static_cast<std::size_t>(i)] * lower[j];
}

void Clarinet::start(int instrument_, int midi_, double loudness, double ratio, const Style& style_, std::uint32_t seed) {
  if (!playable(instrument_, midi_)) return;
  instrument = instrument_;
  midi = midi_;
  style = style_;
  mine = 0;
  slid = 1;
  next.waits = false;
  const AirColumn& column = columnOf(instrument, midi);
  ratioNow = ratioGoal = ratio;
  ratioSteps = 0;
  steps = 0;
  retune = false;
  note.start(instrument, midi, loudness, style);
  const Hold hold = style.hold ? *style.hold : holdFor(instrument, midi, loudness);
  tube.start(instrument, column, ratio, {0, hold.opening}, seed);
  gain = hold.gain;
  gainStep = 0;
  blowNoise(loudness);
  hearFrom(column);
  hzNow = hzGoal = soundingHz(instrument, midi, ratio, loudness);
  base = loudness;
  lived = tuned = faint = 1;
  life.start(tube.sampleRate() / Tube::kStep / kLifeSteps, seed);
  setVibrato(style.vibrato);
  tone().start(instrument, midi, hzNow, loudness, seed, style.voiced);
  tone().setAir(style.noise * breath);
  setWander(style.wander);
  std::fill(past.begin(), past.end(), 0.f);
  at = 0;
  used = Tube::kStep;
  quiet = 0;
  heard[mine] = {};
  alive = true;
}

void Clarinet::slurTo(int midi_, double loudness, double ratio) {
  if (!alive || !playable(instrument, midi_)) return;
  if (slid < 1) next = {true, midi_, loudness, ratio};   // at most 16 ms; only the latest counts
  else finger(midi_, loudness, ratio);
}

void Clarinet::finger(int midi_, double loudness, double ratio) {
  const double fingers = midi_ < midi ? kSlurFadeDown : kSlurFade;
  midi = midi_;
  const Tone& last = tone();
  lastGain = gain;
  mine = 1 - mine;
  slid = 0;
  slideBy = 1 / (fingers * rate);
  const AirColumn& column = columnOf(instrument, midi);
  hearFrom(column);
  base = loudness;
  note.slurTo(midi, withLife(loudness));
  tube.slurTo(column, ratio * lived, fingers);
  tuned = lived;
  ratioNow = ratioGoal = ratio;
  ratioSteps = 0;
  retune = false;
  blowNoise(loudness);
  hzNow = hzGoal = soundingHz(instrument, midi, ratio, loudness);
  gain = holdFor(instrument, midi, loudness).gain;
  heard[mine] = heard[1 - mine];
  gainStep = 0;
  tone().start(instrument, midi, hzNow * lived, withLife(loudness), static_cast<std::uint32_t>(midi) * 2654435761u + steps, style.voiced);
  tone().setAir(style.noise * breath);
  tone().follow(last);
}

void Clarinet::blowNoise(double loudness) {
  noiseShare = (quietTube(instrument, midi) ? kUpperNoise : 1) * std::exp2((1 - std::clamp(loudness, 0.0, 1.0)) * kTubeNoiseSoft * 0.1660964);
  tube.setNoise(style.noise * noiseShare);
}

void Clarinet::moveTo(double loudness, double ratio, double seconds) {
  if (!alive) return;
  if (next.waits) {   // the fingers are behind: this is for where they are going
    next.loudness = loudness;
    next.ratio = ratio;
    return;
  }
  base = loudness;
  note.moveTo(withLife(loudness), seconds);
  blowNoise(loudness);
  tone().setLoudness(withLife(loudness));
  const double hz = soundingHz(instrument, midi, ratio, loudness);
  if (ratio == ratioGoal && hz == hzGoal) return;
  ratioGoal = ratio;
  hzGoal = hz;
  ratioSteps = std::max(static_cast<int>(std::lround(seconds * tube.sampleRate() / Tube::kStep)), 1);
}

// The player isn't a machine: a little more or less breath and lip, all the time.
void Clarinet::live() {
  life.tick(base);
  note.moveTo(withLife(base), kLifeSteps * Tube::kStep / tube.sampleRate());
  tone().setLoudness(withLife(base));
  faint = std::exp2(std::min(base + life.loudness, 0.0) * kSoftestStep);   // the tables end at pp, a player's unsteadiness doesn't
  lived = std::exp2(life.cents / 1200);
  if (std::abs(lived / tuned - 1) > kLifeRetunes) {
    tuned = lived;
    tone().setPitch(hzNow * lived);
    retune = true;
  }
}

void Clarinet::render(float* out, int frames) {
  for (int i = 0; i < frames; ++i) {
    if (!alive) { out[i] = 0; continue; }
    for (int k = 0; k < times; ++k) {
      if (used == Tube::kStep) {
        if (ratioSteps > 0) {
          hzNow += (hzGoal - hzNow) / ratioSteps;
          tone().setPitch(hzNow * lived);
          ratioNow += (ratioGoal - ratioNow) / ratioSteps--;
          retune = true;
        }
        if (steps % kLifeSteps == 0 && !style.hold && life.moves()) live();
        if (++steps % 2 == 0 && retune) {   // not every step: it costs about as much as playing one
          tube.setRatio(ratioNow * lived);
          tuned = lived;
          retune = false;
        }
        const Hold hold = note.next();
        gainStep = (hold.gain * faint - gain) * times / Tube::kStep;
        tone().setBlowing(hold.sound);
        tube.run(hold, wave);
        used = 0;
      }
      past[static_cast<std::size_t>(at)] = past[static_cast<std::size_t>(at + size)] = wave[used++];
      if (++at == size) at = 0;
    }
    gain += gainStep;
    double y = heard[mine].process(dot(outsides[mine].data(), past.data() + at, size), b0, a1, a2);
    if (style.tone) y = tone().process(y);
    double sound = y * gain;
    if (slid < 1) {
      const int last = 1 - mine;
      double z = heard[last].process(dot(outsides[last].data(), past.data() + at, size), b0, a1, a2);
      if (style.tone) z = tones[last].process(z);
      const double in = risen(slid);
      sound = in * sound + (1 - in) * z * lastGain;
      slid += slideBy;
      if (slid >= 1) {
        slid = 1;
        if (next.waits) {
          next.waits = false;
          finger(next.midi, next.loudness, next.ratio);
        }
      }
    }
    out[i] = static_cast<float>(sound);
    quiet = std::abs(y) < kRungOut ? quiet + 1 : 0;
    if (!note.blowing() && quiet > kRungOutTime * rate) alive = false;
  }
}

}  // namespace clarinet
