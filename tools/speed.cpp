// How fast the model runs on its own, one player at a time, without synthkit.
// Also builds for WebAssembly: docs/PLAN.md, PR 2.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>

#include "../src/model/Clarinet.h"

int main() {
  const double rate = 48000, seconds = 4;
  const struct { const char* name; int instrument, midi; } notes[] = {{"B flat", clarinet::kBFlat, 58}, {"Bass", clarinet::kBass, 46}};
  for (const auto& n : notes)
    for (const bool moving : {false, true}) {
      clarinet::Clarinet c;
      c.prepare(rate);
      float x[16];
      double best = 1e9;
      for (int go = 0; go < 3; ++go) {
        clarinet::Style style{1, 1};
        style.wander = 1;
        c.start(n.instrument, n.midi, 0.5, 1, style);
        const auto t = std::chrono::steady_clock::now();
        for (int i = 0; i < static_cast<int>(seconds * rate / 16); ++i) {
          if (moving) c.moveTo(0.5, 1 + 0.01 * std::sin(i * 0.01), 16 / rate);
          c.render(x, 16);
        }
        best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count());
      }
      std::printf("%s%s: %.0f x real time\n", n.name, moving ? ", pitch always moving" : "", seconds / best);
    }
}
