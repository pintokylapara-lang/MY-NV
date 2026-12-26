#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

namespace toto {
constexpr int N = 11;
constexpr float PI = 3.14159265f;
enum Fx { Gate, Tune, EQ, Comp, DeEss, Drive, Double, Chorus, Delay, Reverb, Limit };
inline const char* names[N] = {"Gate","Tune","EQ","Comp","De-Ess","Drive","Double","Chorus","Delay","Reverb","Limit"};
inline const char* knobs[N][4] = {
 {"Umbral","Ataque","Release","Rango"}, {"Velocidad","Humanizar","Mix","Transponer"},
 {"Frecuencia","Ganancia","Q","Salida"}, {"Umbral","Ratio","Ataque","Release"},
 {"Umbral","Frecuencia","Cantidad","Release"}, {"Drive","Tono","Mix","Salida"},
 {"Tiempo","Ancho","Mix","Salida"}, {"Rate","Depth","Mix","Salida"},
 {"Tiempo","Feedback","Filtro","Mix"}, {"Tamaño","Damping","Ancho","Mix"},
 {"Techo","Release","Entrada","Salida"}};
inline const float defaults[N][4] = {
 {.25f,.1f,.3f,.8f},{.8f,0,1,.5f},{.5f,.5f,.3f,.5f},{.6f,.3f,.2f,.3f},{.6f,.6f,.5f,.3f},{.2f,.7f,.5f,.5f},
 {.4f,.7f,.3f,.5f},{.2f,.4f,.3f,.5f},{.35f,.3f,.6f,.2f},{.5f,.5f,.8f,.2f},{.95f,.3f,0,.5f}};

inline float db(float d) { return std::pow(10.f, d / 20.f); }

struct Line {
  std::vector<float> b; int w = 0;
  void init(int n) { b.assign((size_t) n, 0.f); w = 0; }
  void push(float x) { b[(size_t) w] = x; w = (w + 1) % (int) b.size(); }
  float read(float d) const {               // d = muestras hacia atrás, >= 1
    float p = (float) w - d; while (p < 0) p += (float) b.size();
    int i = (int) p; float f = p - (float) i; i %= (int) b.size();
    return b[(size_t) i] * (1 - f) + b[(size_t) ((i + 1) % (int) b.size())] * f;
  }
};

struct Engine {
  float sr = 48000;
  std::atomic<float> p[N][4];
  std::atomic<bool> on[N];
  std::atomic<std::uint64_t> order { 0xA9876543210ull };   // 4 bits por posición, sin locks
  std::atomic<int> key { 0 }, scale { 0 };                  // escala: 0 cromática, 1 mayor, 2 menor
  std::atomic<float> detectedHz { 0 }, targetHz { 0 }, reduction { 1 }, gateRed { 1 }, limRed { 1 }, inGain { 0 }, outGain { 0 }, inPeak { 0 }, outPeak { 0 };
  std::atomic<bool> lowLatency { false };

  // estado
  float gateEnv = 0, gateG = 1, compEnv = 0, essEnv = 0, limG = 1;
  float essLP[2]{}, driveLP[2]{}, dlyLP[2]{}, ic1[2]{}, ic2[2]{};
  float lfoD = 0, lfoC = 0, shiftPh = 0, ratio = 1, wanted = 1;
  Line shift[2], dbl[2], cho[2], dly[2], comb[2][4], ap[2][2];
  float combLP[2][4]{};
  std::vector<float> mono; int fill = 0;

  Engine() { for (int i = 0; i < N; ++i) { on[i] = (i == Gate || i == Tune || i == Comp || i == Limit);
             for (int k = 0; k < 4; ++k) p[i][k] = defaults[i][k]; } }

  void prepare(float rate) {
    sr = rate;
    const int combLen[4] = {1557,1617,1491,1422}, apLen[2] = {556,441};
    for (int c = 0; c < 2; ++c) {
      shift[c].init((int) (sr * .1f)); dbl[c].init((int) (sr * .1f)); cho[c].init((int) (sr * .1f));
      dly[c].init((int) (sr * 1.1f));
      for (int i = 0; i < 4; ++i) { comb[c][i].init((int) ((combLen[i] + 23 * c) * sr / 44100)); combLP[c][i] = 0; }
      for (int i = 0; i < 2; ++i) ap[c][i].init((int) ((apLen[i] + 23 * c) * sr / 44100));
      essLP[c] = driveLP[c] = dlyLP[c] = ic1[c] = ic2[c] = 0;
    }
    mono.assign(2048, 0.f); fill = 0; ratio = wanted = 1;
    gateEnv = compEnv = essEnv = 0; gateG = limG = 1;
  }

  float coef(float ms) const { return std::exp(-1.f / (ms * .001f * sr)); }
  float follow(float& e, float x, float att, float rel) { float c = x > e ? coef(att) : coef(rel); return e = x + c * (e - x); }

  bool allowed(int note) const {
    static const int masks[3] = {0xFFF, 0xAB5, 0x5AD};
    return (masks[scale.load()] >> (((note - key.load()) % 12 + 12) % 12)) & 1;
  }

  void detect() {                                   // YIN reducido
    const int W = (int) mono.size() / 2, lo = (int) (sr / 800), hi = std::min(W - 1, (int) (sr / 70));
    float sum = 0, best = 0;
    auto diff = [&](int lag) { float d = 0; for (int i = 0; i < W; i += 2) { float e = mono[(size_t) i] - mono[(size_t) (i + lag)]; d += e * e; } return d; };
    for (int lag = 1; lag <= hi; ++lag) {
      float d = diff(lag); sum += d;
      if (lag >= lo && sum > 1e-6f && d * lag / sum < .15f) {
        float next = diff(lag + 1);
        while (lag < hi && next < d) { d = next; next = diff(++lag + 1); }
        float prev = diff(lag - 1), den = prev - 2 * d + next;
        best = (float) lag + (den != 0 ? .5f * (prev - next) / den : 0);
        break;
      }
    }
    if (best <= 0) { detectedHz = 0; wanted = 1; return; }
    float hz = sr / best, midi = 69 + 12 * std::log2(hz / 440);
    int c = (int) std::lround(midi), note = c;
    float dist = 99;
    for (int n = c - 2; n <= c + 2; ++n) if (allowed(n) && std::fabs(n - midi) < dist) { dist = std::fabs(n - midi); note = n; }
    float err = (float) note - midi, keep = p[Tune][1] * .5f;           // humanizar = tolerancia
    err = std::copysign(std::max(0.f, std::fabs(err) - keep), err);
    wanted = std::pow(2.f, (err + std::round((p[Tune][3] - .5f) * 24)) / 12);
    detectedHz = hz; targetHz = 440 * std::pow(2.f, (note - 69) / 12.f);
  }

  void run(int fx, float& l, float& r) {
    float a = p[fx][0], b = p[fx][1], c = p[fx][2], d = p[fx][3];
    float* x[2] = {&l, &r};
    float peak = std::max(std::fabs(l), std::fabs(r));
    switch (fx) {
      case Gate: {
        float e = follow(gateEnv, peak, 1, 50);
        float t = e > db(-80 + 60 * a) ? 1.f : db(-60 * d);
        float k = t > gateG ? coef(.1f + 20 * b) : coef(20 + 400 * c);
        gateG = t + k * (gateG - t); l *= gateG; r *= gateG; break; }
      case Tune: {
        mono[(size_t) fill++] = .5f * (l + r);
        if (fill == (int) mono.size()) { detect(); std::copy(mono.begin() + 512, mono.end(), mono.begin()); fill -= 512; }
        float k = coef(1 + 250 * (1 - a));
        ratio = wanted + k * (ratio - wanted);
        float W = (lowLatency ? .012f : .03f) * sr;
        shiftPh += (1 - ratio) / W; shiftPh -= std::floor(shiftPh);
        for (int ch = 0; ch < 2; ++ch) {
          shift[ch].push(*x[ch]); float y = 0;
          for (int t = 0; t < 2; ++t) { float ph = shiftPh + .5f * t; ph -= std::floor(ph);
            float g = std::sin(PI * ph); y += g * g * shift[ch].read(1 + ph * W); }
          *x[ch] += c * (y - *x[ch]);
        } break; }
      case EQ: {                                    // campana SVF
        float f = 40 * std::pow(400.f, a), A = std::pow(10.f, (b - .5f) * 36 / 40), Q = .3f + 8 * c * c;
        float g = std::tan(PI * std::min(f, sr * .45f) / sr), k = 1 / (Q * A);
        float a1 = 1 / (1 + g * (g + k)), a2 = g * a1, a3 = g * a2;
        for (int ch = 0; ch < 2; ++ch) {
          float v0 = *x[ch], v3 = v0 - ic2[ch], v1 = a1 * ic1[ch] + a2 * v3, v2 = ic2[ch] + a2 * ic1[ch] + a3 * v3;
          ic1[ch] = 2 * v1 - ic1[ch]; ic2[ch] = 2 * v2 - ic2[ch];
          *x[ch] = (v0 + k * (A * A - 1) * v1) * db((d - .5f) * 24);
        } break; }
      case Comp: {
        float e = follow(compEnv, peak, .5f + 80 * c, 20 + 500 * d);
        float over = std::max(0.f, 20 * std::log10(e + 1e-9f) - (-50 + 50 * a));
        float g = db(-over * (1 - 1 / (1 + 19 * b))); reduction = g; l *= g; r *= g; break; }
      case DeEss: {
        float k = 1 - std::exp(-2 * PI * (3000 + 7000 * b) / sr), hp[2];
        for (int ch = 0; ch < 2; ++ch) { essLP[ch] += k * (*x[ch] - essLP[ch]); hp[ch] = *x[ch] - essLP[ch]; }
        float e = follow(essEnv, std::max(std::fabs(hp[0]), std::fabs(hp[1])), 1, 10 + 200 * d), th = db(-50 + 40 * a);
        float cut = e > th ? c * (1 - th / e) : 0;
        l -= cut * hp[0]; r -= cut * hp[1]; break; }
      case Drive:
        for (int ch = 0; ch < 2; ++ch) { float g = 1 + 20 * a, y = std::tanh(g * *x[ch]) / std::tanh(g);
          driveLP[ch] += (.05f + .95f * b) * (y - driveLP[ch]);
          *x[ch] = (*x[ch] + c * (driveLP[ch] - *x[ch])) * db((d - .5f) * 24); } break;
      case Double: case Chorus: {
        bool isD = fx == Double; float& ph = isD ? lfoD : lfoC;
        ph += (isD ? .3f : .05f + 5 * a) / sr; ph -= std::floor(ph);
        for (int ch = 0; ch < 2; ++ch) {
          Line& ln = isD ? dbl[ch] : cho[ch]; ln.push(*x[ch]);
          float lfo = std::sin(2 * PI * (ph + .25f * ch));
          float ms = isD ? 12 + 25 * a + ch * 11 * b + lfo : 8 + 6 * b * lfo;
          *x[ch] = (*x[ch] + c * ln.read(ms * .001f * sr)) * db((d - .5f) * 24);
        } break; }
      case Delay:
        for (int ch = 0; ch < 2; ++ch) { float y = dly[ch].read((.02f + .98f * a) * sr);
          dlyLP[ch] += (.05f + .95f * c) * (y - dlyLP[ch]);
          dly[ch].push(*x[ch] + .9f * b * dlyLP[ch]); *x[ch] += d * dlyLP[ch]; } break;
      case Reverb: {
        float in = .5f * (l + r) * .3f, wet[2] = {0, 0};
        for (int ch = 0; ch < 2; ++ch) {
          for (int i = 0; i < 4; ++i) { Line& q = comb[ch][i]; float y = q.read((float) q.b.size());
            combLP[ch][i] += (1 - .8f * b) * (y - combLP[ch][i]);
            q.push(in + (.7f + .27f * a) * combLP[ch][i]); wet[ch] += y; }
          for (int i = 0; i < 2; ++i) { Line& q = ap[ch][i]; float y = q.read((float) q.b.size());
            q.push(wet[ch] + .5f * y); wet[ch] = y - wet[ch]; }
        }
        float m = .5f * (wet[0] + wet[1]);
        l += d * (m + c * (wet[0] - m)); r += d * (m + c * (wet[1] - m)); break; }
      case Limit: {
        float in = db(18 * c), ceil = db(-12 + 12 * a);
        float t = std::min(1.f, ceil / (peak * in + 1e-9f));
        limG = t < limG ? t : t + coef(20 + 500 * b) * (limG - t);
        float out = db((d - .5f) * 24); l *= in * limG * out; r *= in * limG * out; break; }
    }
  }

  void process(float* left, float* right, int n) {
    auto o = order.load();
    float gi = db(inGain), go = db(outGain), ip = 0, op = 0;
    for (int i = 0; i < n; ++i) {
      left[i] *= gi; right[i] *= gi; ip = std::max(ip, std::fabs(left[i]));
      for (int s = 0; s < N; ++s) { int fx = (int) ((o >> (4 * s)) & 15); if (on[fx]) run(fx, left[i], right[i]); }
      left[i] *= go; right[i] *= go; op = std::max(op, std::fabs(left[i]));
    }
    inPeak = ip; outPeak = op; gateRed = gateG; limRed = limG;
  }

  void move(int slot, int dir) {                    // intercambia con la vecina
    int other = slot + dir; if (other < 0 || other >= N) return;
    auto o = order.load(); auto v = ((o >> (4 * slot)) ^ (o >> (4 * other))) & 15;
    order = o ^ (v << (4 * slot)) ^ (v << (4 * other));
  }
};
}
