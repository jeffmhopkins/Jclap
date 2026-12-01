// Renders the panel to a PNG without a host: jtrace-screenshot out.png [width height]
// It shows the Christmas scene in Mono, one note drawing the whole scene, through the real voices.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "editor.h"
#include "params.h"
#include "render.h"

namespace {

using namespace jtrace;

class DemoHost : public EditorHost {
public:
   DemoHost() {
      // Middle C (an octave down) drawing the whole Christmas scene in Mono, 30 s into the journey
      // (the house under the moon).
      std::vector<double> values;
      for (clap_id id = 0; id < kParamCount; ++id)
         values.push_back(paramValue(id));
      OfflineRender r;
      r.notes = {60};
      r.seconds = 30.0;
      scope_ = renderXY(values, r);
   }

   double paramValue(clap_id id) const override {
      switch (id) {
      case kShape:
         return kFirstScene;
      case kSize:
         return 0.95;
      case kRestart:
         return 1.0;
      case kPoly:
         return 2.0; // Mono: the whole scene in one trace
      case kOctave:
         return -1.0;
      case kRelease:
         return 1500.0;
      case kSlice:
         return 2.0;
      default:
         return id < kParamCount ? kParams[id].defaultValue : 0.0;
      }
   }
   double paramModulated(clap_id id) const override { return paramValue(id); }
   void beginEdit(clap_id) override {}
   void setParam(clap_id, double) override {}
   void endEdit(clap_id) override {}
   void readScope(float *xy, size_t pairs) override {
      const size_t n = std::min(pairs * 2, scope_.size());
      std::copy(scope_.end() - n, scope_.end(), xy + (pairs * 2 - n));
   }
   std::string presetName() const override { return "Christmas Carol"; }
   void setPresetName(const std::string &) override {}
   void noteOn(int, float) override {}
   void noteExpression(int, float, float, float) override {}
   void noteOff(int) override {}
   void envelopes(std::vector<EnvState> &out) const override {
      out = {{2, 1.0f, 1.0f}};
   }
   Trace trace() const override {
      // C4 an octave down (C3) drawing the whole scene in Mono, as the plugin would report it.
      const float samples = 48000.0f / 130.81f;
      return {samples, 9, 48000.0f / samples};
   }
   void drawing(std::vector<int> &places) const override { places = {0}; }
   void voices(std::vector<Voice> &out) const override {
      out = {{60, 0, 0, 0.5f}};
   }

private:
   std::vector<float> scope_;
};

} // namespace

int main(int argc, char **argv) {
   if (argc < 2) {
      std::fprintf(stderr, "usage: %s out.png [width height]\n", argv[0]);
      return 1;
   }
   const int width = argc > 3 ? std::atoi(argv[2]) : 960;
   const int height = argc > 3 ? std::atoi(argv[3]) : 894;
   DemoHost host;
   return renderScreenshot(host, width, height, argv[1]) ? 0 : 1;
}
