#include <juce_audio_utils/juce_audio_utils.h>
#include "Engine.h"
#include <BinaryData.h>
using namespace toto;

struct Processor : juce::AudioProcessor {
  Engine e;
  juce::AudioParameterFloat* par[N][4];
  juce::AudioParameterBool* act[N];
  juce::AudioParameterBool* bypass;
  juce::AudioParameterBool *lowLat;
  juce::AudioParameterFloat *inG, *outG;
  juce::AudioParameterChoice *key, *scale;
  float scope[512]{}; std::atomic<int> pos { 0 };

  Processor() : AudioProcessor(BusesProperties().withInput("In", juce::AudioChannelSet::stereo()).withOutput("Out", juce::AudioChannelSet::stereo())) {
    for (int i = 0; i < N; ++i) {
      juce::String id(i), nm(names[i]);
      addParameter(act[i] = new juce::AudioParameterBool({"on" + id, 1}, nm + " On", e.on[i].load()));
      for (int k = 0; k < 4; ++k) addParameter(par[i][k] = new juce::AudioParameterFloat({"p" + id + "_" + juce::String(k), 1}, nm + " " + juce::String::fromUTF8(knobs[i][k]), 0.f, 1.f, defaults[i][k]));
    }
    addParameter(bypass = new juce::AudioParameterBool({"bypass", 1}, "Bypass", false));
    addParameter(lowLat = new juce::AudioParameterBool({"lowlat", 1}, "Low Latency", false));
    addParameter(inG = new juce::AudioParameterFloat({"in", 1}, "Entrada dB", -24.f, 24.f, 0.f));
    addParameter(outG = new juce::AudioParameterFloat({"out", 1}, "Salida dB", -24.f, 24.f, 0.f));
    addParameter(key = new juce::AudioParameterChoice({"key", 1}, "Tono", {"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"}, 0));
    addParameter(scale = new juce::AudioParameterChoice({"scale", 1}, "Escala", {"Cromatica","Mayor","Menor"}, 0));
  }
  void prepareToPlay(double sr, int) override { e.prepare((float) sr); }
  void releaseResources() override {}
  bool isBusesLayoutSupported(const BusesLayout& l) const override {
    return l.getMainInputChannelSet() == juce::AudioChannelSet::stereo() && l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }
  void processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer&) override {
    juce::ScopedNoDenormals nd;
    for (int i = 0; i < N; ++i) { e.on[i] = act[i]->get(); for (int k = 0; k < 4; ++k) e.p[i][k] = par[i][k]->get(); }
    e.key = key->getIndex(); e.scale = scale->getIndex();
    e.lowLatency = lowLat->get(); e.inGain = inG->get(); e.outGain = outG->get();
    if (!bypass->get()) e.process(b.getWritePointer(0), b.getWritePointer(1), b.getNumSamples());
    int w = pos; for (int i = 0; i < b.getNumSamples(); i += 8) { scope[w] = b.getSample(0, i); w = (w + 1) % 512; } pos = w;
  }
  void getStateInformation(juce::MemoryBlock& m) override {
    juce::XmlElement x("TotoTune"); x.setAttribute("order", juce::String::toHexString((juce::int64) e.order.load()));
    for (auto* p : getParameters()) if (auto* r = dynamic_cast<juce::RangedAudioParameter*>(p)) x.setAttribute(r->getParameterID(), r->getValue());
    copyXmlToBinary(x, m);
  }
  void setStateInformation(const void* d, int n) override {
    if (auto x = getXmlFromBinary(d, n)) {
      if (x->hasAttribute("order")) e.order = (std::uint64_t) x->getStringAttribute("order").getHexValue64();
      for (auto* p : getParameters()) if (auto* r = dynamic_cast<juce::RangedAudioParameter*>(p))
        r->setValueNotifyingHost((float) x->getDoubleAttribute(r->getParameterID(), r->getValue()));
    }
  }
  juce::AudioProcessorEditor* createEditor() override;
  bool hasEditor() const override { return true; }
  const juce::String getName() const override { return "Toto Tune"; }
  bool acceptsMidi() const override { return false; }
  bool producesMidi() const override { return false; }
  double getTailLengthSeconds() const override { return 5; }
  int getNumPrograms() override { return 1; }
  int getCurrentProgram() override { return 0; }
  void setCurrentProgram(int) override {}
  const juce::String getProgramName(int) override { return {}; }
  void changeProgramName(int, const juce::String&) override {}
};

static void set(juce::RangedAudioParameter* p, float v) { p->beginChangeGesture(); p->setValueNotifyingHost(v); p->endChangeGesture(); }
static const juce::StringArray presetNames { "Voz limpia", "Autotune agresivo", "Trap melodico ancho", "Voz calida", "Atmosfera oscura" };
static void applyPreset(Processor& pr, int n) {
  for (int i = 0; i < N; ++i) { for (int k = 0; k < 4; ++k) set(pr.par[i][k], defaults[i][k]);
    set(pr.act[i], (i == Gate || i == Tune || i == EQ || i == Comp || i == Limit) ? 1.f : 0.f); }
  auto p = [&](int fx, int k, float v) { set(pr.par[fx][k], v); };
  auto enable = [&](int fx) { set(pr.act[fx], 1.f); };
  if (n == 0) { p(EQ,0,.72f); p(EQ,1,.58f); enable(DeEss); }
  if (n == 1) { p(Tune,0,1); p(Tune,1,0); p(Comp,1,.6f); enable(Drive); }
  if (n == 2) { p(Tune,0,.95f); enable(Double); enable(Chorus); enable(Delay); enable(Reverb); p(Reverb,2,1); }
  if (n == 3) { p(EQ,0,.3f); p(EQ,1,.62f); enable(Drive); p(Drive,0,.12f); p(Drive,1,.4f); }
  if (n == 4) { p(EQ,0,.8f); p(EQ,1,.3f); enable(Delay); p(Delay,2,.2f); enable(Reverb); p(Reverb,0,.85f); p(Reverb,1,.8f); p(Reverb,3,.4f); }
}
static int understand(juce::String t) {   // TOTO AI local: palabras clave
  t = t.toLowerCase().replace(juce::String::fromUTF8("á"), "a");
  const juce::StringArray words[5] = {{"limpi","clean","clar"}, {"autotune","agresiv","aggressive"}, {"trap","ancha","wide","melod"}, {"calid","warm"}, {"oscur","dark","atmos"}};
  for (int i : {4, 2, 3, 0, 1}) for (auto& w : words[i]) if (t.contains(w)) return i;
  return -1;
}

// Diseño propio: cadena arriba, pantalla al centro, perillas abajo. Lienzo fijo 900x560.
static const char* carSvg = R"svg(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 860 262" width="860" height="262">
<rect width="860" height="262" rx="16" fill="#1b0830"/>
<path d="M0 196H860V262H0Z" fill="#100619"/>
<path d="M20 225H190M260 243H470M560 228H820" stroke="#9b4dff" stroke-width="4"/>
<path d="M700 30h30v22h-30zM760 30h30v22h-30zM730 52h30v22h-30zM790 52h30v22h-30zM700 74h30v22h-30zM760 74h30v22h-30z" fill="#e9ddff"/>
<path d="M135 40L220 90L190 96L262 138L150 100L180 92ZM665 108L745 130L718 136L800 176L690 148L712 138Z" fill="#d58bff"/>
<path d="M190 128L178 104H250L244 120H232V140Z" fill="#7b2fd6"/>
<path d="M205 188L215 142L320 132L385 100H470L525 141L650 160L690 184L680 196H215Z" fill="#8a35e8"/>
<path d="M345 132L392 108H462L498 138Z" fill="#160c24" stroke="#d58bff" stroke-width="3"/>
<path d="M215 170L665 172L680 196H210Z" fill="#17111f"/>
<path d="M330 145L455 148L425 160L540 164L390 184L420 168L320 165Z" fill="#ffffff"/>
<circle cx="285" cy="193" r="36" fill="#08060b" stroke="#d58bff" stroke-width="4"/>
<circle cx="285" cy="193" r="15" fill="#b9b3c6"/>
<circle cx="590" cy="193" r="36" fill="#08060b" stroke="#d58bff" stroke-width="4"/>
<circle cx="590" cy="193" r="15" fill="#b9b3c6"/>
<path d="M645 165L678 180H650Z" fill="#fff6a8"/>
</svg>
)svg";

struct Panel : juce::Component, juce::Timer {
  Processor& proc; int sel = Tune;
  std::unique_ptr<juce::Drawable> car = juce::Drawable::createFromSVG(*juce::parseXML(carSvg));
  juce::TextButton chip[N], power, left { "<" }, right { ">" };
  juce::ToggleButton byp { "Bypass" };
  juce::ComboBox key, scale;
  juce::Slider knob[4]; juce::Label label[4];
  std::unique_ptr<juce::SliderParameterAttachment> att[4];
  juce::ButtonParameterAttachment bypAtt; juce::ToggleButton low { "Low latency" };
  juce::ComboBox preset; juce::TextEditor ai; juce::Slider io[2];
  std::unique_ptr<juce::ButtonParameterAttachment> lowAtt; std::unique_ptr<juce::SliderParameterAttachment> ioAtt[2];
  std::unique_ptr<juce::ComboBoxParameterAttachment> keyAtt, scAtt;

  Panel(Processor& p) : proc(p), bypAtt(*p.bypass, byp) {
    for (int s = 0; s < N; ++s) { addAndMakeVisible(chip[s]); chip[s].setBounds(20 + s * 78, 60, 74, 34);
      chip[s].onClick = [this, s] { select((int) ((proc.e.order.load() >> (4 * s)) & 15)); }; }
    for (auto* c : std::initializer_list<juce::Component*> { &power, &left, &right, &byp, &key, &scale }) addAndMakeVisible(c);
    left.setBounds(20, 104, 40, 26); right.setBounds(64, 104, 40, 26); power.setBounds(110, 104, 130, 26);
    key.setBounds(560, 104, 80, 26); scale.setBounds(646, 104, 130, 26); byp.setBounds(790, 104, 100, 26);
    key.addItemList(p.key->choices, 1); scale.addItemList(p.scale->choices, 1);
    keyAtt = std::make_unique<juce::ComboBoxParameterAttachment>(*p.key, key);
    scAtt = std::make_unique<juce::ComboBoxParameterAttachment>(*p.scale, scale);
    left.onClick = [this] { shift(-1); }; right.onClick = [this] { shift(1); };
    power.onClick = [this] { auto* a = proc.act[sel]; a->beginChangeGesture(); *a = !a->get(); a->endChangeGesture(); };
    for (int k = 0; k < 4; ++k) {
      addAndMakeVisible(knob[k]); addAndMakeVisible(label[k]);
      knob[k].setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
      knob[k].setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 18);
      knob[k].setBounds(90 + k * 210, 420, 100, 108); label[k].setBounds(60 + k * 210, 530, 160, 20);
      label[k].setJustificationType(juce::Justification::centred);
    }
    addAndMakeVisible(preset); preset.setBounds(20, 564, 210, 28); preset.addItemList(presetNames, 1); preset.setTextWhenNothingSelected("Presets");
    preset.onChange = [this] { if (preset.getSelectedItemIndex() >= 0) applyPreset(proc, preset.getSelectedItemIndex()); };
    addAndMakeVisible(ai); ai.setBounds(245, 564, 490, 28);
    ai.setTextToShowWhenEmpty("TOTO AI: escribe \"voz calida\" o \"autotune agresivo\" y pulsa Enter", juce::Colours::grey);
    ai.onReturnKey = [this] { int n = understand(ai.getText()); ai.clear();
      if (n >= 0) preset.setSelectedItemIndex(n); else ai.setTextToShowWhenEmpty("No entendi. Prueba: limpia, autotune, trap, calida, oscura", juce::Colours::orange); ai.repaint(); };
    addAndMakeVisible(low); low.setBounds(750, 564, 130, 28); lowAtt = std::make_unique<juce::ButtonParameterAttachment>(*p.lowLat, low);
    for (int i = 0; i < 2; ++i) { addAndMakeVisible(io[i]); io[i].setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
      io[i].setTextBoxStyle(juce::Slider::TextBoxBelow, false, 60, 18); io[i].setBounds(i ? 822 : 14, 436, 64, 84);
      ioAtt[i] = std::make_unique<juce::SliderParameterAttachment>(i ? *p.outG : *p.inG, io[i]); }
    setSize(900, 610); select(Tune); startTimerHz(30);
  }
  int slotOf(int fx) const { for (int s = 0; s < N; ++s) if ((int) ((proc.e.order.load() >> (4 * s)) & 15) == fx) return s; return 0; }
  void shift(int d) { proc.e.move(slotOf(sel), d); }
  void select(int fx) {
    sel = fx;
    for (int k = 0; k < 4; ++k) {
      att[k].reset(); att[k] = std::make_unique<juce::SliderParameterAttachment>(*proc.par[fx][k], knob[k]);
      knob[k].setDoubleClickReturnValue(true, defaults[fx][k]); knob[k].setNumDecimalPlacesToDisplay(2);
      label[k].setText(juce::String::fromUTF8(knobs[fx][k]), juce::dontSendNotification);
    }
  }
  void timerCallback() override {
    for (int s = 0; s < N; ++s) { int fx = (int) ((proc.e.order.load() >> (4 * s)) & 15);
      chip[s].setButtonText(names[fx]);
      chip[s].setColour(juce::TextButton::buttonColourId, fx == sel ? juce::Colour(0xff9b4dff) : juce::Colour(proc.act[fx]->get() ? 0xff3b2363 : 0xff222228)); }
    power.setButtonText(juce::String(names[sel]) + (proc.act[sel]->get() ? ": ON" : ": OFF"));
    anim += 1.f / 30;
    repaint();
  }
  float anim = 0;
  // Mascota propia: prototipo de carreras morado y negro
  void drawIdle(juce::Graphics& g) {
    juce::Graphics::ScopedSaveState save(g);
    g.reduceClipRegion(20, 144, 860, 262);
    for (int r = 0; r < 3; ++r) for (int c = 0; c < 45; ++c) {
      g.setColour((r + c) % 2 ? juce::Colours::white.withAlpha(.35f) : juce::Colours::black);
      g.fillRect(20.f + c * 20 - std::fmod(anim * 120, 40.f), 372.f + r * 12, 20.f, 12.f); }
    g.setColour(juce::Colour(0x88c77dff));
    for (int i = 0; i < 6; ++i) { float x = 880 - std::fmod(anim * 500 + i * 173, 900.f); g.fillRect(x, 235.f + i * 22, 70.f, 2.f); }
    float y = 290 + 2 * std::sin(anim * 14);
    auto shape = [&](std::initializer_list<juce::Point<float>> pts, juce::Colour col) {
      juce::Path path; bool first = true;
      for (auto q : pts) { if (first) path.startNewSubPath(q.x, q.y + y); else path.lineTo(q.x, q.y + y); first = false; }
      path.closeSubPath(); g.setColour(col); g.fillPath(path); };
    juce::Colour violet(0xff8b2fe0), black(0xff0c0a10), neon(0xffe3a6ff);
    shape({{285,0},{330,0},{330,12},{305,12},{318,50},{302,50}}, black);                      // alerón
    shape({{295,45},{390,30},{520,32},{625,55},{640,72},{295,72}}, violet);                   // carrocería
    shape({{385,31},{425,5},{480,5},{525,33}}, black);                                        // cabina
    shape({{295,72},{640,72},{655,80},{295,80}}, black);                                      // splitter
    shape({{455,38},{420,58},{445,58},{428,76},{488,50},{462,50},{480,38}}, neon);            // rayo
    for (float x : {355.f, 575.f}) {
      g.setColour(black); g.fillEllipse(x - 30, y + 45, 60, 60);
      g.setColour(neon); g.drawEllipse(x - 18, y + 57, 36, 36, 3);
      for (int i = 0; i < 3; ++i) { float a = anim * 12 + i * 2.0944f;
        g.drawLine(x, y + 75, x + 17 * std::cos(a), y + 75 + 17 * std::sin(a), 3); } }
    g.setColour(juce::Colours::white); g.setFont(juce::Font(juce::FontOptions(34.f, juce::Font::bold | juce::Font::italic)));
    g.drawText("TOTO TUNE", 20, 188, 860, 40, juce::Justification::centred);
  }
  void paint(juce::Graphics& g) override {
    g.fillAll(juce::Colour(0xff121016));
    g.setColour(juce::Colour(0xffd58bff)); g.setFont(juce::Font(juce::FontOptions(30.f, juce::Font::bold | juce::Font::italic)));
    g.drawText("TOTO TUNE", 20, 12, 300, 36, juce::Justification::centredLeft);
    juce::Rectangle<float> view(20, 144, 860, 262);
    g.setGradientFill({juce::Colour(0xff3a1263), 0, 144, juce::Colour(0xff14051f), 0, 406, false}); g.fillRoundedRectangle(view, 16);
    float level = 0; for (float v : proc.scope) level = juce::jmax(level, std::abs(v));
    if (level < .002f && car != nullptr) {                 // auto animado cuando no hay audio
      float bob = 2.f * (float) std::sin(juce::Time::getMillisecondCounterHiRes() * .005);
      car->drawWithin(g, view.translated(0, bob), juce::RectanglePlacement::centred, 1.f);
    }
    float level = 0; for (float v : proc.scope) level = std::max(level, std::abs(v));
    if (level < .005f) g.drawImage(juce::ImageCache::getFromMemory(BinaryData::car_png, BinaryData::car_pngSize), view.reduced(20, 8), juce::RectanglePlacement::centred);
    juce::Path w; int start = proc.pos;
    for (int i = 0; i < 512; ++i) { float x = 30 + i * 840.f / 511, y = 275 - juce::jlimit(-1.f, 1.f, proc.scope[(start + i) % 512]) * 120;
      if (i == 0) w.startNewSubPath(x, y); else w.lineTo(x, y); }
    float level = 0; for (float v : proc.scope) level = std::max(level, std::fabs(v));
    if (level < .005f) drawIdle(g);
    else { g.setColour(juce::Colour(0xffc77dff)); g.strokePath(w, juce::PathStrokeType(2.f)); }
    auto val = [this](int k) { return proc.par[sel][k]->get(); };
    if (sel == EQ) { juce::Path c; float A = std::pow(10.f, (val(1) - .5f) * 36 / 40), Q = .3f + 8 * val(2) * val(2), f0 = 40 * std::pow(400.f, val(0));
      for (int i = 0; i <= 200; ++i) { float f = 20 * std::pow(1000.f, i / 200.f), r = f / f0, re = (1 - r * r) * (1 - r * r);
        float db = 10 * std::log10((re + std::pow(r * A / Q, 2.f)) / (re + std::pow(r / (Q * A), 2.f)));
        float x = 30 + i * 4.2f, y = 275 - db * 6; if (i == 0) c.startNewSubPath(x, y); else c.lineTo(x, y); }
      g.setColour(juce::Colours::white); g.strokePath(c, juce::PathStrokeType(3.f)); }
    if (sel == Delay) for (int i = 1; i <= 8; ++i) { float x = 30 + i * (.02f + .98f * val(0)) * 100, h = 100 * std::pow(.9f * val(1), (float) i - 1);
      g.setColour(juce::Colours::white.withAlpha(.7f)); g.fillRect(x, 395 - h, 8.f, h); }
    if (sel == Reverb) { juce::Path c; c.startNewSubPath(30, 395); for (int i = 0; i <= 200; ++i) c.lineTo(30 + i * 4.2f, 395 - 180 * std::exp(-i / (8 + 90 * val(0)))); c.lineTo(870, 395);
      g.setColour(juce::Colour(0x66ff9cff)); g.fillPath(c); }
    for (int i = 0; i < 2; ++i) { float v = juce::jlimit(0.f, 1.f, (juce::Decibels::gainToDecibels(i ? proc.e.outPeak.load() : proc.e.inPeak.load()) + 60) / 60);
      g.setColour(v > .98f ? juce::Colours::red : juce::Colour(0xffd58bff)); g.fillRoundedRectangle(i ? 866.f : 28.f, 400 - v * 240, 6.f, v * 240, 3.f);
      g.setColour(juce::Colours::white); g.setFont(13.f); g.drawText(i ? "OUT" : "IN", i ? 822 : 14, 520, 64, 18, juce::Justification::centred); }
    g.setColour(juce::Colour(0xffc77dff)); juce::Path bolt; bolt.addTriangle(262, 12, 244, 34, 260, 30); bolt.addTriangle(256, 26, 272, 22, 250, 50); g.fillPath(bolt);
    juce::String info = names[sel];
    if (sel == Gate || sel == Limit) info << "  |  reduccion " << juce::String(juce::Decibels::gainToDecibels((sel == Gate ? proc.e.gateRed : proc.e.limRed).load()), 1) << " dB";
    if (sel == Tune) info << "  |  nota detectada " << juce::String(proc.e.detectedHz.load(), 1) << " Hz  ->  objetivo " << juce::String(proc.e.targetHz.load(), 1) << " Hz";
    if (sel == Comp) info << "  |  reduccion " << juce::String(juce::Decibels::gainToDecibels(proc.e.reduction.load()), 1) << " dB";
    g.setColour(juce::Colours::white); g.setFont(juce::Font(juce::FontOptions(16.f))); g.drawText(info, 36, 154, 820, 24, juce::Justification::centredLeft);
  }
};

struct Editor : juce::AudioProcessorEditor {
  Panel panel;
  Editor(Processor& p) : AudioProcessorEditor(p), panel(p) {
    addAndMakeVisible(panel); setResizable(true, true); setResizeLimits(630, 427, 1800, 1220);
    getConstrainer()->setFixedAspectRatio(900.0 / 610); setSize(900, 610);
  }
  void resized() override { panel.setTransform(juce::AffineTransform::scale(getWidth() / 900.f)); }
};
juce::AudioProcessorEditor* Processor::createEditor() { return new Editor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Processor(); }
