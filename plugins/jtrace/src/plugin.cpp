// JTrace: an eight-voice MPE synth whose sound is a picture. Its stereo output is an XY drawing (left
// is X, right is Y) for an oscilloscope in XY mode, or the panel's own scope: every note traces a
// line drawing over and over, as many times a second as its pitch, so the shape of the drawing is
// the timbre. Each note draws its own copy of a geometric figure, or its own part of a scene.
//
// On a real scope the notes can't add up (two drawings added point by point are a third, tangled
// one), so by default they take turns on the beam: each draws whole traces for a slice of time, then
// hands over, and the scope's persistence shows them all at once (see process()).

#include <jclap/core/edit_queue.h>
#include <jclap/core/entry.h>
#include <jclap/core/helpers.h>
#include <jclap/core/sample_fifo.h>
#include <jclap/core/spsc_queue.h>
#include <jclap/dsp/denormals.h>
#include <jclap/dsp/math.h>
#include <jclap/ui/clap_gui.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <string>

#include "editor.h"
#include "params.h"
#include "voice.h"

namespace {

using namespace jtrace;

const char *const kFeatures[] = {CLAP_PLUGIN_FEATURE_INSTRUMENT, CLAP_PLUGIN_FEATURE_SYNTHESIZER,
                                 CLAP_PLUGIN_FEATURE_STEREO, nullptr};

constexpr int kVoiceCount = 8;

// A note from the panel to the audio thread.
struct PanelNote {
   enum class Kind : uint8_t { On, Expression, Off } kind;
   int8_t note;
   float velocity, bend, pressure, timbre;
};

// A voice and the note playing on it.
struct Slot {
   TraceVoice voice;
   // Which note this is, to match note-offs and expressions. A note id of -1 means the host gave none.
   int32_t noteId = -1;
   int16_t port = 0, channel = 0, key = -1;
   // MIDI notes take their bend, pressure and timbre from their channel (MPE gives each note its own).
   // CLAP notes get them per note, and also follow their channel's MIDI bend, pressure and CC 74, for
   // hosts that send notes as CLAP events but controllers as MIDI. The panel's notes only per note.
   bool midi = false;
   // A CLAP note that has had its own pressure or brightness expression uses that, not its channel's.
   bool ownPressure = false, ownTimbre = false;
   // Released while the sustain pedal was down: it keeps sounding until the pedal comes up.
   bool sustained = false;
   // Played on the panel: the host never sent it, so it hears no NOTE_END for it, and the panel's
   // note-offs and expressions touch only these.
   bool panel = false;
   double bend = 0.0, pressure = 0.0, timbre = 0.5, volume = 1.0, velocity = 1.0;
   // Per-voice param modulation from the host, added to the param and its global modulation.
   double mod[kParamCount] = {};
   // Its place among the sounding notes (see freeSlotIndex).
   int slotIndex = 0;
   // When it started, in notes started: the newest held note leads with LEAD.
   uint64_t order = 0;
   // When it started, for stealing the oldest.
   uint64_t started = 0;
   bool ended = true; // NOTE_END already sent
};

// Per MIDI channel expression. Bend is -1..1; channel 1 (index 0) is the MPE manager channel, whose
// bend moves every note by up to 2 semitones.
struct ChannelState {
   double bend = 0.0, pressure = 0.0, timbre = 0.5;
   bool sustain = false; // CC 64 at 64 or more
   // Pitch bend range in semitones from RPN 0, or -1 for the default (2 on a plain channel, the MPE
   // Bend Range knob on an MPE note channel).
   double bendRange = -1.0;
   // The RPN that data entry (CC 6 / 38) goes to, from CC 101 / 100; 127/127 is none.
   int rpnMsb = 127, rpnLsb = 127;
};

// A per-note modulation that arrived before its note did (in the same block, or just ahead of it).
struct PendingMod {
   int32_t noteId;
   int16_t port, channel, key;
   clap_id param;
   double amount;
};

// State layout: 4-byte magic, uint32 version, uint32 param count, one double per param in id order,
// then (from version 2) uint32 name length and the preset name. A state from a version with fewer
// params loads them and leaves the rest at their defaults.
constexpr char kStateMagic[4] = {'J', 'T', 'R', 'C'};
constexpr uint32_t kStateVersion = 2;

class JTrace final : public jclap::core::Plugin, public EditorHost {
public:
   static const clap_plugin_descriptor_t descriptor;

   explicit JTrace(const clap_host_t *host) : Plugin(&descriptor, host) {
      for (size_t i = 0; i < kParamCount; ++i) {
         values_[i].store(kParams[i].defaultValue);
         mods_[i].store(0.0);
      }
   }

   bool init() override {
      edits_.init(host());
      hostMenu_.init(host());
      gui_.init(*this);
      gui_.createWindow = [this] { return createEditor(*this); };
      return true;
   }

   bool activate(double sampleRate, uint32_t, uint32_t) override {
      for (int i = 0; i < kVoiceCount; ++i) {
         slots_[i] = Slot{};
         slots_[i].voice.setSampleRate(sampleRate);
         slots_[i].voice.setSeed(0x9e3779b9u * (i + 1));
      }
      for (ChannelState &c : channels_)
         c = ChannelState{};
      mpeMembers_ = 15;
      pendingCount_ = 0;
      sampleRate_ = sampleRate;
      time_ = 0.0;
      output_.setSampleRate(sampleRate);
      output_.reset();
      whole_.setSampleRate(sampleRate);
      whole_.stop();
      for (OutputStage &o : noteOutputs_) {
         o.setSampleRate(sampleRate);
         o.reset();
      }
      beam_.reset();
      publishVoices();
      return true;
   }

   void reset() override {
      whole_.stop();
      for (Slot &s : slots_)
         s.voice.reset();
      for (ChannelState &c : channels_)
         c = ChannelState{};
      mpeMembers_ = 15;
      pendingCount_ = 0;
   }

   // An instrument: notes in, and out the main stereo pair (X, Y), then one pair per note: note N's
   // output is the N-th sounding note (by its place) tracing the whole picture at its own pitch.
   uint32_t audioPortsCount(bool isInput) const override { return isInput ? 0 : 1 + kVoiceCount; }
   bool audioPortsInfo(uint32_t index, bool isInput, clap_audio_port_info_t *info) const override {
      if (isInput || index >= 1 + kVoiceCount)
         return false;
      if (!Plugin::audioPortsInfo(0, isInput, info))
         return false;
      // No input to share a buffer with.
      info->in_place_pair = CLAP_INVALID_ID;
      if (index > 0) {
         info->id = index;
         info->flags = 0; // not the main port
         std::snprintf(info->name, sizeof(info->name), "Note %u (X, Y)", index);
      }
      return true;
   }
   uint32_t notePortsCount(bool isInput) const override { return isInput ? 1 : 0; }
   bool notePortsInfo(uint32_t index, bool isInput, clap_note_port_info_t *info) const override {
      if (!Plugin::notePortsInfo(index, isInput, info))
         return false;
      info->supported_dialects = CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI | CLAP_NOTE_DIALECT_MIDI_MPE;
      info->preferred_dialect = CLAP_NOTE_DIALECT_CLAP;
      return true;
   }

   const void *extension(const char *id) override {
      if (!std::strcmp(id, CLAP_EXT_AUDIO_PORTS))
         return &audioPortsExtension;
      if (!std::strcmp(id, CLAP_EXT_NOTE_PORTS))
         return &notePortsExtension;
      if (!std::strcmp(id, CLAP_EXT_PARAMS))
         return &paramsExtension;
      if (!std::strcmp(id, CLAP_EXT_STATE))
         return &stateExtension;
      return jclap::ui::ClapGui::extensionFor<JTrace, &JTrace::gui_>(id);
   }

   // ---- EditorHost (main thread) ----

   double paramValue(clap_id id) const override { return id < kParamCount ? values_[id].load() : 0.0; }
   // The knobs show global modulation; per-voice modulation differs per note, so it only sounds.
   double paramModulated(clap_id id) const override { return id < kParamCount ? value(id) : 0.0; }
   void beginEdit(clap_id id) override { edits_.begin(id); }
   void setParam(clap_id id, double value) override {
      if (id >= kParamCount)
         return;
      value = std::clamp(value, kParams[id].min, kParams[id].max);
      // A stepped param (Tune, Bend Range) only takes whole values, so the host records whole ones.
      if (kParams[id].flags & CLAP_PARAM_IS_STEPPED)
         value = std::round(value);
      values_[id].store(value);
      edits_.value(id, value);
   }
   void endEdit(clap_id id) override { edits_.end(id); }
   const jclap::ui::HostMenu *hostMenu() const override { return &hostMenu_; }
   void readScope(float *xy, size_t pairs) override { scope_.read(xy, pairs * 2); }
   // While the host isn't processing, the panel's notes wait in the queue. Note-ons and expressions
   // stop going in well before it's full, so the note-offs that follow always fit and no note sticks.
   void noteOn(int note, float velocity) override {
      if (panelNotes_.size() < kPanelReserve)
         panelNotes_.push({PanelNote::Kind::On, static_cast<int8_t>(note), std::max(0.01f, velocity), 0, 0, 0.5f});
   }
   void noteExpression(int note, float bend, float pressure, float timbre) override {
      if (panelNotes_.size() < kPanelReserve)
         panelNotes_.push({PanelNote::Kind::Expression, static_cast<int8_t>(note), 0, bend, pressure, timbre});
   }
   void noteOff(int note) override { panelNotes_.push({PanelNote::Kind::Off, static_cast<int8_t>(note), 0, 0, 0, 0}); }
   void voices(std::vector<Voice> &out) const override {
      out.clear();
      for (const Shown &s : shown_) {
         const int note = s.note.load();
         if (note >= 0)
            out.push_back({note, s.bend.load(), s.pressure.load(), s.timbre.load()});
      }
   }

   std::string presetName() const override { return presetName_; }
   void setPresetName(const std::string &name) override { presetName_ = name; }
   void drawing(std::vector<int> &places) const override {
      places.clear();
      for (const Shown &s : shown_) {
         const int place = s.part.load();
         if (place >= 0)
            places.push_back(place);
      }
   }
   Trace trace() const override { return {traceSamples_.load(), traceJumps_.load(), traceRefresh_.load()}; }
   void envelopes(std::vector<EnvState> &out) const override {
      out.clear();
      for (const Shown &s : shown_) {
         const int stage = s.envStage.load();
         if (stage >= 0)
            out.push_back({stage, s.envLevel.load(), s.envFrom.load()});
      }
   }

   // ---- params ----

   uint32_t paramsCount() const override { return kParamCount; }

   bool paramsInfo(uint32_t index, clap_param_info_t *info) const override {
      if (index >= kParamCount)
         return false;
      jclap::core::fillParamInfo(kParams[index], info);
      return true;
   }

   bool paramsValue(clap_id id, double *value) const override {
      if (id >= kParamCount)
         return false;
      *value = values_[id].load();
      return true;
   }

   bool paramsValueToText(clap_id id, double value, char *out, uint32_t size) const override {
      if (id >= kParamCount)
         return false;
      formatParam(id, value, out, size);
      return true;
   }

   bool paramsTextToValue(clap_id id, const char *text, double *value) const override {
      return id < kParamCount && parseParam(id, text, *value);
   }

   // Called while not processing, so only params apply; notes wait for process().
   void paramsFlush(const clap_input_events_t *in, const clap_output_events_t *out) override {
      const uint32_t n = in->size(in);
      for (uint32_t i = 0; i < n; ++i) {
         const clap_event_header_t *h = in->get(in, i);
         if (h->type == CLAP_EVENT_PARAM_VALUE || h->type == CLAP_EVENT_PARAM_MOD)
            handleEvent(h, out);
      }
      edits_.drain(out);
   }

   // ---- state ----

   bool stateSave(const clap_ostream_t *stream) override {
      const uint32_t version = kStateVersion, count = kParamCount;
      if (!jclap::core::writeAll(stream, kStateMagic, 4) || !jclap::core::writeAll(stream, &version, 4) ||
          !jclap::core::writeAll(stream, &count, 4))
         return false;
      for (size_t i = 0; i < kParamCount; ++i) {
         const double v = values_[i].load();
         if (!jclap::core::writeAll(stream, &v, sizeof(v)))
            return false;
      }
      const uint32_t nameLength = static_cast<uint32_t>(std::min<size_t>(presetName_.size(), 255));
      return jclap::core::writeAll(stream, &nameLength, sizeof(nameLength)) &&
             jclap::core::writeAll(stream, presetName_.data(), nameLength);
   }

   bool stateLoad(const clap_istream_t *stream) override {
      char magic[4];
      uint32_t version = 0, count = 0;
      if (!jclap::core::readAll(stream, magic, 4) || std::memcmp(magic, kStateMagic, 4) ||
          !jclap::core::readAll(stream, &version, 4) || version < 1 || version > kStateVersion ||
          !jclap::core::readAll(stream, &count, 4))
         return false;
      // Params past ours are from a newer version, and ignored.
      double v[kParamCount];
      for (size_t i = 0; i < kParamCount; ++i)
         v[i] = kParams[i].defaultValue;
      for (uint32_t i = 0; i < count; ++i) {
         double d;
         if (!jclap::core::readAll(stream, &d, sizeof(d)) || !std::isfinite(d))
            return false;
         if (i < kParamCount)
            v[i] = d;
      }
      // Version 1 has no name: it was whatever the settings were, not a preset.
      uint32_t nameLength = 0;
      char name[256];
      if (version >= 2) {
         if (!jclap::core::readAll(stream, &nameLength, sizeof(nameLength)) || nameLength >= sizeof(name) ||
             !jclap::core::readAll(stream, name, nameLength))
            return false;
         presetName_.assign(name, nameLength);
      } else {
         presetName_.clear();
      }
      for (size_t i = 0; i < kParamCount; ++i)
         values_[i].store(std::clamp(v[i], kParams[i].min, kParams[i].max));
      if (auto *hostParams = hostExtension<clap_host_params_t>(CLAP_EXT_PARAMS))
         hostParams->rescan(host(), CLAP_PARAM_RESCAN_VALUES);
      return true;
   }

   // ---- audio thread ----

   clap_process_status process(const clap_process_t *proc) override {
      jclap::dsp::ScopedNoDenormals noDenormals;
      edits_.drain(proc->out_events);
      blockFrames_ = proc->frames_count;
      PanelNote p;
      while (panelNotes_.pop(p))
         handlePanelNote(p, proc->out_events);
      // The panel may have moved a knob since the last block.
      dirty_ = true;

      float *left = nullptr, *right = nullptr;
      if (proc->audio_outputs_count > 0 && proc->audio_outputs[0].data32 && proc->audio_outputs[0].channel_count > 0) {
         left = proc->audio_outputs[0].data32[0];
         right = proc->audio_outputs[0].channel_count > 1 ? proc->audio_outputs[0].data32[1] : nullptr;
      }
      // The per-note outputs the host has connected.
      float *noteLeft[kVoiceCount] = {}, *noteRight[kVoiceCount] = {};
      bool anyNoteOut = false;
      for (uint32_t p = 1; p < proc->audio_outputs_count && p <= uint32_t(kVoiceCount); ++p) {
         const clap_audio_buffer_t &b = proc->audio_outputs[p];
         if (b.data32 && b.channel_count > 0) {
            noteLeft[p - 1] = b.data32[0];
            noteRight[p - 1] = b.channel_count > 1 ? b.data32[1] : nullptr;
            anyNoteOut = true;
         }
      }
      noteOutsUsed_ = anyNoteOut;

      // Events are sample accurate: render up to each one, then apply it.
      const clap_input_events_t *in = proc->in_events;
      const uint32_t eventCount = in->size(in), frames = proc->frames_count;
      uint32_t next = 0;
      for (uint32_t start = 0; start < frames;) {
         while (next < eventCount && in->get(in, next)->time <= start)
            handleEvent(in->get(in, next++), proc->out_events);
         const uint32_t end = next < eventCount ? std::min(frames, in->get(in, next)->time) : frames;
         // Only when something every voice hears has changed; a note's own events configure it.
         if (dirty_) {
            configureVoices();
            dirty_ = false;
         }
         for (uint32_t i = start; i < end; ++i) {
            float x = 0.0f, y = 0.0f;
            renderFrame(x, y);
            output_.process(x, y);
            if (left)
               left[i] = x;
            if (right)
               right[i] = y;
            scopeFrame_[0] = x;
            scopeFrame_[1] = y;
            scope_.write(scopeFrame_, 2);
            if (anyNoteOut)
               renderNoteOutputs(i, noteLeft, noteRight);
         }
         start = std::max(end, start + 1);
      }
      // Events at or after the last frame.
      while (next < eventCount)
         handleEvent(in->get(in, next++), proc->out_events);

      for (Slot &s : slots_)
         if (!s.voice.isActive())
            endNote(s, proc->out_events, frames > 0 ? frames - 1 : 0);
      publishVoices();
      blockFrames_ = 0;
      // Per-note modulation that never found its note this block isn't kept for later notes.
      pendingCount_ = 0;
      // With every voice silent there's nothing to render until the next event.
      for (const Slot &s : slots_)
         if (s.voice.isActive())
            return CLAP_PROCESS_CONTINUE;
      return CLAP_PROCESS_SLEEP;
   }

private:
   // One output frame: X and Y, before the output level.
   // The newest note still held, or else the newest sounding: with MONO, its pitch is the one heard.
   int leadVoice() const {
      int lead = -1;
      for (int pass = 0; pass < 2 && lead < 0; ++pass)
         for (int v = 0; v < kVoiceCount; ++v) {
            const TraceVoice &tv = slots_[v].voice;
            if (tv.isActive() && (pass == 1 || !tv.isReleasing()) &&
                (lead < 0 || slots_[v].order > slots_[lead].order))
               lead = v;
         }
      return lead;
   }

   void renderFrame(float &x, float &y) {
      bool active[kVoiceCount], wrapped[kVoiceCount];
      for (int v = 0; v < kVoiceCount; ++v) {
         active[v] = slots_[v].voice.isActive();
         wrapped[v] = active[v] && slots_[v].voice.step(time_);
      }
      if (whole_.active())
         whole_.step(time_);
      time_ += 1.0 / sampleRate_;
      if (!share_) {
         // SUM: every note's drawing added together, the classic oscilloscope-music way. Two notes
         // make a third, tangled picture, and on a real scope that is what shows too.
         for (Slot &s : slots_)
            if (s.voice.isActive()) {
               float px, py;
               s.voice.point(px, py);
               x += px;
               y += py;
            }
         return;
      }
      struct Voices {
         Slot *slots;
         TraceVoice &operator[](int i) { return slots[i].voice; }
      } voices{slots_};
      if (mono_) {
         // A scene is drawn whole; a figure, every note's copy.
         const int lead = leadVoice();
         if (whole_.active()) {
            if (lead >= 0)
               whole_.point(slots_[lead].voice.phase(), slots_[lead].voice.increment(), x, y);
         } else {
            monoPoint(voices, active, kVoiceCount, lead, x, y);
         }
         monoFocus_.process(lead >= 0 ? slots_[lead].voice.smoothing() : 1.0f, x, y);
         return;
      }
      // SHARE: the notes take turns on the beam (see BeamShare).
      // With LEAD, the newest note still held keeps the beam longer each time round.
      const int beam = beam_.next(voices, active, wrapped, kVoiceCount);
      if (beam >= 0)
         slots_[beam].voice.point(x, y);
   }

   // Each per-note output: the voice in that place (its slot index) leading a MONO trace of every
   // sounding note's picture, at its own pitch. Silent while no note holds that place.
   void renderNoteOutputs(uint32_t i, float *const *noteLeft, float *const *noteRight) {
      bool active[kVoiceCount];
      for (int v = 0; v < kVoiceCount; ++v)
         active[v] = slots_[v].voice.isActive();
      struct Voices {
         Slot *slots;
         TraceVoice &operator[](int k) { return slots[k].voice; }
      } voices{slots_};
      for (int place = 0; place < kVoiceCount; ++place) {
         if (!noteLeft[place] && !noteRight[place])
            continue;
         int lead = -1;
         for (int v = 0; v < kVoiceCount && lead < 0; ++v)
            if (active[v] && slots_[v].slotIndex == place)
               lead = v;
         float x = 0.0f, y = 0.0f;
         if (lead >= 0) {
            if (whole_.active())
               whole_.point(slots_[lead].voice.phase(), slots_[lead].voice.increment(), x, y);
            else
               monoPoint(voices, active, kVoiceCount, lead, x, y);
            noteFocus_[place].process(slots_[lead].voice.smoothing(), x, y);
         }
         noteOutputs_[place].process(x, y);
         if (noteLeft[place])
            noteLeft[place][i] = x;
         if (noteRight[place])
            noteRight[place][i] = y;
      }
   }

   // Every sounding voice takes the current params, and its note's bend, pressure and timbre.
   void configureVoices() {
      output_.configure([this](clap_id id) { return value(id); });
      share_ = choice(kPoly) != 1;
      mono_ = choice(kPoly) == 2;
      beam_.setSlice(value(kSlice) / 1000.0, sampleRate_);
      for (OutputStage &o : noteOutputs_)
         o.configure([this](clap_id id) { return value(id); });
      // MONO and the per-note outputs draw a scene whole.
      whole_.configure(settingsFrom([this](clap_id id) { return value(id); }), mono_ || noteOutsUsed_, time_);
      for (Slot &s : slots_) {
         if (s.voice.isActive())
            configure(s);
      }
   }

   void configure(Slot &s) {
      s.voice.configure(settings(s));
      s.voice.setPitch(pitchOf(s));
      s.voice.setExpression(pressureOf(s), timbreOf(s));
      s.voice.setGain(gainOf(s));
   }

   // The output takes the level; a voice's own level modulation scales just that voice (its picture's
   // size), up to the param's 0 dB top like any other. Velocity takes away up to its amount.
   double gainOf(const Slot &s) const {
      const double velocity = 1.0 - value(kVelocity, &s) * (1.0 - s.velocity);
      return velocity * s.volume * jclap::dsp::dbToGain(value(kLevel, &s) - value(kLevel));
   }

   // A param as a voice hears it: the value, plus global and per-voice modulation, clamped.
   double value(clap_id id, const Slot *s = nullptr) const {
      const double v = values_[id].load() + mods_[id].load() + (s ? s->mod[id] : 0.0);
      return std::clamp(v, kParams[id].min, kParams[id].max);
   }
   int choice(clap_id id, const Slot *s = nullptr) const { return static_cast<int>(value(id, s) + 0.5); }

   VoiceSettings settings(const Slot &slot) const {
      return settingsFrom([&](clap_id id) { return value(id, &slot); });
   }

   // An MPE lower zone: channel 1 manages, channels 2..mpeMembers_+1 each carry their own notes.
   // It's on (all 15 channels) until an MPE Configuration Message says otherwise; with a zone of 0
   // every channel is a plain MIDI channel.
   bool isMember(int channel) const { return channel >= 1 && channel <= mpeMembers_; }
   bool zoneOn() const { return mpeMembers_ > 0; }
   double bendRange(int channel) const {
      const double r = channels_[channel].bendRange;
      return r >= 0.0 ? r : isMember(channel) ? value(kBendRange) : 2.0;
   }

   double pitchOf(const Slot &s) const {
      double bend = s.bend;
      if (!s.panel) {
         // In a zone the manager channel's bend moves every note, and a note channel's moves its own
         // notes; a plain channel's bend moves its own notes.
         if (isMember(s.channel))
            bend += channels_[0].bend * bendRange(0) + channels_[s.channel].bend * bendRange(s.channel);
         else
            bend += channels_[s.channel].bend * bendRange(s.channel);
      }
      return s.key + 12.0 * std::round(value(kOctave, &s)) + std::round(value(kTune, &s)) + bend;
   }
   double pressureOf(const Slot &s) const {
      return s.panel || s.ownPressure ? s.pressure : channels_[s.channel].pressure;
   }
   double timbreOf(const Slot &s) const { return s.panel || s.ownTimbre ? s.timbre : channels_[s.channel].timbre; }

   // The sustain pedal holds a host note when it's down on the note's channel or the manager channel.
   bool pedalDown(const Slot &s) const {
      return !s.panel && (channels_[s.channel].sustain || (isMember(s.channel) && channels_[0].sustain));
   }

   // The channels a channel-wide message on `channel` reaches: its own, or every channel in the zone
   // when it comes on the manager channel.
   bool reaches(int channel, const Slot &s) const {
      return s.channel == channel || (channel == 0 && zoneOn() && isMember(s.channel));
   }

   // Data entry for the RPN picked with CC 101 / 100. RPN 0 is the channel's pitch bend range
   // (semitones on CC 6, cents on CC 38). RPN 6 on channel 1 is the MPE Configuration Message: how
   // many channels after it carry notes, with their bend ranges back to the MPE defaults.
   void dataEntry(int channel, bool msb, int v) {
      ChannelState &c = channels_[channel];
      if (c.rpnMsb != 0)
         return;
      if (c.rpnLsb == 0) {
         const double semitones = msb ? v : std::floor(std::max(0.0, c.bendRange));
         const double cents = msb ? 0.0 : v;
         c.bendRange = std::min(96.0, semitones + cents / 100.0);
         dirty_ = true;
      }
      else if (c.rpnLsb == 6 && channel == 0 && msb) {
         mpeMembers_ = std::min(v, 15);
         for (ChannelState &m : channels_)
            m.bendRange = -1.0;
         dirty_ = true;
      }
   }

   // Lets go of the notes the pedal is holding on the channels `channel` reaches, unless another
   // pedal still holds them.
   void releasePedalled(int channel, int16_t port) {
      for (Slot &s : slots_)
         if (s.sustained && !s.panel && s.voice.isActive() && s.port == port && reaches(channel, s) && !pedalDown(s)) {
            s.sustained = false;
            s.voice.release();
         }
   }
   // A host note-off: let go now, or when the pedal comes up.
   void releaseHost(Slot &s) {
      if (pedalDown(s))
         s.sustained = true;
      else
         s.voice.release();
   }

   void handleEvent(const clap_event_header_t *h, const clap_output_events_t *out) {
      if (h->space_id != CLAP_CORE_EVENT_SPACE_ID)
         return;
      switch (h->type) {
      case CLAP_EVENT_PARAM_VALUE: {
         auto *ev = reinterpret_cast<const clap_event_param_value_t *>(h);
         // A NaN would get past the clamp and silence the synth for good.
         if (ev->param_id < kParamCount && std::isfinite(ev->value)) {
            values_[ev->param_id].store(std::clamp(ev->value, kParams[ev->param_id].min, kParams[ev->param_id].max));
            dirty_ = true;
         }
         break;
      }
      case CLAP_EVENT_PARAM_MOD: {
         // An amount added to the param: for every voice when no note is named, else for the voices
         // it names (Bitwig's polyphonic modulators send one per note id).
         auto *ev = reinterpret_cast<const clap_event_param_mod_t *>(h);
         if (ev->param_id >= kParamCount || !std::isfinite(ev->amount))
            break;
         dirty_ = true;
         if (ev->note_id == -1 && ev->key == -1 && ev->channel == -1) {
            mods_[ev->param_id].store(ev->amount);
            break;
         }
         bool found = false;
         for (Slot &s : slots_)
            if (hostMatches(s, ev->note_id, ev->port_index, ev->channel, ev->key)) {
               s.mod[ev->param_id] = ev->amount;
               found = true;
            }
         // Sent with or just before its note-on (as hosts may for a note's starting value): kept
         // until the end of the block for the note to pick up.
         if (!found && pendingCount_ < kMaxPending)
            pending_[pendingCount_++] = {ev->note_id, ev->port_index, ev->channel, ev->key, ev->param_id, ev->amount};
         break;
      }
      case CLAP_EVENT_NOTE_ON: {
         auto *ev = reinterpret_cast<const clap_event_note_t *>(h);
         startNote(ev->note_id, ev->port_index, ev->channel, ev->key, ev->velocity, false, out, h->time);
         break;
      }
      case CLAP_EVENT_NOTE_OFF:
      case CLAP_EVENT_NOTE_CHOKE: {
         auto *ev = reinterpret_cast<const clap_event_note_t *>(h);
         // A choke naming nothing is a panic, and cuts the panel's notes too.
         const bool all =
            h->type == CLAP_EVENT_NOTE_CHOKE && ev->note_id == -1 && ev->key == -1 && ev->channel == -1;
         for (Slot &s : slots_) {
            if (!(all ? s.voice.isActive() : hostMatches(s, ev->note_id, ev->port_index, ev->channel, ev->key)))
               continue;
            if (h->type == CLAP_EVENT_NOTE_CHOKE) {
               s.voice.reset();
               endNote(s, out, h->time);
            } else {
               releaseHost(s);
            }
         }
         break;
      }
      case CLAP_EVENT_NOTE_EXPRESSION: {
         auto *ev = reinterpret_cast<const clap_event_note_expression_t *>(h);
         if (!std::isfinite(ev->value))
            break;
         for (Slot &s : slots_) {
            if (!hostMatches(s, ev->note_id, ev->port_index, ev->channel, ev->key))
               continue;
            switch (ev->expression_id) {
            // Clamped to the ranges CLAP gives them.
            case CLAP_NOTE_EXPRESSION_TUNING:
               s.bend = std::clamp(ev->value, -120.0, 120.0);
               break;
            case CLAP_NOTE_EXPRESSION_PRESSURE:
               s.pressure = std::clamp(ev->value, 0.0, 1.0);
               s.ownPressure = true;
               break;
            case CLAP_NOTE_EXPRESSION_BRIGHTNESS:
               s.timbre = std::clamp(ev->value, 0.0, 1.0);
               s.ownTimbre = true;
               break;
            case CLAP_NOTE_EXPRESSION_VOLUME:
               s.volume = std::clamp(ev->value, 0.0, 4.0);
               break;
            default:
               break;
            }
            configure(s);
         }
         break;
      }
      case CLAP_EVENT_MIDI: {
         // MPE gives each note its own channel (2..16), so its bend, channel pressure and CC 74
         // (timbre) are that note's alone. Plain MIDI on channel 1 bends every note by +/-2. CLAP
         // notes on the channel follow these too (see Slot::midi).
         auto *ev = reinterpret_cast<const clap_event_midi_t *>(h);
         const int status = ev->data[0] & 0xF0, channel = ev->data[0] & 0x0F;
         ChannelState &c = channels_[channel];
         if (status == 0x90 && ev->data[2] > 0) {
            startNote(-1, ev->port_index, channel, ev->data[1], ev->data[2] / 127.0, true, out, h->time);
         } else if (status == 0x80 || status == 0x90) {
            for (Slot &s : slots_)
               if (s.midi && matches(s, -1, ev->port_index, channel, ev->data[1]))
                  releaseHost(s);
         } else if (status == 0xE0) {
            c.bend = ((ev->data[2] << 7 | ev->data[1]) - 8192) / 8192.0;
            dirty_ = true;
         } else if (status == 0xD0) {
            c.pressure = ev->data[1] / 127.0;
            dirty_ = true;
         } else if (status == 0xA0) {
            // Polyphonic aftertouch: that one MIDI note's pressure.
            for (Slot &s : slots_)
               if (s.midi && matches(s, -1, ev->port_index, channel, ev->data[1])) {
                  s.pressure = ev->data[2] / 127.0;
                  s.ownPressure = true;
                  configure(s);
               }
         } else if (status == 0xB0 && ev->data[1] == 74) {
            c.timbre = ev->data[2] / 127.0;
            dirty_ = true;
         } else if (status == 0xB0 && ev->data[1] == 64) {
            // Sustain: up lets go of the notes it was holding, unless the other pedal that applies
            // (this channel's or the manager channel's) is still down.
            c.sustain = ev->data[2] >= 64;
            if (!c.sustain)
               releasePedalled(channel, ev->port_index);
         } else if (status == 0xB0 && (ev->data[1] == 101 || ev->data[1] == 100)) {
            (ev->data[1] == 101 ? c.rpnMsb : c.rpnLsb) = ev->data[2];
         } else if (status == 0xB0 && (ev->data[1] == 6 || ev->data[1] == 38)) {
            dataEntry(channel, ev->data[1] == 6, ev->data[2]);
         } else if (status == 0xB0 && ev->data[1] == 121) {
            // Reset All Controllers: bend, pressure, CC 74 and the pedal back to rest, on the
            // channels it reaches, and the notes the pedal held let go.
            for (int ch = 0; ch < 16; ++ch)
               if (ch == channel || (channel == 0 && zoneOn() && isMember(ch))) {
                  ChannelState &r = channels_[ch];
                  r.bend = r.pressure = 0.0;
                  r.timbre = 0.5;
                  r.sustain = false;
                  r.rpnMsb = r.rpnLsb = 127;
               }
            releasePedalled(channel, ev->port_index);
            dirty_ = true;
         } else if (status == 0xB0 && (ev->data[1] == 120 || ev->data[1] == 123)) {
            // All sound off cuts, all notes off releases: the host's notes on that channel, or on
            // every channel when it comes on the manager channel (1), as for the MPE zone. The
            // panel's notes are its own. Both lift the pedal too, so a stop mid-pedal doesn't leave
            // every later note held.
            for (int ch = 0; ch < 16; ++ch)
               if (ch == channel || (channel == 0 && zoneOn() && isMember(ch)))
                  channels_[ch].sustain = false;
            for (Slot &s : slots_) {
               if (s.panel || !s.voice.isActive() || s.port != ev->port_index || !reaches(channel, s))
                  continue;
               // Both also let go of notes the pedal is holding.
               s.sustained = false;
               if (ev->data[1] == 120) {
                  s.voice.reset();
                  endNote(s, out, h->time);
               } else {
                  s.voice.release();
               }
            }
         }
         break;
      }
      default:
         break;
      }
   }

   void handlePanelNote(const PanelNote &p, const clap_output_events_t *out) {
      if (p.kind == PanelNote::Kind::On) {
         // Stealing a host note's voice still tells the host that note ended.
         startNote(-1, 0, 0, p.note, p.velocity, false, out, 0, true);
         return;
      }
      for (Slot &s : slots_) {
         if (!s.panel || !matches(s, -1, 0, 0, p.note))
            continue;
         if (p.kind == PanelNote::Kind::Off) {
            s.voice.release();
         } else {
            s.bend = p.bend;
            s.pressure = p.pressure;
            s.timbre = p.timbre;
         }
      }
   }

   static bool matches(const Slot &s, int32_t noteId, int16_t port, int16_t channel, int16_t key) {
      if (!s.voice.isActive())
         return false;
      if (noteId != -1)
         return s.noteId == noteId;
      return (key == -1 || s.key == key) && (channel == -1 || s.channel == channel) && (port == -1 || s.port == port);
   }

   // matches() for the host's events, which never touch the panel's notes.
   static bool hostMatches(const Slot &s, int32_t noteId, int16_t port, int16_t channel, int16_t key) {
      return !s.panel && matches(s, noteId, port, channel, key);
   }

   void startNote(int32_t noteId, int16_t port, int16_t channel, int16_t key, double velocity, bool midi,
                  const clap_output_events_t *out, uint32_t time, bool panel = false) {
      // A CLAP note at velocity 0 is still a note (MIDI's "velocity 0 is note off" was handled before
      // this), so it plays, as quietly as velocity makes it, and ends like any other.
      if (key < 0 || key > 127 || channel < 0 || channel > 15 || !std::isfinite(velocity))
         return;
      velocity = std::clamp(velocity, 0.0, 1.0);
      Slot &s = pickSlot(port, channel, key, panel);
      // A different note taking this voice has ended, as far as the host is concerned. (MIDI and
      // panel notes have no id, so compare where they are too.) So has one that fell silent earlier
      // in this block, before the end-of-block scan could report it.
      if (!s.voice.isActive() ||
          s.noteId != noteId || s.key != key || s.channel != channel || s.port != port || s.panel != panel)
         endNote(s, out, time);
      s.noteId = noteId;
      s.port = port;
      s.channel = channel;
      s.key = key;
      s.midi = midi;
      s.panel = panel;
      s.ownPressure = s.ownTimbre = s.sustained = false;
      s.bend = 0.0;
      s.pressure = 0.0;
      s.timbre = 0.5;
      s.volume = 1.0;
      s.velocity = velocity;
      s.started = ++clock_;
      s.ended = false;
      for (double &m : s.mod)
         m = 0.0;
      for (int i = 0; i < pendingCount_; ++i) {
         const PendingMod &m = pending_[i];
         if (!panel && (m.noteId != -1 ? m.noteId == noteId
                                       : (m.key == -1 || m.key == key) && (m.channel == -1 || m.channel == channel) &&
                                             (m.port == -1 || m.port == port)))
            s.mod[m.param] = m.amount;
      }
      // Its place among the sounding notes: the lowest one free. A retrigger keeps its own.
      if (!s.voice.isActive())
         s.slotIndex = freeSlotIndex(&s);
      s.order = ++notesStarted_;
      configure(s);
      s.voice.start(pitchOf(s), gainOf(s), s.slotIndex, key, time_);
   }

   // The same note if it is still sounding, else a free voice, else the quietest releasing (or
   // pedal-held) one, else the oldest.
   Slot &pickSlot(int16_t port, int16_t channel, int16_t key, bool panel) {
      for (Slot &s : slots_)
         if (s.voice.isActive() && s.key == key && s.channel == channel && s.port == port && s.panel == panel)
            return s;
      for (Slot &s : slots_)
         if (!s.voice.isActive())
            return s;
      Slot *best = nullptr;
      // Notes only the sustain pedal is holding count as let go: steal those before a key still down.
      for (Slot &s : slots_)
         if ((s.voice.isReleasing() || s.sustained) && (!best || s.voice.level() < best->voice.level()))
            best = &s;
      if (best)
         return *best;
      best = &slots_[0];
      for (Slot &s : slots_)
         if (s.started < best->started)
            best = &s;
      return *best;
   }

   // Tells the host a note has finished, once.
   void endNote(Slot &s, const clap_output_events_t *out, uint32_t time) {
      if (s.ended)
         return;
      s.ended = true;
      if (!out || s.panel)
         return;
      // A host event timed past the block still ends its note inside it.
      time = std::min(time, blockFrames_ > 0 ? blockFrames_ - 1 : 0);
      clap_event_note_t ev{};
      ev.header = {sizeof(ev), time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_NOTE_END, 0};
      ev.note_id = s.noteId;
      ev.port_index = s.port;
      ev.channel = s.channel;
      ev.key = s.key;
      out->try_push(out, &ev.header);
   }

   // The lowest place (0, 1, ...) no other sounding note has: which part of a scene a note draws,
   // and where its copy of a geometric figure sits.
   int freeSlotIndex(const Slot *except) const {
      for (int index = 0; index < kVoiceCount; ++index) {
         bool taken = false;
         for (const Slot &o : slots_)
            if (&o != except && o.voice.isActive() && o.slotIndex == index)
               taken = true;
         if (!taken)
            return index;
      }
      return 0;
   }

   // Copies the held notes and envelopes where the panel can read them.
   void publishVoices() {
      for (int i = 0; i < kVoiceCount; ++i) {
         const Slot &s = slots_[i];
         const bool held = s.voice.isActive() && !s.voice.isReleasing();
         shown_[i].note.store(held ? s.key : -1);
         shown_[i].bend.store(static_cast<float>(pitchOf(s) - s.key - 12.0 * std::round(value(kOctave, &s)) -
                                                 std::round(value(kTune, &s))));
         shown_[i].pressure.store(static_cast<float>(pressureOf(s)));
         shown_[i].timbre.store(static_cast<float>(timbreOf(s)));
         // Idle (or a silent voice) maps to -1; attack, decay, sustain, release to 0..3.
         shown_[i].envStage.store(s.voice.isActive() ? static_cast<int>(s.voice.envStage()) - 1 : -1);
         shown_[i].envLevel.store(s.voice.level());
         shown_[i].envFrom.store(s.voice.envReleaseFrom());
         const Part *part = s.voice.part();
         shown_[i].part.store(s.voice.isActive() && part ? s.slotIndex : -1);
      }
      // The beam's workload. Sharing, a note's picture is redrawn once every note has had its turn
      // (each keeps the beam a slice, or a whole trace, whichever is longer, but at most 30 ms past
      // its slice); summed, every trace is redrawn at its own pitch.
      const double slice = value(kSlice) / 1000.0 * sampleRate_;
      double fewest = 0.0, cycle = 0.0;
      int jumps = 0;
      for (const Slot &s : slots_) {
         if (!s.voice.isActive())
            continue;
         const double samples = s.voice.samplesPerTrace();
         fewest = fewest == 0.0 ? samples : std::min(fewest, samples);
         jumps += s.voice.gaps();
         cycle = share_ ? cycle + std::min(std::max(slice, samples), slice + 0.03 * sampleRate_)
                        : std::max(cycle, samples);
      }
      // MONO: the whole picture is drawn in one trace of the lead note.
      if (mono_) {
         const int lead = leadVoice();
         fewest = cycle = lead >= 0 ? slots_[lead].voice.samplesPerTrace() : 0.0;
      }
      traceSamples_.store(static_cast<float>(fewest));
      traceJumps_.store(jumps);
      traceRefresh_.store(cycle > 0.0 ? static_cast<float>(sampleRate_ / cycle) : 0.0f);
   }

   std::atomic<double> values_[kParamCount];
   // Global modulation from the host, written by the audio thread.
   std::atomic<double> mods_[kParamCount];
   jclap::core::EditQueue edits_;
   jclap::ui::HostMenu hostMenu_;
   // The preset last loaded or saved (main thread).
   std::string presetName_ = "Init";

   // Audio thread.
   Slot slots_[kVoiceCount];
   ChannelState channels_[16];
   uint64_t clock_ = 0;
   double sampleRate_ = 48000.0;
   // Seconds since activation: the clock free-running pictures move by.
   double time_ = 0.0;
   OutputStage output_;
   bool share_ = true, mono_ = false;
   Focus monoFocus_;
   WholeScene whole_;
   bool noteOutsUsed_ = false;
   // The per-note outputs: each note's own trace drawing every note's picture (as MONO does), so
   // each output is one clean pitch with the whole picture.
   OutputStage noteOutputs_[kVoiceCount];
   Focus noteFocus_[kVoiceCount];
   uint64_t notesStarted_ = 0;
   BeamShare beam_;
   float scopeFrame_[2] = {};

   // Shared with the panel.
   struct Shown {
      std::atomic<int> note{-1};
      std::atomic<float> bend{0.0f}, pressure{0.0f}, timbre{0.5f};
      std::atomic<int> envStage{-1}, part{-1};
      std::atomic<float> envLevel{0.0f}, envFrom{0.0f};
   };
   Shown shown_[kVoiceCount];
   std::atomic<float> traceSamples_{0.0f}, traceRefresh_{0.0f};
   std::atomic<int> traceJumps_{0};
   // The MPE lower zone's size (see isMember), set by an MPE Configuration Message.
   int mpeMembers_ = 15;
   static constexpr int kMaxPending = 32;
   PendingMod pending_[kMaxPending];
   int pendingCount_ = 0;
   // Something every voice hears changed since they were last configured.
   bool dirty_ = true;
   // This block's length, while it runs; 0 outside a block.
   uint32_t blockFrames_ = 0;
   jclap::core::SpscQueue<PanelNote> panelNotes_;
   static constexpr size_t kPanelReserve = decltype(panelNotes_)::capacity() - 128;
   // The output's X and Y, interleaved, for the panel's scope.
   jclap::core::SampleFifo<16384> scope_;

   // Last, so the panel closes before the state it reads goes away.
   jclap::ui::ClapGui gui_;
};

const clap_plugin_descriptor_t JTrace::descriptor = {
   CLAP_VERSION_INIT,
   "com.jeffmhopkins.jclap.jtrace",
   "JTrace",
   "jeffmhopkins",
   "https://github.com/jeffmhopkins/Jclap",
   "",
   "",
   JCLAP_PLUGIN_VERSION,
   "An XY oscilloscope synth: every note traces its own animated line drawing, in stereo for a real scope",
   kFeatures,
};

} // namespace

JCLAP_ENTRY(JTrace)
