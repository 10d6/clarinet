// Plays the model on its own, without synthkit: separate notes, one after another.
//   clarinet_play out.wav bb "58:p 60:mf:.5 -:1 63:f:2" [tempo] [seconds of release]
// bb, a or bass. Each note is MIDI number (as it sounds):loudness:beats; ~60 slurs to it from the note before; - is a rest. Loudness: pp p mp mf f ff, or 0 to 1.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <string>

#include "../src/model/Clarinet.h"

int main(int argc, char** argv) {
  if (argc < 4) { std::puts("clarinet_play out.wav bb|a|bass \"58:p 60:mf:.5 -:1 63:f:2\" [tempo] [release]"); return 1; }
  const int rate = 48000;
  const double beat = 60 / (argc > 4 ? std::atof(argv[4]) : 60), release = argc > 5 ? std::atof(argv[5]) : 0.1;
  const std::string who = argv[2];
  const int instrument = who == "bass" ? clarinet::kBass : who == "a" ? clarinet::kA : clarinet::kBFlat;
  clarinet::Clarinet c;
  c.prepare(rate);
  std::vector<float> out;
  const auto render = [&](double seconds) {
    const auto n = static_cast<std::size_t>(std::max(seconds, 0.0) * rate);
    out.resize(out.size() + n);
    c.render(out.data() + out.size() - n, static_cast<int>(n));
  };
  std::istringstream notes(argv[3]);
  std::uint32_t seed = 0;
  std::vector<std::string> words;
  for (std::string word; notes >> word;) words.push_back(word);
  for (std::size_t w = 0; w < words.size(); ++w) {
    const bool slurred = words[w][0] == '~', slurs = w + 1 < words.size() && words[w + 1][0] == '~';
    const std::string word = words[w].substr(slurred);
    std::string part[3] = {"-", "mf", "1"};
    std::istringstream s(word);
    for (auto& p : part) if (!std::getline(s, p, ':')) break;
    const double length = (part[2].empty() ? 1 : std::atof(part[2].c_str())) * beat;
    if (part[0] == "-") { render(length); continue; }
    static const char* names[] = {"pp", "p", "mp", "mf", "f", "ff"};
    static const double values[] = {0, 0.2, 0.35, 0.5, 0.75, 1};
    double loudness = part[1].empty() ? 0.5 : std::atof(part[1].c_str());
    for (int i = 0; i < 6; ++i) if (part[1] == names[i]) loudness = values[i];
    const int midi = std::atoi(part[0].c_str());
    const double ratio = clarinet::playable(instrument, midi) ? clarinet::ratioFor(instrument, midi, 0, loudness, 1) : 1;
    if (slurred) c.slurTo(midi, loudness, ratio);
    else c.start(instrument, midi, loudness, ratio, {1, 1}, ++seed);
    if (slurs) { render(length); continue; }
    render(length - release);
    c.stop(release);
    render(release);
  }
  render(1);
  FILE* file = std::fopen(argv[1], "wb");
  if (!file) return 1;
  const auto u32 = [&](std::uint32_t v) { std::fwrite(&v, 4, 1, file); };
  const auto u16 = [&](std::uint16_t v) { std::fwrite(&v, 2, 1, file); };
  const auto bytes = static_cast<std::uint32_t>(out.size() * 2);
  std::fwrite("RIFF", 1, 4, file); u32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, file);
  u32(16); u16(1); u16(1); u32(rate); u32(rate * 2); u16(2); u16(16);
  std::fwrite("data", 1, 4, file); u32(bytes);
  double peak = 0;
  for (float v : out) {
    peak = std::max(peak, std::abs(static_cast<double>(v)));
    u16(static_cast<std::uint16_t>(static_cast<std::int16_t>(std::lround(std::clamp(v * 0.5f, -1.f, 1.f) * 32767))));   // full scale = 2 Pa
  }
  std::fclose(file);
  std::printf("%.1f s, peak %.2f Pa\n", static_cast<double>(out.size()) / rate, peak);
}
