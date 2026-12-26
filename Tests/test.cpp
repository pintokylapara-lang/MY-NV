#include "../Source/Engine.h"
#include <cassert>
#include <cstdio>
using namespace toto;
int main() {
  const float sr = 48000;
  { Engine e; e.prepare(sr); for (int i = 0; i < N; ++i) e.on[i] = (i == Tune);
    std::vector<float> l(96000), r(96000);
    for (size_t i = 0; i < l.size(); ++i) l[i] = r[i] = .5f * std::sin(2 * PI * 226 * i / sr);
    e.process(l.data(), r.data(), (int) l.size());
    int z = 0; for (int i = 48001; i < 96000; ++i) z += l[i-1] < 0 && l[i] >= 0;
    std::printf("Tune: entrada 226 Hz, detectado %.1f, objetivo %.1f, salida ~%.1f Hz\n", e.detectedHz.load(), e.targetHz.load(), z * sr / 47999); }
  for (int fx = 0; fx <= N; ++fx) {
    Engine e; e.prepare(sr); for (int i = 0; i < N; ++i) e.on[i] = (fx == N || i == fx);
    float peak = 0; unsigned s = 1;
    for (int b = 0; b < 400; ++b) { float l[256], r[256];
      for (int i = 0; i < 256; ++i) { s = s * 1664525u + 1013904223u; l[i] = r[i] = (s >> 8) / 16777216.f - .5f; }
      if (b % 50 == 0) e.move(b / 50, 1);
      e.process(l, r, 256);
      for (int i = 0; i < 256; ++i) { assert(std::isfinite(l[i]) && std::isfinite(r[i])); peak = std::max(peak, std::fabs(l[i])); } }
    std::printf("%-7s ok, pico %.2f\n", fx == N ? "Cadena" : names[fx], peak);
  }
}
