#pragma once

// JTrace's presets: a factory bank compiled in, and the user's own saved through jclap::ui's preset
// files (which the jtrace-mcp server writes too, for agents making presets).
//
// A factory preset is written as what it changes from the defaults, then filled out with every other
// param at its default. The rate is given in Hz, through the same conversion the knob uses.

#include <jclap/ui/presets.h>

#include <vector>

#include "params.h"

namespace jtrace {

using jclap::ui::Preset;

inline const jclap::ui::PresetFormat kPresetFormat{"JTrace", 1, ".jtpreset", kParamCount};

inline std::vector<double> defaultValues() {
   std::vector<double> d;
   for (const auto &p : kParams)
      d.push_back(p.defaultValue);
   return d;
}

inline const std::vector<Preset> &factoryPresets() {
   static const std::vector<Preset> presets = [] {
      // Shapes and choices by name, for readability.
      constexpr double kPolygons = 0, kStars = 1, kRoses = 2, kLissajous = 3, kSpirograph = 4, kSpiral = 5,
                       kCube = 6, kTetrahedron = 7, kOctahedron = 8, kIcosahedron = 9, kTorusKnot = 10,
                       kGlobe = 11, kHypercube = 12, kChristmas = 13, kCalibrateShape = 14;
      constexpr double kStep = 1, kFreeze = 2;
      constexpr double kNote = 1, kKey = 1, kSum = 1, kMono = 2;
      const auto hz = rateValue;
      std::vector<Preset> p;

      p.push_back({"Init", "Init", {}});

      // Flat figures that morph from one to the next.
      p.push_back({"Shape Shifter", "Flat", {{kShape, kPolygons}, {kRate, hz(0.4)}, {kSpread, 0.6}}});
      p.push_back({"Starburst", "Flat",
                   {{kShape, kStars}, {kRate, hz(1.0)}, {kRoll, 0.1}, {kAttack, 5}, {kDecay, 600}, {kSustain, 0.6},
                    {kRelease, 900}}});
      p.push_back({"Rose Garden", "Flat",
                   {{kShape, kRoses}, {kRate, hz(0.25)}, {kRoll, -0.05}, {kSpread, 0.7}, {kAttack, 300},
                    {kRelease, 1500}}});
      p.push_back({"Lissajous Lab", "Flat", {{kShape, kLissajous}, {kRate, hz(0.3)}, {kSpread, 0.0}}});
      p.push_back({"Spirograph", "Flat",
                   {{kShape, kSpirograph}, {kAnimate, kStep}, {kRate, hz(2.0)}, {kRoll, 0.08}, {kSpread, 0.4}}});
      p.push_back({"Sketch Pad", "Flat",
                   {{kShape, kSpiral}, {kRestart, kNote}, {kAttack, 900}, {kRelease, 1200}, {kEnvToDraw, 1.0},
                    {kSpread, 0.5}}});
      p.push_back({"Soft Focus", "Flat",
                   {{kShape, kRoses}, {kAnimate, kFreeze}, {kFocus, 0.35}, {kTimbreAmount, 1.0}, {kSpread, 0.5}}});

      // Solids: wireframes turning in depth.
      p.push_back({"Spinning Cubes", "Solids", {{kShape, kCube}, {kSpin, 0.1}, {kSpread, 0.65}}});
      p.push_back({"Pyramid Pluck", "Solids",
                   {{kShape, kTetrahedron}, {kAttack, 2}, {kDecay, 500}, {kSustain, 0.0}, {kRelease, 400},
                    {kSpin, 0.4}, {kVelocity, 0.8}}});
      p.push_back({"Octa Drone", "Solids",
                   {{kShape, kOctahedron}, {kOctave, -1}, {kMotion, 0.5}, {kAttack, 1200}, {kRelease, 3000},
                    {kSpread, 0.3}}});
      p.push_back({"Icosa Glass", "Solids",
                   {{kShape, kIcosahedron}, {kPerspective, 0.9}, {kSpin, -0.15}, {kAttack, 40}, {kDecay, 1500},
                    {kSustain, 0.4}, {kRelease, 2000}}});
      p.push_back({"Knot Theory", "Solids", {{kShape, kTorusKnot}, {kRate, hz(0.2)}, {kRoll, 0.05}}});
      p.push_back({"Globe Trotter", "Solids", {{kShape, kGlobe}, {kOctave, -1}, {kSpread, 0.6}}});
      p.push_back({"Tesseract", "Solids",
                   {{kShape, kHypercube}, {kRate, hz(6.0)}, {kOctave, -1}, {kPerspective, 0.7}, {kSpread, 0.4}}});
      p.push_back({"Wire Chorus", "Solids",
                   {{kShape, kCube}, {kPoly, kSum}, {kSpread, 0.0}, {kSize, 0.5}, {kSpin, 0.25}, {kFocus, 0.7}}});

      // Scenes: every note draws its own part.
      p.push_back({"Christmas Scene", "Scenes",
                   {{kShape, kChristmas}, {kRestart, kNote}, {kSize, 0.95}, {kAttack, 60},
                    {kRelease, 1500}, {kVelocity, 0.2}, {kSlice, 2.0}}});
      p.push_back({"Christmas Keys", "Scenes",
                   {{kShape, kChristmas}, {kRestart, kNote}, {kPick, kKey}, {kSize, 0.95},
                    {kAttack, 30}, {kRelease, 2500}, {kVelocity, 0.2}, {kSlice, 2.0}}});
      // MONO: the tune sets the pitch of the whole scene, and the held notes choose what's drawn.
      p.push_back({"Christmas Carol", "Scenes",
                   {{kShape, kChristmas}, {kPoly, kMono}, {kRestart, kNote}, {kSize, 0.95}, {kOctave, -1}, {kAttack, 5},
                    {kRelease, 600}, {kVelocity, 0.0}}});
      p.push_back({"Drawn In Snow", "Scenes",
                   {{kShape, kChristmas}, {kRestart, kNote}, {kSize, 0.95}, {kAttack, 1500},
                    {kRelease, 2500}, {kEnvToDraw, 1.0}, {kVelocity, 0.0}, {kSlice, 2.0}}});

      // A still test picture for setting up a real scope: a square to the edges, a circle, a cross
      // and a tick in the top-right corner (if the tick isn't there, use FLIP or SWAP).
      p.push_back({"Calibrate", "Tools",
                   {{kShape, kCalibrateShape}, {kSize, 1.0}, {kLevel, 0.0}, {kAttack, 1}, {kRelease, 1},
                    {kVelocity, 0.0}}});

      jclap::ui::completePresets(p, defaultValues());
      return p;
   }();
   return presets;
}

} // namespace jtrace
