#pragma once

// JTrace's parameters. Ids are indexes into kParams, so keep them in order; once released, only
// append so saved projects keep working.

#include <jclap/core/helpers.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace jtrace {

enum ParamId : clap_id {
   // The picture and how it moves.
   kShape,
   kAnimate,
   kRate,
   kMotion,
   kSpin,
   kRoll,
   kRestart,
   kPick,
   // The beam.
   kSize,
   kDraw,
   kSpread,
   kPerspective,
   kFocus,
   kPoly,
   kSlice,
   // Pitch.
   kOctave,
   kTune,
   // The envelope: each note's size, and how much of its picture it draws.
   kAttack,
   kDecay,
   kSustain,
   kRelease,
   kEnvToDraw,
   // Output and expression.
   kLevel,
   kVelocity,
   kBendRange,
   kPressureAmount,
   kTimbreAmount,
   // For a real scope.
   kBlank,
   kCoupling,
   kFlipX,
   kFlipY,
   kSwap,
   kParamCount
};

constexpr auto kGlobalMod = CLAP_PARAM_IS_AUTOMATABLE | CLAP_PARAM_IS_MODULATABLE;
constexpr auto kMod = kGlobalMod | CLAP_PARAM_IS_MODULATABLE_PER_NOTE_ID | CLAP_PARAM_IS_MODULATABLE_PER_KEY |
                      CLAP_PARAM_IS_MODULATABLE_PER_CHANNEL | CLAP_PARAM_IS_MODULATABLE_PER_PORT;
constexpr auto kStepped = kMod | CLAP_PARAM_IS_STEPPED;
// Choices every note shares (the picture, how notes share the beam).
constexpr auto kGlobalChoice = kGlobalMod | CLAP_PARAM_IS_STEPPED | CLAP_PARAM_IS_ENUM;

// The figures, in the order shapes.h builds them. Scenes come last.
inline const char *const kShapeNames[] = {"Polygons", "Stars",       "Roses",      "Lissajous",  "Spirograph",
                                          "Spiral",   "Cube",        "Tetrahedron", "Octahedron", "Icosahedron",
                                          "Torus Knot", "Globe",     "Hypercube",  "Christmas",   "Calibrate"};
constexpr int kShapeCount = 15;
// The scenes, and the calibration picture after them.
constexpr int kFirstScene = 13;
constexpr int kCalibrate = 14;
inline const char *const kAnimateNames[] = {"Morph", "Step", "Freeze"};
inline const char *const kRestartNames[] = {"Free", "Note"};
inline const char *const kPickNames[] = {"Order", "Key"};
inline const char *const kPolyNames[] = {"Share", "Sum", "Mono"};
inline const char *const kCouplingNames[] = {"DC", "AC"};
inline const char *const kOffOnNames[] = {"Off", "On"};
// AC coupling: the picture is kept centred by a high pass this low, as an AC-coupled interface's
// output would (a little gentler than most).
constexpr double kCouplingHz = 3.0;

// The rate runs 0..1 so a knob sweeps it evenly by ear: 0.05 Hz times 400 to that power, 0.05..20
// frames a second.
constexpr double kRateLow = 0.05;
constexpr double kRateSpan = 400.0;
inline double rateHz(double value) { return kRateLow * std::pow(kRateSpan, value); }
inline double rateValue(double hz) { return std::log(hz / kRateLow) / std::log(kRateSpan); }
// FOCUS smooths the beam: a low pass from 300 Hz up to 20 kHz, and off at the top.
inline double focusHz(double value) { return 300.0 * std::pow(20000.0 / 300.0, value); }

inline const jclap::core::ParamDef kParams[kParamCount] = {
   {kShape, "Shape", "Picture", 0.0, kShapeCount - 1.0, 6.0, kGlobalChoice},
   {kAnimate, "Animate", "Picture", 0.0, 2.0, 0.0, kGlobalChoice},
   {kRate, "Rate", "Picture", 0.0, 1.0, rateValue(0.5), kMod},
   {kMotion, "Motion", "Picture", 0.0, 4.0, 1.0, kMod},
   {kSpin, "Spin", "Picture", -2.0, 2.0, 0.0, kMod},
   {kRoll, "Roll", "Picture", -2.0, 2.0, 0.0, kMod},
   {kRestart, "Restart", "Picture", 0.0, 1.0, 0.0, kGlobalChoice},
   {kPick, "Pick", "Picture", 0.0, 1.0, 0.0, kGlobalChoice},
   {kSize, "Size", "Beam", 0.0, 1.0, 0.8, kMod},
   {kDraw, "Draw", "Beam", 0.05, 1.0, 1.0, kMod},
   {kSpread, "Spread", "Beam", 0.0, 1.0, 0.5, kMod},
   {kPerspective, "Perspective", "Beam", 0.0, 1.0, 0.5, kMod},
   {kFocus, "Focus", "Beam", 0.0, 1.0, 1.0, kMod},
   {kPoly, "Poly", "Beam", 0.0, 2.0, 0.0, kGlobalChoice},
   {kSlice, "Slice", "Beam", 0.5, 20.0, 3.0, kGlobalMod},
   {kOctave, "Octave", "Pitch", -3.0, 3.0, 0.0, kStepped},
   {kTune, "Tune", "Pitch", -12.0, 12.0, 0.0, kStepped},
   {kAttack, "Attack", "Envelope", 1.0, 4000.0, 30.0, kMod},
   {kDecay, "Decay", "Envelope", 1.0, 4000.0, 400.0, kMod},
   {kSustain, "Sustain", "Envelope", 0.0, 1.0, 1.0, kMod},
   {kRelease, "Release", "Envelope", 1.0, 8000.0, 400.0, kMod},
   {kEnvToDraw, "Env to Draw", "Envelope", 0.0, 1.0, 0.0, kMod},
   {kLevel, "Level", "Output", -60.0, 0.0, -3.0, kMod},
   {kVelocity, "Velocity", "Output", 0.0, 1.0, 0.5, kMod},
   {kBendRange, "MPE Bend Range", "Expression", 1.0, 96.0, 48.0, kGlobalMod | CLAP_PARAM_IS_STEPPED},
   {kPressureAmount, "Pressure", "Expression", 0.0, 1.0, 0.3, kMod},
   {kTimbreAmount, "Timbre", "Expression", 0.0, 1.0, 0.5, kMod},
   {kBlank, "Blank", "Scope", 0.0, 8.0, 0.0, kGlobalMod},
   {kCoupling, "Coupling", "Scope", 0.0, 1.0, 1.0, kGlobalChoice},
   {kFlipX, "Flip X", "Scope", 0.0, 1.0, 0.0, kGlobalChoice},
   {kFlipY, "Flip Y", "Scope", 0.0, 1.0, 0.0, kGlobalChoice},
   {kSwap, "Swap", "Scope", 0.0, 1.0, 0.0, kGlobalChoice},
};

inline const char *const *choiceNames(clap_id id, int &count) {
   switch (id) {
   case kShape:
      count = kShapeCount;
      return kShapeNames;
   case kAnimate:
      count = 3;
      return kAnimateNames;
   case kRestart:
      count = 2;
      return kRestartNames;
   case kPick:
      count = 2;
      return kPickNames;
   case kPoly:
      count = 3;
      return kPolyNames;
   case kCoupling:
      count = 2;
      return kCouplingNames;
   case kFlipX:
   case kFlipY:
   case kSwap:
      count = 2;
      return kOffOnNames;
   default:
      count = 0;
      return nullptr;
   }
}

// Shared by the host's display and the panel.
inline void formatParam(clap_id id, double value, char *out, size_t size) {
   int count = 0;
   if (const char *const *names = choiceNames(id, count)) {
      const int i = static_cast<int>(value + 0.5);
      std::snprintf(out, size, "%s", names[i < 0 ? 0 : i >= count ? count - 1 : i]);
      return;
   }
   switch (id) {
   case kMotion:
   case kSize:
   case kDraw:
   case kSpread:
   case kPerspective:
   case kSustain:
   case kEnvToDraw:
   case kVelocity:
   case kPressureAmount:
   case kTimbreAmount:
      std::snprintf(out, size, "%.0f%%", value * 100.0);
      break;
   case kRate: {
      const double hz = rateHz(value);
      std::snprintf(out, size, hz < 1.0 ? "%.3f Hz" : "%.2f Hz", hz);
      break;
   }
   case kSpin:
   case kRoll:
      std::snprintf(out, size, "%+.2f /s", value);
      break;
   case kFocus: {
      if (value >= 0.999) {
         std::snprintf(out, size, "Off");
         break;
      }
      const double hz = focusHz(value);
      if (hz < 999.5)
         std::snprintf(out, size, "%.0f Hz", hz);
      else
         std::snprintf(out, size, "%.1f kHz", hz / 1000.0);
      break;
   }
   case kSlice:
      std::snprintf(out, size, "%.1f ms", value);
      break;
   case kBlank:
      std::snprintf(out, size, "%.1f smp", value);
      break;
   case kOctave:
   case kTune:
      std::snprintf(out, size, id == kOctave ? "%+d oct" : "%+d st", static_cast<int>(std::lround(value)));
      break;
   case kBendRange:
      std::snprintf(out, size, "%d st", static_cast<int>(std::lround(value)));
      break;
   case kAttack:
   case kDecay:
   case kRelease:
      std::snprintf(out, size, "%.0f ms", value);
      break;
   case kLevel:
      std::snprintf(out, size, "%.1f dB", value);
      break;
   default:
      std::snprintf(out, size, "%g", value);
      break;
   }
}

// The reverse of formatParam, also accepting plain numbers in the same unit.
inline bool parseParam(clap_id id, const char *text, double &value) {
   while (*text == ' ')
      ++text;
   int count = 0;
   if (const char *const *names = choiceNames(id, count)) {
      for (int i = 0; i < count; ++i)
         if (!std::strcmp(text, names[i])) {
            value = i;
            return true;
         }
   }
   if (id == kFocus && !std::strcmp(text, "Off")) {
      value = 1.0;
      return true;
   }
   double v = 0.0;
   const char *end = nullptr;
   if (!jclap::core::parseNumber(text, v, &end))
      return false;
   while (*end == ' ')
      ++end;
   switch (id) {
   case kMotion:
   case kSize:
   case kDraw:
   case kSpread:
   case kPerspective:
   case kSustain:
   case kEnvToDraw:
   case kVelocity:
   case kPressureAmount:
   case kTimbreAmount:
      value = v / 100.0;
      break;
   case kRate:
      value = rateValue(std::fmax(1e-6, v));
      break;
   case kFocus: {
      // Hz, or kHz with a k.
      const double hz = std::fmax(1.0, (*end == 'k' || *end == 'K') ? v * 1000.0 : v);
      value = std::log(hz / 300.0) / std::log(20000.0 / 300.0);
      break;
   }
   default:
      value = (kParams[id].flags & CLAP_PARAM_IS_STEPPED) ? std::round(v) : v;
      break;
   }
   return true;
}

} // namespace jtrace
