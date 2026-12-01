#pragma once

// One JTrace voice: a note drawing its own copy of the figure (or, in a scene, its own part of it).
// The note's pitch is how many times a second the beam goes round the picture; the envelope is its
// size, or how much of it is drawn.
//
// Each sample the plugin calls step() on every voice, which moves the envelope and the beam along,
// then point() on the ones whose picture goes out (one at a time when the voices share the beam, all
// of them when they sum).

#include <jclap/dsp/envelope.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "params.h"
#include "shapes.h"

namespace jtrace {

struct VoiceSettings {
   int shape = 0;
   int animate = 0;      // 0 morph, 1 step, 2 freeze
   double rateHz = 0.5;  // frames a second
   bool restartOnNote = false;
   bool pickByKey = false;
   PlaceSettings place;
   double draw = 1.0, envToDraw = 0.0;
   double focus = 1.0; // 0..1, 1 off
   double attack = 0.03, decay = 0.4, sustain = 1.0, release = 0.4; // seconds, level
   double pressureAmount = 0.3, timbreAmount = 0.5;
   double blank = 0.0; // samples the beam spends crossing each jump
};

// The settings a voice hears, from `value(id)`: a param's value as that voice hears it (the plugin
// adds its modulation; the MCP server's preview just reads a preset).
template <typename Value>
VoiceSettings settingsFrom(Value value) {
   const auto choice = [&](clap_id id) { return static_cast<int>(value(id) + 0.5); };
   VoiceSettings vs;
   vs.shape = choice(kShape);
   vs.animate = choice(kAnimate);
   vs.rateHz = rateHz(value(kRate));
   vs.restartOnNote = choice(kRestart) == 1;
   vs.pickByKey = choice(kPick) == 1;
   vs.place.motion = static_cast<float>(value(kMotion));
   vs.place.spinY = static_cast<float>(value(kSpin));
   vs.place.spinZ = static_cast<float>(value(kRoll));
   vs.place.size = static_cast<float>(value(kSize));
   vs.place.spread = static_cast<float>(value(kSpread));
   vs.place.perspective = static_cast<float>(value(kPerspective));
   vs.draw = value(kDraw);
   vs.envToDraw = value(kEnvToDraw);
   vs.focus = value(kFocus);
   vs.attack = value(kAttack) / 1000.0;
   vs.decay = value(kDecay) / 1000.0;
   vs.sustain = value(kSustain);
   vs.release = value(kRelease) / 1000.0;
   vs.pressureAmount = value(kPressureAmount);
   vs.timbreAmount = value(kTimbreAmount);
   vs.blank = value(kBlank);
   return vs;
}

// Who has the beam when notes SHARE it: one note at a time keeps it for a slice, then until its
// trace comes round to the start (so every slice is whole traces, not a torn piece), then hands it
// to the next sounding note. A scope's persistence shows them all.
class BeamShare {
public:
   // The longest a note keeps the beam past its slice, waiting to finish a trace (a low note's trace
   // is long), before it hands over anyway.
   static constexpr double kOverrunSeconds = 0.03;

   void reset() {
      beam_ = -1;
      held_ = 0;
   }
   void setSlice(double seconds, double sampleRate) {
      slice_ = static_cast<uint32_t>(std::max(1.0, seconds * sampleRate));
      overrun_ = static_cast<uint32_t>(kOverrunSeconds * sampleRate);
   }
   // Which voice draws this sample: `active[v]` and `wrapped[v]` (its trace just came round) for each
   // of `count` voices. Calls enterBeam() on a voice taking over. -1 when none sounds.
   template <typename Voices>
   int next(Voices &voices, const bool *active, const bool *wrapped, int count) {
      const bool own = beam_ >= 0 && active[beam_];
      const bool done = own && held_ >= slice_ && (wrapped[beam_] || held_ >= slice_ + overrun_);
      if (!own || done) {
         const int from = beam_ < 0 ? count - 1 : beam_;
         int pick = -1;
         for (int k = 1; k <= count && pick < 0; ++k) {
            const int v = (from + k) % count;
            if (active[v])
               pick = v;
         }
         if (pick >= 0 && pick != beam_)
            voices[pick].enterBeam();
         beam_ = pick;
         held_ = 0;
      }
      if (beam_ >= 0)
         ++held_;
      return beam_;
   }

private:
   int beam_ = -1;
   uint32_t held_ = 0, slice_ = 144, overrun_ = 1440;
};

// The beam's place for one sample: the average of the path over the stretch the sample covers (the
// `width` of phase up to `phase`), not just the point at its end. A fast trace has few samples, and
// point samples land on different spots of each corner every time round (the pitch rarely divides
// the sample rate), so corners shimmer and bend; averaged, every trace is drawn alike.
template <typename Picture>
void boxPoint(const Picture &picture, double phase, double width, float &x, float &y) {
   constexpr int kTaps = 4;
   float sx = 0.0f, sy = 0.0f;
   for (int k = 0; k < kTaps; ++k) {
      double p = phase - width * (k + 0.5) / kTaps;
      if (p < 0.0)
         p += 1.0;
      float px, py;
      picture.rawPoint(p, px, py);
      sx += px;
      sy += py;
   }
   x = sx / kTaps;
   y = sy / kTaps;
}

// MONO: one trace at the lead note's pitch draws every sounding note's picture, one after another
// along the trace, each given time by its length so the beam keeps one speed. The output repeats
// exactly at the lead's pitch, so that is the one note heard, and every note's picture shows.
// Unsmoothed (see Focus). Returns the voice drawing, or -1.
template <typename Voices>
int monoPoint(Voices &voices, const bool *active, int count, int lead, float &x, float &y) {
   x = y = 0.0f;
   if (lead < 0 || !active[lead])
      return -1;
   float total = 0.0f;
   for (int v = 0; v < count; ++v)
      if (active[v])
         total += voices[v].pathLength();
   if (total <= 0.0f)
      return -1;
   float target = float(voices[lead].phase()) * total;
   for (int v = 0; v < count; ++v) {
      if (!active[v])
         continue;
      const float len = voices[v].pathLength();
      if (len <= 0.0f)
         continue;
      if (target < len) {
         // Averaged over the sample's stretch of the whole trace, as boxPoint does.
         const float width = float(voices[lead].increment()) * total / len;
         boxPoint(voices[v], target / len, std::min(width, 1.0f), x, y);
         return v;
      }
      target -= len;
   }
   return -1;
}

// FOCUS for a beam made from several voices' pictures: a one-pole low pass on X and Y.
struct Focus {
   float x = 0.0f, y = 0.0f;
   void process(float smoothing, float &px, float &py) {
      if (smoothing >= 1.0f) {
         x = px;
         y = py;
      } else {
         x += smoothing * (px - x);
         y += smoothing * (py - y);
      }
      px = x;
      py = y;
   }
};

// What happens to X and Y on the way out, for a real scope: the level, AC coupling (the picture kept
// centred, as an AC-coupled output would), the flips and swap for a scope wired differently, and a
// hard clip (a soft one would bend the picture's edges).
class OutputStage {
public:
   void setSampleRate(double sr) { sampleRate_ = sr; }
   void reset() { meanX_ = meanY_ = 0.0; }
   template <typename Value>
   void configure(Value value) {
      gain_ = float(std::pow(10.0, value(kLevel) / 20.0));
      ac_ = value(kCoupling) >= 0.5;
      flipX_ = value(kFlipX) >= 0.5;
      flipY_ = value(kFlipY) >= 0.5;
      swap_ = value(kSwap) >= 0.5;
      coeff_ = 1.0 - std::exp(-kTwoPi * kCouplingHz / sampleRate_);
   }
   void process(float &x, float &y) {
      x *= gain_;
      y *= gain_;
      if (ac_) {
         meanX_ += coeff_ * (x - meanX_);
         meanY_ += coeff_ * (y - meanY_);
         x -= float(meanX_);
         y -= float(meanY_);
      }
      if (flipX_)
         x = -x;
      if (flipY_)
         y = -y;
      if (swap_)
         std::swap(x, y);
      x = std::clamp(x, -1.0f, 1.0f);
      y = std::clamp(y, -1.0f, 1.0f);
      // Where flush-to-zero isn't available, a fading tail could still go subnormal.
      if (std::fabs(x) < 1e-20f)
         x = 0.0f;
      if (std::fabs(y) < 1e-20f)
         y = 0.0f;
   }

private:
   double sampleRate_ = 48000.0, coeff_ = 0.0, meanX_ = 0.0, meanY_ = 0.0;
   float gain_ = 1.0f;
   bool ac_ = false, flipX_ = false, flipY_ = false, swap_ = false;
};

class TraceVoice {
public:
   // How often (in samples) the part is put on the screen again. At 48 kHz, 750 times a second: far
   // smoother than any picture's motion.
   static constexpr int kControlInterval = 64;

   void setSampleRate(double sr) {
      sampleRate_ = sr;
      env_.setSampleRate(sr);
   }
   void setSeed(uint32_t seed) { random_ = seed ? seed : 1; }

   void configure(const VoiceSettings &s) {
      settings_ = s;
      env_.setAttack(s.attack);
      env_.setDecay(s.decay);
      env_.setSustain(s.sustain);
      env_.setRelease(s.release);
      // FOCUS is a one-pole low pass on the beam's x and y; at the top it is off.
      if (s.focus >= 0.999) {
         smooth_ = 1.0f;
      } else {
         const double hz = 300.0 * std::pow(20000.0 / 300.0, s.focus);
         smooth_ = float(1.0 - std::exp(-kTwoPi * hz / sampleRate_));
      }
      const auto &figs = figures();
      figure_ = &figs[std::clamp(s.shape, 0, int(figs.size()) - 1)];
      choosePart();
      placeDue_ = 0;
   }
   void setPitch(double midiNote) {
      const double hz = 440.0 * std::pow(2.0, (midiNote - 69.0) / 12.0);
      // Past a quarter of the sample rate a trace is too few samples to show anything.
      increment_ = std::clamp(hz, 0.0, sampleRate_ * 0.25) / sampleRate_;
   }
   void setGain(double gain) { gain_ = float(gain); }
   void setExpression(double pressure, double timbre) {
      pressure_ = float(pressure);
      timbre_ = float(timbre);
   }

   // A new note: `slot` is its place among the sounding notes, `key` its MIDI note (for picking a
   // scene's part by key), `clock` the plugin's running time in seconds, which a scene's journey
   // follows.
   void start(double midiNote, double gain, int slot, int key, double clock) {
      setPitch(midiNote);
      setGain(gain);
      slot_ = slot;
      key_ = key;
      seed_ = float(next() % 10000) / 10000.0f;
      noteStart_ = clock;
      choosePart();
      // A retrigger keeps the beam where it was, so the trace doesn't jump.
      if (!env_.isActive())
         phase_ = 0.0;
      env_.gateOn();
      placeDue_ = 0;
   }
   void release() { env_.gateOff(); }
   void reset() {
      env_.reset();
      phase_ = 0.0;
   }

   bool isActive() const { return env_.isActive(); }
   bool isReleasing() const { return env_.stage() == jclap::dsp::Envelope::Stage::Release; }
   float level() const { return env_.level(); }
   const Part *part() const { return part_; }
   jclap::dsp::Envelope::Stage envStage() const { return env_.stage(); }
   float envReleaseFrom() const { return env_.releaseFrom(); }

   // One sample on: the envelope and the beam's place along the trace. True when the beam has just
   // gone round to the start again, which is where the plugin hands the beam from voice to voice.
   bool step(double clock) {
      envLevel_ = env_.process();
      if (--placeDue_ <= 0) {
         updatePlacement(clock);
         placeDue_ = kControlInterval;
      }
      phase_ += increment_;
      if (phase_ >= 1.0) {
         phase_ -= std::floor(phase_);
         return true;
      }
      return false;
   }

   // The voice's beam is about to go out after another's: its smoothing starts from where it is, not
   // from where it was last time it was out.
   void enterBeam() { fresh_ = true; }
   // Where the trace is, 0..1, and the length of what it draws (on screen, with any blanking): MONO
   // spreads one note's trace over every note's picture by these.
   double phase() const { return phase_; }
   double increment() const { return increment_; }
   float pathLength() const { return total_; }

   // Where this voice's beam is now, in -1..1 (before the output level). The beam runs at one speed
   // across the screen along the lines it can see, and jumps (in no time) across the rest.
   void point(float &x, float &y) {
      float px = 0.0f, py = 0.0f;
      boxPoint(*this, phase_, increment_, px, py);
      if (fresh_ || smooth_ >= 1.0f) {
         sx_ = px;
         sy_ = py;
         fresh_ = false;
      } else {
         sx_ += smooth_ * (px - sx_);
         sy_ += smooth_ * (py - sy_);
      }
      x = sx_;
      y = sy_;
   }
   // FOCUS's smoothing, per sample: 1 is none.
   float smoothing() const { return smooth_; }

   // Where the beam is at `phase` (0..1) along this voice's trace, unsmoothed.
   void rawPoint(double phase, float &px, float &py) const {
      px = py = 0.0f;
      if (total_ > 0.0f) {
         const float a = float(settings_.envToDraw);
         // ENV TO DRAW hands the envelope over from the picture's size to how much of it is drawn.
         const double drawn = settings_.draw * (1.0 - a * (1.0 - envLevel_));
         const float target = float(phase * std::clamp(drawn, 0.001, 1.0)) * total_;
         // The segment the target falls in: the last whose running length is at or below it.
         const int i = int(std::upper_bound(run_, run_ + kPoints + 1, target) - run_) - 1;
         const int k = std::clamp(i, 0, kPoints - 1), j = (k + 1) % kPoints;
         const float len = run_[k + 1] - run_[k];
         const float u = len > 0.0f ? std::clamp((target - run_[k]) / len, 0.0f, 1.0f) : 0.0f;
         // Across a gap (a jump, or lines out of sight) the beam heads for where drawing starts again.
         const int to = gapTo_[k] >= 0 ? gapTo_[k] : j;
         px = xy_[2 * k] + (xy_[2 * to] - xy_[2 * k]) * u;
         py = xy_[2 * k + 1] + (xy_[2 * to + 1] - xy_[2 * k + 1]) * u;
      }
      // A scene's layer is part of one world, so it never grows or shrinks: it's there while the note
      // sounds (ENV TO DRAW can still sketch it in). A figure takes its size from the envelope.
      const bool scene = figure_ && figure_->scene;
      const float size = scene ? 1.0f : (envLevel_ + float(settings_.envToDraw) * (1.0f - envLevel_)) * gain_;
      px *= size;
      py *= size;
   }

private:
   void choosePart() {
      if (!figure_)
         return;
      const int parts = int(figure_->parts.size());
      int index = 0;
      if (figure_->scene)
         index = settings_.pickByKey ? (key_ % 12) % parts : slot_ % parts;
      part_ = &figure_->parts[std::clamp(index, 0, parts - 1)];
      occludeCountdown_ = 0;
   }

   void updatePlacement(double clock) {
      if (!part_)
         return;
      // Free running, every note follows the same clock; restarted, each counts from its note-on. A
      // scene's journey always follows the shared clock, so every layer is seen from one camera.
      const double t = settings_.restartOnNote ? clock - noteStart_ : clock;
      PlaceSettings ps = settings_.place;
      // Pressure makes the note's picture bigger, up to twice the size.
      ps.size *= 1.0f + float(settings_.pressureAmount) * pressure_;
      const View v = view(*figure_, *part_, t, clock, slot_, seed_, ps);
      // TIMBRE moves through the frames either way from where the animation has them.
      const double frames = double(part_->frames.size());
      double f = (timbre_ - 0.5) * 2.0 * settings_.timbreAmount * frames;
      if (settings_.animate != 2)
         f += t * settings_.rateHz;
      if (settings_.animate == 1) {
         f = std::floor(f);
      } else {
         // Morph eases in and out of each frame, so it lingers on the shapes and passes between them.
         const double whole = std::floor(f), u = f - whole;
         f = whole + u * u * (3.0 - 2.0 * u);
      }
      // Hidden lines are worked out every fourth step (about 5 ms at 48 kHz), and always the first.
      const bool occlude = occludeCountdown_ <= 0;
      occludeCountdown_ = occlude ? 3 : occludeCountdown_ - 1;
      projectPart(*part_, f, t * settings_.place.motion, v, xy_, seen_, &figure_->solids, hidden_, occlude);
      // The running length along the drawn, seen segments. A gap (a jump between strokes, or lines
      // out of sight) takes no time, or with BLANK, that many samples for the beam to cross it.
      float drawnLength = 0.0f;
      int gaps = 0;
      for (int i = 0; i < kPoints; ++i) {
         const int j = (i + 1) % kPoints;
         drawn_[i] = !part_->jump[i] && seen_[i] && seen_[j];
         if (drawn_[i])
            drawnLength += std::hypot(xy_[2 * j] - xy_[2 * i], xy_[2 * j + 1] - xy_[2 * i + 1]);
      }
      for (int i = 0; i < kPoints; ++i)
         gaps += !drawn_[i] && drawn_[(i + kPoints - 1) % kPoints];
      gaps_ = gaps;
      float gapLength = 0.0f;
      const double traceSamples = samplesPerTrace();
      if (settings_.blank > 0.0 && gaps > 0 && drawnLength > 0.0f && traceSamples > 0.0) {
         // Blanking takes at most three quarters of a trace, so the lines always get a share.
         const double blanking = std::min(settings_.blank * gaps, 0.75 * traceSamples);
         gapLength = float(drawnLength * blanking / gaps / (traceSamples - blanking));
      }
      run_[0] = 0.0f;
      for (int i = 0; i < kPoints; ++i) {
         const int j = (i + 1) % kPoints;
         float len = 0.0f;
         gapTo_[i] = -1;
         if (drawn_[i]) {
            len = std::hypot(xy_[2 * j] - xy_[2 * i], xy_[2 * j + 1] - xy_[2 * i + 1]);
         } else if (gapLength > 0.0f && drawn_[(i + kPoints - 1) % kPoints]) {
            // The start of a gap: it carries the whole crossing, to the next drawn segment's start.
            int to = j;
            for (int k = 0; k < kPoints && !drawn_[to]; ++k)
               to = (to + 1) % kPoints;
            gapTo_[i] = to;
            len = gapLength;
         }
         run_[i + 1] = run_[i] + len;
      }
      total_ = run_[kPoints];
   }

public:
   // How many samples one trace takes at the note's pitch: its whole budget for the picture.
   double samplesPerTrace() const { return increment_ > 0.0 ? 1.0 / increment_ : 0.0; }
   // How many jumps (between strokes, or over lines out of sight) one trace makes.
   int gaps() const { return gaps_; }

private:

   uint32_t next() {
      random_ ^= random_ << 13;
      random_ ^= random_ >> 17;
      random_ ^= random_ << 5;
      return random_;
   }

   VoiceSettings settings_;
   const Figure *figure_ = nullptr;
   const Part *part_ = nullptr;
   jclap::dsp::Envelope env_;
   // The part on the screen: each point's x and y, whether it can be seen, and the running length.
   float xy_[2 * kPoints] = {};
   uint8_t seen_[kPoints] = {};
   float run_[kPoints + 1] = {};
   uint8_t drawn_[kPoints] = {};
   uint8_t hidden_[kPoints] = {};
   int occludeCountdown_ = 0;
   int16_t gapTo_[kPoints] = {};
   int gaps_ = 0;
   float total_ = 0.0f;
   double sampleRate_ = 48000.0, increment_ = 0.0, phase_ = 0.0, noteStart_ = 0.0;
   float gain_ = 1.0f, envLevel_ = 0.0f, pressure_ = 0.0f, timbre_ = 0.5f, seed_ = 0.0f;
   float smooth_ = 1.0f, sx_ = 0.0f, sy_ = 0.0f;
   bool fresh_ = true;
   int slot_ = 0, key_ = 60, placeDue_ = 0;
   uint32_t random_ = 1;
};

// A scene drawn whole, every part of it, for MONO and the per-note outputs: one hidden voice per part,
// held on, all on the shared clock and seen through the one camera. A note traces it at its own
// pitch (by its phase), so the whole scene shows whichever notes are playing, and nothing in it
// comes and goes with the notes.
class WholeScene {
public:
   static constexpr int kMaxParts = 8;

   void setSampleRate(double sampleRate) {
      for (int k = 0; k < kMaxParts; ++k) {
         parts_[k].setSampleRate(sampleRate);
         parts_[k].setSeed(0x85ebca6bu * (k + 1));
      }
   }
   // Takes the notes' settings. The parts hold on as long as the shape is a scene and `wanted`.
   void configure(VoiceSettings s, bool wanted, double clock) {
      const Figure &fig = figures()[std::clamp(s.shape, 0, int(figures().size()) - 1)];
      const int count = (wanted && fig.scene) ? std::min(kMaxParts, int(fig.parts.size())) : 0;
      if (count != count_ || &fig != figure_)
         stop();
      figure_ = &fig;
      s.restartOnNote = false;
      s.pickByKey = false;
      s.envToDraw = 0.0;
      s.attack = 0.001;
      s.decay = 0.001;
      s.sustain = 1.0;
      s.release = 0.001;
      for (int k = 0; k < count; ++k) {
         parts_[k].configure(s);
         if (!parts_[k].isActive())
            parts_[k].start(60.0, 1.0, k, k, clock);
      }
      count_ = count;
   }
   void stop() {
      for (TraceVoice &v : parts_)
         v.reset();
      count_ = 0;
   }
   bool active() const { return count_ > 0; }
   void step(double clock) {
      for (int k = 0; k < count_; ++k)
         parts_[k].step(clock);
   }
   // FOCUS's smoothing, as the notes hear it.
   float smoothing() const { return parts_[0].smoothing(); }
   // Where the beam is for a sample ending at `phase` (0..1) of one trace of the whole scene, `width`
   // of a trace long (see boxPoint), unsmoothed.
   void point(double phase, double width, float &x, float &y) const { boxPoint(*this, phase, width, x, y); }
   void rawPoint(double phase, float &x, float &y) const {
      x = y = 0.0f;
      float total = 0.0f;
      for (int k = 0; k < count_; ++k)
         total += parts_[k].pathLength();
      if (total <= 0.0f)
         return;
      float target = float(phase) * total;
      for (int k = 0; k < count_; ++k) {
         const float len = parts_[k].pathLength();
         if (len <= 0.0f)
            continue;
         if (target < len) {
            parts_[k].rawPoint(target / len, x, y);
            return;
         }
         target -= len;
      }
   }

private:
   TraceVoice parts_[kMaxParts];
   const Figure *figure_ = nullptr;
   int count_ = 0;
};

} // namespace jtrace
