// Drives JTrace the way a host does and checks the picture it draws: silence without notes, the
// trace rate following the pitch, notes sharing the beam, note ends, the params' text and state.

#include <jclap/core/test_host.h>

#include <clap/ext/state.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <set>
#include <vector>

#include "editor.h"
#include "params.h"
#include "presets.h"
#include "render.h"
#include "shapes.h"

extern "C" const clap_plugin_entry_t clap_entry;

using namespace jtrace;

namespace {

constexpr uint32_t kBlock = 512;

struct Run {
   jclap::core::TestHost &host;
   std::vector<float> x, y;
   std::vector<clap_event_note_t> noteEnds;

   void operator()(uint32_t frames) {
      x.clear();
      y.clear();
      float silentIn[kBlock] = {}, outL[kBlock], outR[kBlock];
      float *in[2] = {silentIn, silentIn}, *out[2] = {outL, outR};
      while (frames > 0) {
         const uint32_t n = std::min(frames, kBlock);
         const auto result = host.process(n, in, out);
         noteEnds.insert(noteEnds.end(), result.noteEnds.begin(), result.noteEnds.end());
         x.insert(x.end(), outL, outL + n);
         y.insert(y.end(), outR, outR + n);
         frames -= n;
      }
   }
   double peak() const {
      double p = 0.0;
      for (size_t i = 0; i < x.size(); ++i)
         p = std::max({p, double(std::fabs(x[i])), double(std::fabs(y[i]))});
      return p;
   }
   // The strongest repeat of the X signal, in samples, between lo and hi: the trace's period.
   int period(int lo, int hi) const {
      int best = lo;
      double bestScore = -1e30;
      const size_t n = x.size() - hi;
      for (int lag = lo; lag <= hi; ++lag) {
         double s = 0.0;
         for (size_t i = 0; i < n; ++i)
            s += x[i] * x[i + lag] + y[i] * y[i + lag];
         if (s > bestScore) {
            bestScore = s;
            best = lag;
         }
      }
      return best;
   }
};

struct Buffer {
   std::vector<uint8_t> bytes;
   size_t pos = 0;
   clap_ostream_t out{this, [](const clap_ostream_t *s, const void *data, uint64_t size) -> int64_t {
                         auto *b = static_cast<Buffer *>(s->ctx);
                         b->bytes.insert(b->bytes.end(), static_cast<const uint8_t *>(data),
                                         static_cast<const uint8_t *>(data) + size);
                         return static_cast<int64_t>(size);
                      }};
   clap_istream_t in{this, [](const clap_istream_t *s, void *data, uint64_t size) -> int64_t {
                        auto *b = static_cast<Buffer *>(s->ctx);
                        const size_t n = std::min<size_t>(size, b->bytes.size() - b->pos);
                        std::memcpy(data, b->bytes.data() + b->pos, n);
                        b->pos += n;
                        return static_cast<int64_t>(n);
                     }};
};

} // namespace

int main() {
   // Every figure builds, with its frames lined up.
   JCLAP_CHECK_EQ(int(figures().size()), kShapeCount);
   for (int i = 0; i < kShapeCount; ++i) {
      const Figure &f = figures()[i];
      JCLAP_CHECK(f.name == std::string(kShapeNames[i]));
      JCLAP_CHECK_EQ(f.scene, i >= kFirstScene && i < kCalibrate);
      for (const Part &p : f.parts) {
         JCLAP_CHECK(!p.frames.empty());
         for (const auto &frame : p.frames) {
            JCLAP_CHECK_EQ(int(frame.size()), kPoints);
            for (const P3 &q : frame)
               JCLAP_CHECK(std::isfinite(q.x) && std::isfinite(q.y) && std::isfinite(q.z));
         }
      }
      if (f.scene) {
         JCLAP_CHECK_EQ(int(f.parts.size()), 8);
         JCLAP_CHECK(f.journey.size() >= 3);
      }
   }

   jclap::core::TestHost h(clap_entry, "com.jeffmhopkins.jclap.jtrace");
   Run run{h, {}, {}, {}};

   // Silent (the beam at rest in the middle) until a note arrives.
   run(4800);
   JCLAP_CHECK_EQ(run.peak(), 0.0);

   // One note on a flat figure, frozen: the picture repeats once a cycle of the note's pitch.
   h.setParam(kCoupling, 0.0); // DC: what's drawn goes straight out, so silence is exactly zero
   h.setParam(kShape, 0.0); // Polygons
   h.setParam(kAnimate, 2.0); // freeze
   h.setParam(kMotion, 0.0);
   h.setParam(kAttack, 1.0);
   h.note(CLAP_EVENT_NOTE_ON, 57, 1.0, 1); // A3, 220 Hz: a 218-sample trace at 48 kHz
   run(9600);
   run(9600);
   JCLAP_CHECK(run.peak() > 0.2 && run.peak() <= 1.0);
   const int period = run.period(150, 300);
   JCLAP_CHECK(std::abs(period - 218) <= 1);

   // An octave up halves it.
   h.setParam(kOctave, 1.0);
   run(4800);
   run(9600);
   JCLAP_CHECK(std::abs(run.period(80, 150) - 109) <= 1);
   h.setParam(kOctave, 0.0);

   // Released, it fades and the host hears the note end.
   h.setParam(kRelease, 5.0);
   h.note(CLAP_EVENT_NOTE_OFF, 57, 0.0, 1);
   run(9600);
   JCLAP_CHECK_EQ(run.noteEnds.size(), size_t(1));
   run(4800);
   JCLAP_CHECK_EQ(run.peak(), 0.0);

   // Two notes sharing the beam: each draws its own picture in turn, so the output only ever shows
   // one of them at a time, never their sum. With SUM it is the sum.
   h.setParam(kSpread, 1.0); // apart, so each note's picture is somewhere else
   h.setParam(kSize, 0.5);
   h.note(CLAP_EVENT_NOTE_ON, 48, 1.0, 2);
   h.note(CLAP_EVENT_NOTE_ON, 55, 1.0, 3);
   run(48000);
   // The first note sits in the middle, the second up and to the left on the ring: the beam visits
   // both places.
   int centre = 0, ring = 0;
   for (size_t i = 0; i < run.x.size(); ++i) {
      if (std::hypot(run.x[i], run.y[i]) < 0.15)
         ++centre;
      if (run.y[i] > 0.2)
         ++ring;
   }
   JCLAP_CHECK(centre > 2000 && ring > 2000);
   h.note(CLAP_EVENT_NOTE_CHOKE, 48, 0.0, 2);
   h.note(CLAP_EVENT_NOTE_CHOKE, 55, 0.0, 3);
   run(4800);
   JCLAP_CHECK_EQ(run.peak(), 0.0);

   // AC coupling keeps the picture centred: a figure sitting off to one side is pulled back to the
   // middle, and its tail settles back to rest once it stops.
   h.setParam(kCoupling, 1.0);
   h.setParam(kSize, 0.3);
   h.setParam(kSpread, 1.0);
   h.note(CLAP_EVENT_NOTE_ON, 48, 1.0, 4);
   h.note(CLAP_EVENT_NOTE_ON, 55, 1.0, 5);
   h.note(CLAP_EVENT_NOTE_CHOKE, 48, 0.0, 4); // the ring's note alone is left, off centre
   run(48000);
   double mx = 0.0, my = 0.0;
   for (size_t i = 0; i < run.x.size(); ++i) {
      mx += run.x[i];
      my += run.y[i];
   }
   JCLAP_CHECK(std::hypot(mx, my) / run.x.size() < 0.02);
   h.note(CLAP_EVENT_NOTE_CHOKE, 55, 0.0, 5);
   run(48000);
   run(4800);
   JCLAP_CHECK(run.peak() < 1e-4);
   h.setParam(kCoupling, 0.0);

   // A scene: each note draws its own layer, all through one camera, and stays on screen.
   h.setParam(kShape, double(kFirstScene));
   h.setParam(kAnimate, 0.0);
   h.setParam(kMotion, 1.0);
   for (int k = 0; k < 8; ++k)
      h.note(CLAP_EVENT_NOTE_ON, int16_t(48 + k), 1.0, 10 + k);
   run(48000);
   JCLAP_CHECK(run.peak() > 0.05 && run.peak() <= 1.0);
   EditorHost &panel = *h.object<EditorHost>();
   std::vector<int> places;
   panel.drawing(places);
   std::sort(places.begin(), places.end());
   JCLAP_CHECK(places == (std::vector<int>{0, 1, 2, 3, 4, 5, 6, 7}));
   std::vector<float> xy(2048 * 2);
   panel.readScope(xy.data(), 2048);
   JCLAP_CHECK_EQ(xy[xy.size() - 2], run.x.back());
   JCLAP_CHECK_EQ(xy[xy.size() - 1], run.y.back());
   for (int k = 0; k < 8; ++k)
      h.note(CLAP_EVENT_NOTE_CHOKE, int16_t(48 + k), 0.0, 10 + k);
   run(512);

   // Every param's text reads back as the same value.
   for (const auto &p : kParams) {
      for (double v : {p.min, p.defaultValue, p.max, p.min + (p.max - p.min) * 0.37}) {
         if (p.flags & CLAP_PARAM_IS_STEPPED)
            v = std::round(v);
         double back = 0.0;
         const std::string t = h.paramText(p.id, v);
         JCLAP_CHECK(h.textToValue(p.id, t.c_str(), back));
         // Shown rounded, so near enough.
         JCLAP_CHECK(std::fabs(back - v) <= (p.max - p.min) * 0.01 + 1e-9);
      }
   }

   // State round trip.
   {
      h.setParam(kSize, 0.33);
      h.setParam(kShape, 9.0);
      h.process(16);
      const auto *state = static_cast<const clap_plugin_state_t *>(h.plugin()->get_extension(h.plugin(), CLAP_EXT_STATE));
      Buffer b;
      JCLAP_CHECK(state->save(h.plugin(), &b.out));
      h.setParam(kSize, 0.9);
      h.setParam(kShape, 1.0);
      h.process(16);
      JCLAP_CHECK(state->load(h.plugin(), &b.in));
      JCLAP_CHECK_EQ(h.paramValue(kSize), 0.33);
      JCLAP_CHECK_EQ(h.paramValue(kShape), 9.0);
   }

   // Factory presets: every value in range, names unique, and each one draws something.
   std::set<std::string> names;
   for (const auto &p : factoryPresets()) {
      JCLAP_CHECK(names.insert(p.name).second);
      JCLAP_CHECK_EQ(p.values.size(), size_t(kParamCount));
      std::vector<double> values(kParamCount);
      for (const auto &[id, v] : p.values) {
         JCLAP_CHECK(v >= kParams[id].min && v <= kParams[id].max);
         values[id] = v;
      }
      OfflineRender r;
      r.notes = {48, 52, 55};
      // A quarter second in: past the slowest attack's start, before a pluck has died away.
      r.seconds = 0.25;
      r.frames = 2048;
      const auto out = renderXY(values, r);
      float peak = 0.0f;
      for (float s : out) {
         JCLAP_CHECK(std::isfinite(s) && std::fabs(s) <= 1.0f);
         peak = std::max(peak, std::fabs(s));
      }
      if (!(peak > 0.02f))
         std::printf("%s draws nothing\n", p.name.c_str());
      JCLAP_CHECK(peak > 0.02f);
   }

   // MONO: two notes of a scene, both pictures drawn, but in one trace at the newest note's pitch, so
   // the output repeats at C4's period (183.5 samples), not the low note's or their mix.
   {
      jclap::core::TestHost mh(clap_entry, "com.jeffmhopkins.jclap.jtrace");
      Run mono{mh, {}, {}, {}};
      mh.setParam(kShape, double(kFirstScene));
      mh.setParam(kPoly, 2.0);
      mh.setParam(kCoupling, 0.0);
      mh.setParam(kMotion, 0.0);
      mh.setParam(kAnimate, 2.0);
      mh.setParam(kAttack, 1.0);
      mh.note(CLAP_EVENT_NOTE_ON, 43, 1.0, 1); // G2: the house
      mh.note(CLAP_EVENT_NOTE_ON, 60, 1.0, 2); // C4: the tree, and the pitch
      mono(9600);
      mono(9600);
      JCLAP_CHECK(mono.peak() > 0.05);
      JCLAP_CHECK(std::abs(mono.period(150, 260) - 183.5) <= 1.5);
   }

   // The Christmas house is solid: from out in the garden its walls hide the tree, but the room
   // shows through the open doorway, and the house's own front lines still show.
   {
      const Solid &house = figures()[kFirstScene].solids.at(0);
      const P3 garden{0.0f, 1.5f, 15.0f}, room{0.0f, 1.5f, 0.0f};
      JCLAP_CHECK(house.blocks(garden, house.inside(garden), P3{-2.1f, 1.0f, -2.8f}));  // the tree
      JCLAP_CHECK(!house.blocks(garden, house.inside(garden), P3{0.0f, 1.0f, -4.4f})); // through the door
      JCLAP_CHECK(!house.blocks(garden, house.inside(garden), P3{-3.5f, 2.7f, 4.5f})); // a front corner
      JCLAP_CHECK(house.blocks(garden, house.inside(garden), P3{3.5f, 0.0f, -4.5f}));  // a back corner
      // From inside, the room is all in view, and the garden only through the doorway and windows.
      JCLAP_CHECK(house.inside(room) && !house.blocks(room, true, P3{-2.1f, 1.0f, -2.8f}));
      JCLAP_CHECK(house.blocks(room, true, P3{-12.0f, 1.5f, 12.0f}));
      JCLAP_CHECK(!house.blocks(room, true, P3{0.0f, 1.0f, 12.0f}));
   }

   // BLANK: the calibration picture's jumps (square to circle to cross) are crossed in steps rather
   // than at once, and FLIP X mirrors the picture.
   {
      std::vector<double> values = defaultValues();
      values[kShape] = kCalibrate;
      values[kCoupling] = 0.0;
      values[kAttack] = 1.0;
      OfflineRender r;
      r.notes = {60};
      r.seconds = 0.2;
      r.frames = 4096;
      auto biggestStep = [&](double blank, double flip) {
         values[kBlank] = blank;
         values[kFlipX] = flip;
         const auto out = renderXY(values, r);
         float step = 0.0f, sumX = 0.0f;
         for (size_t i = 2; i < out.size(); i += 2) {
            step = std::max(step, std::hypot(out[i] - out[i - 2], out[i + 1] - out[i - 1]));
            sumX += out[i];
         }
         return std::make_pair(step, sumX);
      };
      const auto sharp = biggestStep(0.0, 0.0), blanked = biggestStep(4.0, 0.0), flipped = biggestStep(4.0, 1.0);
      JCLAP_CHECK(blanked.first < 0.6f * sharp.first);
      // The corner tick sits top right, so the picture leans right, and flipped, left.
      JCLAP_CHECK(blanked.second > 0.0f && flipped.second < 0.0f);
   }
   return jclap::core::testResult();
}
