// JTrace's panel: a big XY scope showing exactly what the output draws on an oscilloscope (left is
// X, right is Y), the picture and beam controls beside it, the envelope and output below, and a
// keyboard, on a 960 x 894 design grid scaled to the window.

#include "editor.h"

#include <jclap/ui/design_frame.h>
#include <jclap/ui/dropdown.h>
#include <jclap/ui/envelope.h>
#include <jclap/ui/keyboard.h>
#include <jclap/ui/knob.h>
#include <jclap/ui/octave_shift.h>
#include <jclap/ui/paint.h>
#include <jclap/ui/param_bindings.h>
#include <jclap/ui/preset_bar.h>
#include <jclap/ui/section.h>
#include <jclap/ui/segmented.h>
#include <jclap/ui/slider.h>
#include <jclap/ui/tooltip.h>
#include <jclap/ui/update_notice.h>

#include <algorithm>
#include <bitset>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "params.h"
#include "presets.h"
#include "shapes.h"

namespace jtrace {
namespace {

namespace ui = jclap::ui;

constexpr float kDesignWidth = 960.0f;
constexpr float kDesignHeight = 894.0f;
constexpr float kHeaderHeight = 56.0f;
// About 85 ms at 48 kHz: what a scope's phosphor still shows.
constexpr int kScopePairs = 4096;

// Phosphor green for the picture, amber for the beam, violet for the envelope, blue for the output.
constexpr unsigned kGreen = 0xff78ff96;
constexpr unsigned kAmber = 0xfff2b450;
constexpr unsigned kViolet = 0xffbb8fec;
constexpr unsigned kBlue = 0xff9fc3ee;

std::string text(clap_id id, double value) {
   char buffer[32];
   formatParam(id, value, buffer, sizeof(buffer));
   return buffer;
}

ui::ValueRange rangeOf(clap_id id, double step = 0.0, bool bipolar = false) {
   return {kParams[id].min, kParams[id].max, kParams[id].defaultValue, step, bipolar,
           (kParams[id].flags & CLAP_PARAM_IS_STEPPED) != 0};
}

// An XY oscilloscope: the output's X and Y joined point to point, as a beam draws them. Like a real
// scope's phosphor, a line is as bright as the beam lingers on it, so a fast jump between strokes is
// faint, and older points fade.
class XYScope : public visage::Frame {
public:
   XYScope() { setIgnoresMouseEvents(true, false); }

   void setFrames(const std::vector<float> &xy) {
      if (xy == xy_)
         return;
      xy_ = xy;
      redraw();
   }

   void draw(visage::Canvas &canvas) override {
      const float w = width(), h = height(), r = std::min(w, h) * 0.02f;
      canvas.setColor(0xff070d09);
      canvas.roundedRectangle(0, 0, w, h, r);
      // A ten-by-ten graticule, the centre lines brighter.
      for (int i = 1; i < 10; ++i) {
         canvas.setColor(i == 5 ? 0xff20382a : 0xff14241a);
         canvas.fill(w * i / 10.0f, 0, 1.0f, h);
         canvas.fill(0, h * i / 10.0f, w, 1.0f);
      }
      const size_t n = xy_.size() / 2;
      if (n < 2)
         return;
      const float half = std::min(w, h) * 0.5f - 2.0f, cx = w * 0.5f, cy = h * 0.5f;
      const visage::Color glow(kGreen), core(0xffd8ffe0);
      const float unit = std::max(1.0f, half / 220.0f);
      // Brightness goes as dwell: a line is as bright as the beam is slow over it, measured against
      // the beam's typical speed (as if the scope's intensity were set for the picture), so the lines
      // drawn show evenly and a jump, crossed in a sample, is faint.
      std::vector<float> lengths;
      lengths.reserve(n);
      for (size_t i = 1; i < n; ++i)
         lengths.push_back(std::hypot(xy_[2 * i] - xy_[2 * i - 2], xy_[2 * i + 1] - xy_[2 * i - 1]) * half);
      std::vector<float> sorted = lengths;
      std::nth_element(sorted.begin(), sorted.begin() + sorted.size() / 2, sorted.end());
      const float typical = std::max(sorted[sorted.size() / 2], 2.5f * unit);
      for (int pass = 0; pass < 2; ++pass) {
         const float thickness = pass == 0 ? 5.0f * unit : 1.2f * unit;
         for (size_t i = 1; i < n; ++i) {
            const float x0 = cx + xy_[2 * i - 2] * half, y0 = cy - xy_[2 * i - 1] * half;
            const float x1 = cx + xy_[2 * i] * half, y1 = cy - xy_[2 * i + 1] * half;
            const float dwell = std::min(1.0f, 1.5f * typical / std::max(lengths[i - 1], 0.25f));
            const float age = 0.25f + 0.75f * float(i) / float(n);
            const float a = dwell * age * (pass == 0 ? 0.10f : 0.85f);
            if (a < 0.02f)
               continue;
            canvas.setColor(ui::steady((pass == 0 ? glow : core).withAlpha(a)));
            canvas.segment(x0, y0, x1, y1, thickness, true);
         }
      }
   }

private:
   std::vector<float> xy_;
};

class Panel : public ui::DesignFrame, public visage::EventTimer {
public:
   explicit Panel(EditorHost &host) : DesignFrame(kDesignWidth, kDesignHeight), host_(host), bindings_(host) {
      add<ui::UpdateNotice>({200, 15, 164, 26});
      tips_.add(add<ui::HoverArea>({12, 8, 180, 40}), "JTrace version " JCLAP_PLUGIN_VERSION);
      auto &presets = add<ui::PresetBar>({560, 14, 388, 28}, factoryPresets(), kPresetFormat, host_);
      presets.setAccent(kGreen);
      presets.defaults = defaultValues();
      presets.currentName = [this] { return host_.presetName(); };
      presets.setCurrentName = [this](const std::string &n) { host_.setPresetName(n); };
      buildScope();
      buildPicture();
      buildBeam();
      buildEnvelope();
      buildOutput();
      buildScopeOut();
      buildKeyboard();
      startTimer(30);
   }
   ~Panel() override { keyboard_->releaseNote(); }

   void timerCallback() override {
      host_.voices(voices_);
      std::bitset<128> held;
      for (const EditorHost::Voice &v : voices_)
         held.set(v.note);
      for (int n = 0; n < 128; ++n)
         keyboard_->setNoteOn(n, held[n]);
      host_.envelopes(envStates_);
      std::vector<ui::EnvelopeEditor::Playhead> heads;
      for (const EditorHost::EnvState &e : envStates_)
         heads.push_back({static_cast<ui::EnvelopeEditor::Stage>(e.stage), e.level, e.releaseFrom});
      envelope_->setPlayheads(std::move(heads));
      host_.readScope(scopeFrames_.data(), kScopePairs);
      scope_->setFrames(scopeFrames_);
      // Which parts of a scene are being drawn, under the scope.
      host_.drawing(places_);
      std::string caption;
      const int shape = std::clamp(static_cast<int>(host_.paramValue(kShape) + 0.5), 0, kShapeCount - 1);
      const Figure &fig = figures()[shape];
      if (fig.scene && !places_.empty()) {
         std::sort(places_.begin(), places_.end());
         places_.erase(std::unique(places_.begin(), places_.end(),
                                   [&](int a, int b) { return a % fig.parts.size() == b % fig.parts.size(); }),
                       places_.end());
         // MONO draws a scene whole whatever is held.
         const bool mono = static_cast<int>(host_.paramValue(kPoly) + 0.5) == 2;
         if (mono || places_.size() >= fig.parts.size())
            caption = "the whole scene, " + std::to_string(fig.parts.size()) + " parts";
         else
            for (int p : places_)
               caption += (caption.empty() ? "" : ", ") + fig.parts[p % fig.parts.size()].name;
      } else if (!places_.empty()) {
         caption = std::to_string(places_.size()) + (places_.size() == 1 ? " note" : " notes");
      }
      if (caption != drawingText_) {
         drawingText_ = caption;
         drawingLabel_->setText(caption.empty() ? std::string("Play a note to draw") : "Drawing: " + caption);
      }
      // The beam's workload, beside the scope-out controls.
      const EditorHost::Trace trace = host_.trace();
      char line[96];
      if (trace.samples > 0.0f)
         std::snprintf(line, sizeof line, "%.0f samples a trace, %d jumps", trace.samples, trace.jumps);
      else
         std::snprintf(line, sizeof line, "Beam idle");
      if (traceText_ != line)
         traceLabel_->setText(traceText_ = line);
      if (trace.refreshHz > 0.0f)
         std::snprintf(line, sizeof line, "Redrawn %.0f times a second%s", trace.refreshHz,
                       trace.refreshHz < 40.0f ? " (flickers)" : "");
      else
         line[0] = 0;
      if (refreshText_ != line)
         refreshLabel_->setText(refreshText_ = line);
   }

   void draw(visage::Canvas &canvas) override {
      const ui::Theme &t = ui::defaultTheme();
      const float s = scale();
      canvas.setColor(t.background);
      canvas.fill(0, 0, width(), height());
      canvas.setColor(t.headerBar);
      canvas.fill(0, 0, width(), kHeaderHeight * s);
      // The logo: a Lissajous figure, 1:2.
      canvas.setColor(kGreen);
      constexpr int kSteps = 48;
      for (int i = 0; i < kSteps; ++i) {
         const double a0 = kTwoPi * i / kSteps, a1 = kTwoPi * (i + 1) / kSteps;
         canvas.segment((30 + 13 * std::sin(a0 + 0.7)) * s, (28 - 13 * std::sin(2 * a0)) * s,
                        (30 + 13 * std::sin(a1 + 0.7)) * s, (28 - 13 * std::sin(2 * a1)) * s, 2.2f * s, true);
      }
      canvas.text("J", ui::font(26 * s), visage::Font::kLeft, 54 * s, 8 * s, 20 * s, 40 * s);
      canvas.setColor(t.text);
      canvas.text("Trace", ui::font(26 * s), visage::Font::kLeft, 70 * s, 8 * s, 100 * s, 40 * s);
   }

private:
   ui::Knob &knob(clap_id id, const char *label, unsigned accent, ui::Rect cell, bool bipolar = false) {
      const double step = (kParams[id].flags & CLAP_PARAM_IS_STEPPED) ? 1.0 : 0.0;
      auto &k = add<ui::Knob>(cell, rangeOf(id, step, bipolar));
      k.setLabel(label);
      k.setAccent(accent);
      k.valueText = [id](double v) { return text(id, v); };
      k.parseText = [id](const std::string &t, double &v) { return parseParam(id, t.c_str(), v); };
      bindings_.bind(k, id);
      return k;
   }

   ui::SegmentedSwitch &segments(clap_id id, const char *label, std::vector<std::string> names, unsigned accent,
                                 ui::Rect bounds) {
      add<ui::Label>({bounds.x, bounds.y - 18, bounds.w, 16}, label, accent, visage::Font::kLeft);
      auto &s = add<ui::SegmentedSwitch>(bounds, std::move(names));
      s.setAccent(accent);
      bindings_.bind(s, id);
      return s;
   }

   void buildScope() {
      add<ui::Section>({12, 68, 456, 456}, "SCOPE   L = X   R = Y");
      scope_ = &add<XYScope>({24, 92, 432, 404});
      drawingLabel_ = &add<ui::Label>({24, 500, 432, 18}, "Play a note to draw", kGreen, visage::Font::kLeft);
   }

   void buildPicture() {
      add<ui::Section>({480, 68, 468, 212}, "PICTURE");
      add<ui::Label>({492, 92, 200, 16}, "SHAPE", kGreen, visage::Font::kLeft);
      std::vector<std::string> names(kShapeNames, kShapeNames + kShapeCount);
      auto &shape = add<ui::Dropdown>({492, 110, 208, 26}, names);
      shape.setAccent(kGreen);
      shape.setGroups({{"Flat", 6}, {"Solids", kFirstScene - 6}, {"Scenes", kCalibrate - kFirstScene}, {"Tools", 1}});
      bindings_.bind(shape, kShape);
      tips_.add(shape, "The picture. Every note draws its own copy of a figure, or in a scene its own part.");
      tips_.add(segments(kAnimate, "ANIMATE", {"MORPH", "STEP", "FREEZE"}, kGreen, {716, 110, 220, 26}),
                "How the picture moves through its frames: gliding, jumping, or held.");
      const auto cells = ui::row({492, 146, 444, 126}, 4);
      tips_.add(knob(kRate, "RATE", kGreen, cells[0]), "Frames a second.");
      tips_.add(knob(kMotion, "MOTION", kGreen, cells[1]),
                "How fast each part moves on its own: turning, swinging, falling.");
      tips_.add(knob(kSpin, "SPIN", kGreen, cells[2], true), "Extra turns a second about the vertical.");
      tips_.add(knob(kRoll, "ROLL", kGreen, cells[3], true), "Extra turns a second about the screen's centre.");
   }

   void buildBeam() {
      add<ui::Section>({480, 292, 468, 232}, "BEAM");
      tips_.add(segments(kPoly, "POLY", {"SHARE", "SUM", "MONO"}, kAmber, {492, 330, 216, 26}),
                "SHARE: notes take turns on the beam, so each draws its own picture on a real scope. SUM: "
                "they add, for the oscilloscope-music sound. MONO: one trace at the newest note's pitch "
                "draws every note's picture, so the tune is the one pitch heard and the held notes choose "
                "what's drawn.");
      tips_.add(segments(kRestart, "RESTART", {"FREE", "NOTE"}, kAmber, {720, 330, 102, 26}),
                "FREE: every note follows one running clock. NOTE: each note's picture starts from the "
                "beginning.");
      tips_.add(segments(kPick, "PICK", {"ORDER", "KEY"}, kAmber, {834, 330, 102, 26}),
                "Which part of a scene a note draws: the next one free, or by key (C to G pick the parts).");
      const auto cells = ui::row({492, 368, 444, 148}, 6);
      tips_.add(knob(kSize, "SIZE", kAmber, cells[0]), "How big the picture is.");
      tips_.add(knob(kDraw, "DRAW", kAmber, cells[1]), "How much of each trace is drawn.");
      tips_.add(knob(kSpread, "SPREAD", kAmber, cells[2]),
                "How far apart each note's copy of a figure sits (not for scenes).");
      tips_.add(knob(kPerspective, "PERSP", kAmber, cells[3]), "Depth for the solids: near is bigger.");
      tips_.add(knob(kFocus, "FOCUS", kAmber, cells[4]),
                "Softens the beam (and the sound): rounds the corners. Off at the top.");
      tips_.add(knob(kSlice, "SLICE", kAmber, cells[5]),
                "With SHARE, how long each note keeps the beam before the next. Shorter flickers less.");
   }

   void buildEnvelope() {
      add<ui::Section>({12, 536, 456, 150}, "ENVELOPE");
      envelope_ = &add<ui::EnvelopeEditor>({24, 562, 320, 116}, rangeOf(kAttack, 1.0), rangeOf(kDecay, 1.0),
                                           rangeOf(kSustain, 0.01), rangeOf(kRelease, 1.0));
      envelope_->setAccent(kViolet);
      for (int stage = 0; stage < ui::EnvelopeEditor::kStageCount; ++stage) {
         const clap_id p = kAttack + stage;
         envelope_->stage(static_cast<ui::EnvelopeEditor::Stage>(stage)).valueText = [p](double v) {
            return text(p, v);
         };
      }
      bindings_.bind(*envelope_, kAttack, kDecay, kSustain, kRelease);
      tips_.add(knob(kEnvToDraw, "ENV>DRAW", kViolet, {354, 562, 104, 116}),
                "At 0 the envelope sets each note's size. At 100% it sets how much is drawn instead, so "
                "the picture sketches itself in.");
   }

   void buildOutput() {
      add<ui::Section>({480, 536, 468, 150}, "OUTPUT");
      const auto cells = ui::row({492, 562, 444, 116}, 7);
      tips_.add(knob(kLevel, "LEVEL", kBlue, cells[0]), "The output level: the whole picture's size on a scope.");
      tips_.add(knob(kVelocity, "VELOCITY", kBlue, cells[1]), "How much velocity sets each note's size.");
      tips_.add(knob(kPressureAmount, "PRESSURE", kBlue, cells[2]), "How much MPE pressure grows the note's picture.");
      tips_.add(knob(kTimbreAmount, "TIMBRE", kBlue, cells[3]),
                "How far MPE timbre (slide, CC 74) moves through the frames.");
      tips_.add(knob(kOctave, "OCTAVE", kBlue, cells[4], true), "Lower notes trace more slowly and draw finer.");
      knob(kTune, "TUNE", kBlue, cells[5], true);
      knob(kBendRange, "BEND", kBlue, cells[6]);
   }

   // For a real scope: how the output is wired, and how hard the beam is working.
   void buildScopeOut() {
      add<ui::Section>({12, 698, 936, 80}, "SCOPE OUT");
      tips_.add(segments(kCoupling, "COUPLING", {"DC", "AC"}, kBlue, {24, 740, 120, 26}),
                "DC: X and Y go out as drawn, for a DC-coupled interface. AC: the picture is kept centred, "
                "as an AC-coupled output (most audio interfaces) would anyway, so nothing drifts.");
      tips_.add(segments(kFlipX, "FLIP X", {"OFF", "ON"}, kBlue, {156, 740, 96, 26}),
                "Mirrors left and right, for a scope or interface that inverts a channel.");
      tips_.add(segments(kFlipY, "FLIP Y", {"OFF", "ON"}, kBlue, {264, 740, 96, 26}),
                "Mirrors up and down.");
      tips_.add(segments(kSwap, "SWAP", {"OFF", "ON"}, kBlue, {372, 740, 96, 26}),
                "Swaps X and Y, for leads the other way round.");
      auto &blank = add<ui::Slider>({484, 722, 200, 48}, ui::Slider::Orientation::Horizontal, rangeOf(kBlank, 0.1));
      blank.setLabel("BLANK");
      blank.setAccent(kBlue);
      blank.valueText = [](double v) { return text(kBlank, v); };
      blank.parseText = [](const std::string &t, double &v) { return parseParam(kBlank, t.c_str(), v); };
      bindings_.bind(blank, kBlank);
      tips_.add(blank, "Samples the beam spends crossing each jump between lines. 0 jumps at once: the faintest "
                       "retrace on an analog scope. A little (1 or 2) tames the ringing at the far end.");
      traceLabel_ = &add<ui::Label>({700, 722, 236, 18}, "", kBlue, visage::Font::kLeft);
      refreshLabel_ = &add<ui::Label>({700, 744, 236, 18}, "", kBlue, visage::Font::kLeft);
      tips_.add(*refreshLabel_, "How often each picture is redrawn. Below about 40 Hz an analog scope's phosphor "
                                "fades between visits and it flickers: play fewer notes, or higher.");
   }

   void buildKeyboard() {
      keyboard_ = &add<ui::PianoKeyboard>({12, 786, 936, 96}, 36, 96);
      keyboard_->onNoteOn = [this](int note, float velocity) { host_.noteOn(note, velocity); };
      keyboard_->onNoteOff = [this](int note) { host_.noteOff(note); };
      keyboard_->shiftOctaves(host_.playOctave);
   }

   EditorHost &host_;
   ui::ParamBindings bindings_;
   ui::Tooltips tips_;
   XYScope *scope_ = nullptr;
   ui::Label *drawingLabel_ = nullptr;
   ui::Label *traceLabel_ = nullptr, *refreshLabel_ = nullptr;
   std::string traceText_ = "-", refreshText_ = "-";
   ui::PianoKeyboard *keyboard_ = nullptr;
   ui::EnvelopeEditor *envelope_ = nullptr;
   std::vector<EditorHost::EnvState> envStates_;
   std::vector<EditorHost::Voice> voices_;
   std::vector<int> places_;
   std::string drawingText_ = "-";
   std::vector<float> scopeFrames_ = std::vector<float>(kScopePairs * 2);
};

} // namespace

std::unique_ptr<ui::Window> createEditor(EditorHost &host) {
   return std::make_unique<ui::Window>(std::make_unique<Panel>(host),
                                       ui::WindowOptions{static_cast<int>(kDesignWidth), static_cast<int>(kDesignHeight)});
}

bool renderScreenshot(EditorHost &host, int width, int height, const char *pngPath) {
   Panel panel(host);
   panel.timerCallback();
   return ui::renderToPng(panel, width, height, pngPath);
}

} // namespace jtrace
