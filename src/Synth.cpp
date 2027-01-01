// Clarinet: the synthkit side. The clarinet itself is in src/model/.
#include <synthkit/synth.h>

#include <algorithm>
#include <array>
#include <cmath>

#include "model/Clarinet.h"

using namespace sk;

struct ClarinetSynth;

// One player. There is no kit envelope: the breath and the reed shape the note.
//
// A tongued note starts on a clarinet of its own while the last one rings out, so
// nothing clicks. A slurred one goes on with the same clarinet: the fingers move
// while the reed plays on. With glide they run through the notes in between.
struct Player : Voice {
  explicit Player(ClarinetSynth& s) : synth(s) {}

  void prepare(const PrepareInfo& info) override;
  void start(const NoteOn& n, const StartInfo& s) override;
  void release() override { held = false; }
  void render(VoiceContext& ctx, Buffer& out) override;
  bool active() const override;

  ClarinetSynth& synth;

  struct Instrument {
    clarinet::Clarinet clarinet;
    float gain = 0, fade = 0;   // fade: how much the gain drops per sample, once replaced
  };
  std::array<Instrument, 3> instruments;
  int playing = -1;             // which one has the note
  int kind = 0;                 // B flat, A or bass, chosen as the note starts
  int note = 62;                // the fingering: the nearest semitone to the key's pitch
  int target = 62;              // the key's, while a glide is on its way there
  bool held = false, waiting = false, slurred = false, gliding = false;
  float velocity = 0;
  float sampleRate = 48000;
};

struct ClarinetSynth : Synth {
  Param instrument, dynamics, velLoudness, attack, velAttack, release, steady, breath, wander;
  Param vibratoDepth, vibratoRate, vibratoDelay;

  void defineParams(ParamBuilder& b) override {
    instrument = b.add("instrument").name("Instrument").choices({"B♭", "A", "Bass"}).group("Playing");   // as clarinet::Instrument: add to the end only
    dynamics = b.add("dynamics").name("Dynamics").range(0, 100).def(50).unit("%").smoothing(30).modulatable().group("Playing")
                .cc(1).cc(2).cc(11);   // mod wheel, breath, expression
    velLoudness = b.add("dynamics.vel").name("Velocity to Loudness").range(0, 100).def(50).unit("%").group("Playing");
    attack = b.add("attack").name("Attack").range(0, 100).def(50).unit("%").group("Playing");
    velAttack = b.add("attack.vel").name("Velocity to Attack").range(0, 100).def(50).unit("%").group("Playing");
    release = b.add("release").name("Release").range(0.05, 0.8).log().def(0.22).unit("s").group("Playing");
    breath = b.add("breath").name("Breath").range(0, 200).def(100).unit("%").modulatable().group("Player");
    wander = b.add("wander").name("Wander").range(0, 200).def(100).unit("%").modulatable().group("Player");
    steady = b.add("steady").name("Pitch Correction").range(0, 100).def(50).unit("%").group("Player");
    vibratoDepth = b.add("vibrato.depth").name("Vibrato").range(0, 20).exp(2).def(0).unit("ct").modulatable().group("Vibrato");
    vibratoRate = b.add("vibrato.rate").name("Vibrato Rate").range(3, 8).def(5).unit("Hz").modulatable().group("Vibrato");
    vibratoDelay = b.add("vibrato.delay").name("Vibrato Delay").range(0, 2).def(0.3).unit("s").group("Vibrato");
  }

  std::unique_ptr<Voice> makeVoice() override { return std::make_unique<Player>(*this); }
};

// Sound pressure at 1 m to the output: held ff notes peak at -3 to -9 dBFS. Loudness.h has made the instruments equally loud.
static constexpr float kOutputPerPascal = 0.36f;
static constexpr float kHandOver = 0.04f;   // s: how long a replaced note takes to go

void Player::prepare(const PrepareInfo& info) {
  sampleRate = static_cast<float>(info.sampleRate);
  for (auto& i : instruments) {
    i.clarinet.prepare(info.sampleRate);
    i.gain = i.fade = 0;
  }
  playing = -1;
  held = waiting = slurred = gliding = false;
}

// The note begins in render(), where the parameters can be read.
void Player::start(const NoteOn& n, const StartInfo& s) {
  note = static_cast<int>(std::lround(s.pitch));
  velocity = n.vel;
  slurred = s.legato && playing >= 0 && instruments[static_cast<std::size_t>(playing)].clarinet.blowing();
  held = waiting = true;
}

bool Player::active() const {
  if (waiting) return true;
  for (auto& i : instruments)
    if (i.gain > 0 && i.clarinet.sounding()) return true;
  return false;
}

void Player::render(VoiceContext& ctx, Buffer& out) {
  // Velocity bends the dynamics knob's travel, so its ends stay pp and ff.
  const float touch = velocity - 0.63f;   // 80 of 127 changes nothing
  const float knob = ctx.get(synth.dynamics) / 100, bend = 9 * touch * ctx.get(synth.velLoudness) / 100;
  const double loudness = std::pow(std::max(knob, 0.f), std::exp2(-bend));

  // With glide the pitch is still on its way from the last note, and the fingers follow it, a semitone at a time.
  const double pitch = 69 + 12 * std::log2(ctx.pitchHz() / 440);
  if (waiting) {
    target = note;
    gliding = slurred && std::abs(pitch - target) > 0.6;
    if (gliding) note = static_cast<int>(std::lround(pitch));
  } else if (gliding && std::abs(pitch - note) > 0.6) {
    note = static_cast<int>(std::lround(pitch));
    waiting = slurred = true;
    gliding = note != target;
  }
  if (waiting && !slurred) kind = ctx.choice(synth.instrument);
  const bool playable = clarinet::playable(kind, note);
  // Scales, A4, bend, glide: the tube a little shorter or longer than the
  // fingering's. And the player's own tuning.
  const double asked = 1200 * std::log2(ctx.pitchHz() / clarinet::nominalHz(note));
  const double ratio = playable ? clarinet::ratioFor(kind, note, asked, loudness, ctx.get(synth.steady) / 100) : 1;

  const double wander = ctx.get(synth.wander) / 100;
  const clarinet::Vibrato vibrato{ctx.get(synth.vibratoDepth) / clarinet::kVibratoCents, ctx.get(synth.vibratoRate), ctx.get(synth.vibratoDelay)};

  if (waiting && slurred && playable) {
    waiting = slurred = false;
    instruments[static_cast<std::size_t>(playing)].clarinet.slurTo(note, loudness, ratio);
  } else if (waiting) {
    waiting = slurred = gliding = false;
    if (playing >= 0) {   // the last note gives way
      auto& last = instruments[static_cast<std::size_t>(playing)];
      last.clarinet.stop(kHandOver);
      last.fade = last.gain / (kHandOver * sampleRate);
    }
    playing = -1;
    if (playable) {
      int free = 0;       // an idle clarinet, else the quietest
      for (int i = 1; i < static_cast<int>(instruments.size()); ++i) {
        const auto level = [this](int k) { auto& x = instruments[static_cast<std::size_t>(k)]; return x.clarinet.sounding() ? x.gain : -1.f; };
        if (level(i) < level(free)) free = i;
      }
      playing = free;
      auto& now = instruments[static_cast<std::size_t>(free)];
      const double a = std::clamp(ctx.get(synth.attack) / 100 + 1.35f * touch * ctx.get(synth.velAttack) / 100, 0.f, 1.f);
      clarinet::Style style;
      style.tongue = a < 0.5 ? 2 * a : a + 0.5;   // breathed, as the research tongues, hard
      style.noise = 1;
      style.wander = wander;
      style.vibrato = vibrato;
      now.clarinet.start(kind, note, loudness, ratio, style, static_cast<std::uint32_t>(rng().uniform() * 2147483648.0));
      now.gain = kOutputPerPascal;
      now.fade = 0;
    }
  } else if (playing >= 0) {
    instruments[static_cast<std::size_t>(playing)].clarinet.moveTo(loudness, ratio, static_cast<double>(out.frames) / sampleRate);
  }
  if (playing >= 0) {
    clarinet::Clarinet& now = instruments[static_cast<std::size_t>(playing)].clarinet;
    now.setBreath(ctx.get(synth.breath) / 100);
    now.setWander(wander);
    now.setVibrato(vibrato);
  }
  if (!held && playing >= 0) instruments[static_cast<std::size_t>(playing)].clarinet.stop(ctx.get(synth.release));

  for (auto& i : instruments) {
    if (i.gain <= 0 || !i.clarinet.sounding()) continue;
    float sound[kControlBlock];
    i.clarinet.render(sound, out.frames);
    for (int k = 0; k < out.frames; ++k) {
      out.add(k, sound[k] * i.gain);
      if (i.fade > 0) i.gain = std::max(0.f, i.gain - i.fade);
    }
  }
}

SK_SYNTH(ClarinetSynth)
