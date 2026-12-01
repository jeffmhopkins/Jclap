#pragma once

// Plays a preset offline, without a host: the notes start together and are held, and the output's X
// and Y come back, the same as the plugin makes them (the voices, SHARE or SUM, the level). Then
// rasterize() draws them as a scope's phosphor would. For the MCP server's previews, the panel's
// screenshot and tests.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "params.h"
#include "voice.h"

namespace jtrace {

struct OfflineRender {
   // MIDI notes, held from the start. Up to 8; more are dropped.
   std::vector<int> notes;
   // How long to play before the frames kept; a scene's journey is this far along.
   double seconds = 4.0;
   // How many output frames to keep, ending at `seconds`.
   int frames = 4096;
   double sampleRate = 48000.0;
};

// x, y, x, y ... for the last `frames` frames. `values` has one value per param.
inline std::vector<float> renderXY(const std::vector<double> &values, const OfflineRender &r) {
   constexpr int kVoices = 8;
   const auto value = [&](clap_id id) {
      return std::clamp(id < values.size() ? values[id] : kParams[id].defaultValue, kParams[id].min, kParams[id].max);
   };
   const VoiceSettings vs = settingsFrom(value);
   const int octave = int(std::lround(value(kOctave))), tune = int(std::lround(value(kTune)));
   TraceVoice voices[kVoices];
   const int count = std::min<int>(kVoices, int(r.notes.size()));
   for (int v = 0; v < kVoices; ++v) {
      voices[v].setSampleRate(r.sampleRate);
      voices[v].setSeed(0x9e3779b9u * (v + 1));
      voices[v].configure(vs);
   }
   for (int v = 0; v < count; ++v)
      voices[v].start(r.notes[v] + 12.0 * octave + tune, 1.0, v, r.notes[v], 0.0);
   BeamShare share;
   const int poly = int(value(kPoly) + 0.5);
   // MONO: the last note's trace draws every note's picture.
   const bool mono = poly == 2;
   Focus focus;
   WholeScene whole;
   whole.setSampleRate(r.sampleRate);
   whole.configure(vs, poly == 2, 0.0);
   share.setSlice(value(kSlice) / 1000.0, r.sampleRate);
   const bool sum = poly == 1;
   OutputStage output;
   output.setSampleRate(r.sampleRate);
   output.configure(value);
   const long long total = std::max<long long>(r.frames, (long long)(r.seconds * r.sampleRate));
   const long long keepFrom = total - r.frames;
   std::vector<float> xy;
   xy.reserve(size_t(r.frames) * 2);
   double time = 0.0;
   for (long long i = 0; i < total; ++i) {
      bool active[kVoices], wrapped[kVoices];
      for (int v = 0; v < kVoices; ++v) {
         active[v] = voices[v].isActive();
         wrapped[v] = active[v] && voices[v].step(time);
      }
      if (whole.active())
         whole.step(time);
      time += 1.0 / r.sampleRate;
      float x = 0.0f, y = 0.0f;
      if (sum) {
         for (int v = 0; v < kVoices; ++v)
            if (active[v]) {
               float px, py;
               voices[v].point(px, py);
               x += px;
               y += py;
            }
      } else if (mono) {
         if (whole.active())
            whole.point(voices[count - 1].phase(), voices[count - 1].increment(), x, y);
         else
            monoPoint(voices, active, kVoices, count - 1, x, y);
         focus.process(voices[count - 1].smoothing(), x, y);
      } else {
         const int beam = share.next(voices, active, wrapped, kVoices);
         if (beam >= 0)
            voices[beam].point(x, y);
      }
      output.process(x, y);
      if (i >= keepFrom) {
         xy.push_back(x);
         xy.push_back(y);
      }
   }
   return xy;
}

// Draws the frames as a green phosphor trace on black, `size` pixels square: each step of the beam
// adds light along its line, less the faster it moves, then a soft glow. RGB, top row first.
inline std::vector<uint8_t> rasterize(const std::vector<float> &xy, int size) {
   std::vector<float> light(size_t(size) * size, 0.0f);
   const float half = size * 0.5f - 2.0f, c = size * 0.5f;
   const size_t n = xy.size() / 2;
   for (size_t i = 1; i < n; ++i) {
      const float x0 = c + xy[2 * i - 2] * half, y0 = c - xy[2 * i - 1] * half;
      const float x1 = c + xy[2 * i] * half, y1 = c - xy[2 * i + 1] * half;
      const float len = std::hypot(x1 - x0, y1 - y0);
      // The same energy per step, spread over the line: a jump across the screen is a faint streak.
      const int steps = std::max(1, int(std::ceil(len * 2.0f)));
      const float each = 1.0f / steps;
      for (int k = 0; k <= steps; ++k) {
         const float u = float(k) / steps, px = x0 + (x1 - x0) * u, py = y0 + (y1 - y0) * u;
         const int ix = int(px), iy = int(py);
         const float fx = px - ix, fy = py - iy;
         const auto add = [&](int x, int y, float w) {
            if (x >= 0 && y >= 0 && x < size && y < size)
               light[size_t(y) * size + x] += w * each;
         };
         add(ix, iy, (1 - fx) * (1 - fy));
         add(ix + 1, iy, fx * (1 - fy));
         add(ix, iy + 1, (1 - fx) * fy);
         add(ix + 1, iy + 1, fx * fy);
      }
   }
   // Glow: a few box blurs of the light, added under it.
   std::vector<float> glow = light, tmp(glow.size());
   const int r = std::max(1, size / 160);
   for (int pass = 0; pass < 3; ++pass) {
      for (int y = 0; y < size; ++y)
         for (int x = 0; x < size; ++x) {
            float s = 0.0f;
            for (int k = -r; k <= r; ++k)
               s += glow[size_t(y) * size + std::clamp(x + k, 0, size - 1)];
            tmp[size_t(y) * size + x] = s / (2 * r + 1);
         }
      for (int y = 0; y < size; ++y)
         for (int x = 0; x < size; ++x) {
            float s = 0.0f;
            for (int k = -r; k <= r; ++k)
               s += tmp[size_t(std::clamp(y + k, 0, size - 1)) * size + x];
            glow[size_t(y) * size + x] = s / (2 * r + 1);
         }
   }
   // How bright a pixel the beam crosses once (at a typical speed) shows: scaled so a figure's
   // lines are bright and the brightest spots saturate gently.
   const float exposure = 3.0f * float(size) * float(size) / float(std::max<size_t>(n, 1)) / 60.0f;
   std::vector<uint8_t> rgb(size_t(size) * size * 3);
   for (size_t i = 0; i < light.size(); ++i) {
      const float core = 1.0f - std::exp(-light[i] * exposure);
      const float halo = 1.0f - std::exp(-glow[i] * exposure * 3.0f);
      const int x = int(i % size), y = int(i / size);
      // A faint graticule, ten by ten.
      const bool grid = (x * 10 / size != (x + 1) * 10 / size) || (y * 10 / size != (y + 1) * 10 / size);
      const float g = grid ? 0.08f : 0.03f;
      const float rC = std::min(1.0f, 0.75f * core + 0.10f * halo);
      const float gC = std::min(1.0f, g + core + 0.55f * halo);
      const float bC = std::min(1.0f, 0.02f + 0.8f * core + 0.25f * halo);
      rgb[3 * i] = uint8_t(std::lround(rC * 255));
      rgb[3 * i + 1] = uint8_t(std::lround(gC * 255));
      rgb[3 * i + 2] = uint8_t(std::lround(bC * 255));
   }
   return rgb;
}

} // namespace jtrace
