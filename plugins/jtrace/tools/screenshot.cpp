// Renders the panel to a PNG without a host: jtrace-screenshot out.png [width height]
// It shows the Christmas scene with all eight layers held, drawn by real voices.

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
      // Eight notes of the Christmas scene, drawn by the real voices sharing the beam, 30 s into the
      // journey (looking back at the house).
      std::vector<double> values;
      for (clap_id id = 0; id < kParamCount; ++id)
         values.push_back(paramValue(id));
      OfflineRender r;
      r.notes = {48, 55, 60, 64, 67, 72, 76, 79};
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
   std::string presetName() const override { return "Christmas Scene"; }
   void setPresetName(const std::string &) override {}
   void noteOn(int, float) override {}
   void noteExpression(int, float, float, float) override {}
   void noteOff(int) override {}
   void envelopes(std::vector<EnvState> &out) const override {
      out = {{2, 1.0f, 1.0f}, {2, 1.0f, 1.0f}, {3, 0.5f, 1.0f}};
   }
   Trace trace() const override {
      // The eight notes at Octave 0 sharing the beam, as the plugin would report them.
      float cycle = 0.0f, fewest = 1e9f;
      for (int note : {48, 55, 60, 64, 67, 72, 76, 79}) {
         const float samples = 48000.0f / (440.0f * std::pow(2.0f, (note - 69) / 12.0f));
         fewest = std::min(fewest, samples);
         cycle += std::max(96.0f, samples);
      }
      return {fewest, 40, 48000.0f / cycle};
   }
   void drawing(std::vector<int> &places) const override { places = {0, 1, 2, 3, 4, 5, 6, 7}; }
   void voices(std::vector<Voice> &out) const override {
      out = {{36, 0, 0, 0.5f}, {43, 0, 0, 0.5f}, {48, 0, 0, 0.5f}, {52, 0, 0, 0.5f},
             {55, 0, 0, 0.5f}, {60, 0, 0, 0.5f}, {64, 0, 0, 0.5f}, {67, 0, 0, 0.5f}};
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
