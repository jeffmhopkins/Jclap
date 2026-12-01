#pragma once

// JTrace's panel. Kept behind this small interface so plugin.cpp never includes Visage.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <jclap/ui/params.h>
#include <jclap/ui/window.h>

namespace jtrace {

// What the panel needs from the plugin, on the main thread.
class EditorHost : public jclap::ui::ParamAccess {
public:
   // The newest `pairs` output frames, oldest first, as x, y, x, y, ... for the XY scope.
   virtual void readScope(float *xy, size_t pairs) = 0;

   // The on-screen keyboard plays the synth with these. Bend is in semitones; pressure and timbre
   // are 0..1, as in MPE.
   virtual void noteOn(int note, float velocity) = 0;
   virtual void noteExpression(int note, float bend, float pressure, float timbre) = 0;
   virtual void noteOff(int note) = 0;

   // The held voices, from the host or the panel, for the keyboard.
   struct Voice {
      int note;
      float bend, pressure, timbre;
   };
   virtual void voices(std::vector<Voice> &out) const = 0;
   // The places (0 first) of the sounding notes, which pick a scene's parts.
   virtual void drawing(std::vector<int> &places) const = 0;
   // Where the envelope is in every sounding voice: stage 0..3 for attack, decay, sustain, release,
   // the level 0..1, and the level its release started from.
   struct EnvState {
      int stage;
      float level, releaseFrom;
   };
   virtual void envelopes(std::vector<EnvState> &out) const = 0;
   // How hard the beam is working, for a real scope: the fewest samples any sounding note has for one
   // trace (its detail), the jumps across all their traces, and how often each picture is redrawn
   // (below about 40 Hz an analog scope's phosphor fades between visits, and it flickers).
   struct Trace {
      float samples = 0.0f;
      int jumps = 0;
      float refreshHz = 0.0f;
   };
   virtual Trace trace() const = 0;
   // The name of the preset last loaded or saved, kept with the project.
   virtual std::string presetName() const = 0;
   virtual void setPresetName(const std::string &name) = 0;

   // Where the panel's keyboard was left (octaves up or down). Main thread only.
   int playOctave = 0;
};

std::unique_ptr<jclap::ui::Window> createEditor(EditorHost &host);

// Draws the panel offscreen at the given pixel size and saves it as a PNG.
bool renderScreenshot(EditorHost &host, int width, int height, const char *pngPath);

} // namespace jtrace
