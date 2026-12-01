#pragma once

// The JTrace MCP server's tools: what an agent can do to make presets. The server (server.cpp) only
// moves JSON-RPC messages; everything it answers comes from Tools::handle(), which tests call too.
//
// Presets are the same files the panel's SAVE writes (jclap::ui's preset format), in the same folder,
// so a preset an agent saves shows in the plugin's preset menu the next time it opens.

#include <jclap/ui/presets.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <string>
#include <vector>

#include "json.h"
#include "params.h"
#include "png.h"
#include "presets.h"
#include "render.h"
#include "shapes.h"

namespace jtrace::mcp {

constexpr const char *kProtocolVersion = "2025-06-18";

// A preset's values, one per param, for writePresetFile.
class Values : public jclap::ui::ParamAccess {
public:
   std::vector<double> v = defaultValues();
   double paramValue(clap_id id) const override { return id < v.size() ? v[id] : 0.0; }
   void beginEdit(clap_id) override {}
   void setParam(clap_id id, double value) override {
      if (id < v.size())
         v[id] = value;
   }
   void endEdit(clap_id) override {}
};

class Tools {
public:
   // `folder` is where user presets live; empty for the plugin's own (userPresetFolder).
   explicit Tools(std::filesystem::path folder = {})
      : folder_(folder.empty() ? jclap::ui::userPresetFolder(kPresetFormat) : std::move(folder)) {}

   const std::filesystem::path &folder() const { return folder_; }

   // Answers one JSON-RPC message. Null for a notification (no reply).
   Json handle(const Json &message) {
      const Json &id = message["id"];
      const std::string method = message["method"].isString() ? message["method"].string() : "";
      if (!message.has("id")) // a notification
         return Json();
      if (method == "initialize") {
         Json result = Json::object();
         const Json &asked = message["params"]["protocolVersion"];
         result.set("protocolVersion", asked.isString() ? asked.string() : kProtocolVersion);
         result.set("capabilities", Json::object().set("tools", Json::object()));
         result.set("serverInfo", Json::object().set("name", "jtrace").set("version", JCLAP_PLUGIN_VERSION));
         result.set("instructions",
                    "Makes presets for JTrace, an XY oscilloscope synth whose sound is a moving line drawing. Call "
                    "describe first for every parameter and shape, preview to see what settings draw, and "
                    "save_preset to add one to the plugin's preset menu.");
         return reply(id, result);
      }
      if (method == "ping")
         return reply(id, Json::object());
      if (method == "tools/list")
         return reply(id, Json::object().set("tools", toolList()));
      if (method == "tools/call") {
         const std::string name = message["params"]["name"].isString() ? message["params"]["name"].string() : "";
         const Json &args = message["params"]["arguments"];
         return reply(id, call(name, args.isObject() ? args : Json::object()));
      }
      return Json::object()
         .set("jsonrpc", "2.0")
         .set("id", id)
         .set("error", Json::object().set("code", -32601).set("message", "Method not found: " + method));
   }

   // One tool call's result: content, and isError when it failed.
   Json call(const std::string &name, const Json &args) {
      std::string error;
      Json content = Json::array();
      bool ok = false;
      if (name == "describe")
         ok = describe(content);
      else if (name == "list_presets")
         ok = listPresets(content);
      else if (name == "get_preset")
         ok = getPreset(args, content, error);
      else if (name == "save_preset")
         ok = savePreset(args, content, error);
      else if (name == "delete_preset")
         ok = deletePreset(args, content, error);
      else if (name == "preview")
         ok = preview(args, content, error);
      else
         error = "No tool named " + name;
      Json result = Json::object();
      if (!ok) {
         content = Json::array().push(text(error));
         result.set("isError", true);
      }
      result.set("content", content);
      return result;
   }

   // A param by name: its own ("Env to Draw"), with any case, spaces, dashes or underscores.
   static int paramByName(const std::string &name) {
      const auto squash = [](const std::string &s) {
         std::string out;
         for (char c : s)
            if (std::isalnum(static_cast<unsigned char>(c)))
               out += char(std::tolower(static_cast<unsigned char>(c)));
         return out;
      };
      const std::string want = squash(name);
      for (const auto &p : kParams)
         if (squash(p.name) == want)
            return int(p.id);
      // A few short names the panel uses.
      static const std::pair<const char *, int> kAliases[] = {
         {"persp", kPerspective}, {"envdraw", kEnvToDraw}, {"bend", kBendRange}, {"bendrange", kBendRange}};
      for (const auto &[alias, id] : kAliases)
         if (want == alias)
            return id;
      return -1;
   }

   // A value for a param: a number in the param's own units (as describe gives), or text as the
   // plugin shows it ("2 Hz", "Christmas", "50%").
   static bool valueFor(int id, const Json &v, double &out, std::string &error) {
      const auto &p = kParams[id];
      if (v.isNumber()) {
         out = v.number();
      } else if (v.isBool()) {
         out = v.boolean() ? 1.0 : 0.0;
      } else if (v.isString()) {
         if (!parseParam(clap_id(id), v.string().c_str(), out)) {
            error = std::string("Can't read \"") + v.string() + "\" for " + p.name;
            return false;
         }
      } else {
         error = std::string("A value for ") + p.name + " must be a number or text";
         return false;
      }
      if (!std::isfinite(out)) {
         error = std::string("A value for ") + p.name + " must be finite";
         return false;
      }
      out = std::clamp(out, p.min, p.max);
      if (p.flags & CLAP_PARAM_IS_STEPPED)
         out = std::round(out);
      return true;
   }

private:
   static Json reply(const Json &id, Json result) {
      return Json::object().set("jsonrpc", "2.0").set("id", id).set("result", std::move(result));
   }
   static Json text(const std::string &s) { return Json::object().set("type", "text").set("text", s); }

   static Json schema(Json properties, std::vector<std::string> required = {}) {
      Json s = Json::object().set("type", "object").set("properties", std::move(properties));
      if (!required.empty()) {
         Json r = Json::array();
         for (auto &k : required)
            r.push(k);
         s.set("required", r);
      }
      return s;
   }
   static Json prop(const char *type, const char *description) {
      return Json::object().set("type", type).set("description", description);
   }

   static Json toolList() {
      Json tools = Json::array();
      const auto tool = [&](const char *name, const char *description, Json inputSchema) {
         tools.push(Json::object().set("name", name).set("description", description).set("inputSchema", inputSchema));
      };
      tool("describe",
           "Everything needed to write a JTrace preset: each parameter (name, range, default, units, choices), "
           "every shape and scene with its layers, and how notes, animation and the beam work.",
           schema(Json::object()));
      tool("list_presets", "The factory presets and the user's own, by category.", schema(Json::object()));
      tool("get_preset", "A preset's settings: every parameter's value and how the plugin shows it.",
           schema(Json::object().set("name", prop("string", "The preset's name, factory or user.")), {"name"}));
      tool("save_preset",
           "Saves a user preset the plugin lists in its preset menu. Starts from `base` (a preset name, Init by "
           "default) and sets `values`: parameter names to numbers in the parameter's units, or to text as the "
           "plugin shows it (\"2 Hz\", \"Christmas\", \"50%\").",
           schema(Json::object()
                     .set("name", prop("string", "The new preset's name (letters, digits, spaces and - _ ( ) . ' & +)."))
                     .set("values", prop("object", "Parameter name to value, e.g. {\"Shape\": \"Cube\", \"Rate\": \"2 Hz\", \"Size\": 0.7}."))
                     .set("base", prop("string", "The preset to start from (default Init)."))
                     .set("overwrite", prop("boolean", "Replace a user preset of the same name (default false).")),
                  {"name", "values"}));
      tool("delete_preset", "Deletes one of the user's presets (factory presets can't be deleted).",
           schema(Json::object().set("name", prop("string", "The user preset's name.")), {"name"}));
      tool("preview",
           "Plays settings offline and returns a PNG of what an XY oscilloscope shows: the notes held from the start, "
           "the picture `seconds` in. Give a preset `name`, or `base` and `values` as for save_preset, to see a preset "
           "before saving it.",
           schema(Json::object()
                     .set("name", prop("string", "A preset to preview."))
                     .set("base", prop("string", "The preset to start from (default Init)."))
                     .set("values", prop("object", "Parameter name to value, on top of the preset."))
                     .set("notes", prop("array", "MIDI notes held, up to 8 (default: C3 E3 G3, or all 8 layers of a scene)."))
                     .set("seconds", prop("number", "How far into the animation (and a scene's journey), default 4."))
                     .set("size", prop("number", "Image size in pixels, 128 to 768 (default 384)."))));
      return tools;
   }

   static std::string formatted(clap_id id, double v) {
      char buf[64];
      formatParam(id, v, buf, sizeof(buf));
      return buf;
   }

   bool describe(Json &content) const {
      std::string s =
         "JTrace is an eight-voice XY oscilloscope synth. Its stereo output is a drawing: left is X, right is Y, "
         "for a scope in XY mode or the panel's own scope. Each note traces its picture as many times a second as "
         "its pitch (so lower notes draw finer and sound lower), and the shape of the picture is the timbre.\n\n"
         "Geometric shapes: every note draws its own copy, each drifting, breathing and turning in its own way, "
         "placed apart by Spread. Scenes: a 3D wireframe world a camera drifts through on a loop; each note draws "
         "one layer of it (Pick Order: the first note the first layer, and so on; Pick Key: C, C#, D... pick the "
         "layers in turn from C). Poly Share makes the notes take turns on the beam so each picture stays whole on a "
         "real scope; Sum adds them (oscilloscope-music style, tangled pictures). Animate Morph glides through a "
         "shape's frames at Rate frames a second, Step jumps, Freeze holds. Motion speeds every part's own movement "
         "and a scene's journey. The envelope sets each note's size; Env to Draw hands it over to how much of the "
         "picture is drawn, so it sketches itself in.\n\nParameters (value in the param's units; text like the "
         "display is accepted too):\n";
      for (const auto &p : kParams) {
         int count = 0;
         const char *const *names = choiceNames(p.id, count);
         char line[512];
         if (names) {
            std::string list;
            for (int i = 0; i < count; ++i)
               list += (i ? ", " : "") + std::to_string(i) + "=" + names[i];
            std::snprintf(line, sizeof(line), "- %s: choice, default %s. %s\n", p.name, names[int(p.defaultValue)],
                          list.c_str());
         } else {
            std::snprintf(line, sizeof(line), "- %s: %g to %g, default %g (%s)%s\n", p.name, p.min, p.max,
                          p.defaultValue, formatted(p.id, p.defaultValue).c_str(),
                          p.id == kRate ? ". Stored 0..1 on a log scale; give it as text, e.g. \"2 Hz\" (0.05 to 20 Hz)" :
                          p.id == kFocus ? ". 1 is off; lower softens the beam (text in Hz works)" :
                          (p.flags & CLAP_PARAM_IS_STEPPED) ? ", whole numbers" : "");
         }
         s += line;
      }
      s += "\nShapes:\n";
      const auto &figs = figures();
      for (size_t i = 0; i < figs.size(); ++i) {
         const Figure &f = figs[i];
         s += "- " + std::to_string(i) + " " + f.name;
         if (f.scene) {
            s += " (scene; layers by note: ";
            for (size_t k = 0; k < f.parts.size(); ++k)
               s += (k ? ", " : "") + f.parts[k].name;
            s += "; the journey loops every " + std::to_string(int(f.journey.size() * f.secondsPerKey)) +
                 " s at Motion 100%)";
         } else {
            s += " (" + std::to_string(f.parts[0].frames.size()) + (f.parts[0].frames.size() == 1 ? " frame)" : " frames)");
         }
         s += "\n";
      }
      s += "\nUser presets are saved in " + folder_.string() + ".\n";
      content.push(text(s));
      return true;
   }

   std::vector<Preset> userPresets() const {
      jclap::ui::PresetFormat f = kPresetFormat;
      std::vector<Preset> out;
      std::error_code ec;
      if (!std::filesystem::is_directory(folder_, ec))
         return out;
      for (const auto &entry : std::filesystem::directory_iterator(folder_, ec)) {
         if (entry.path().extension() != f.extension)
            continue;
         Preset p;
         if (jclap::ui::readPresetFile(entry.path(), f, p))
            out.push_back(p);
      }
      std::sort(out.begin(), out.end(), [](const Preset &a, const Preset &b) { return a.name < b.name; });
      return out;
   }

   // A preset by name, factory first, then the user's. Its values filled out to every param.
   bool findPreset(const std::string &name, Values &out, bool &user) const {
      for (const Preset &p : factoryPresets())
         if (p.name == name) {
            for (const auto &[id, v] : p.values)
               out.setParam(id, v);
            user = false;
            return true;
         }
      for (const Preset &p : userPresets())
         if (p.name == name) {
            out.v = defaultValues();
            for (const auto &[id, v] : p.values)
               out.setParam(id, v);
            user = true;
            return true;
         }
      return false;
   }

   bool listPresets(Json &content) const {
      std::string s = "Factory presets:\n";
      std::string category;
      for (const Preset &p : factoryPresets()) {
         if (p.category != category) {
            category = p.category;
            s += "  " + category + ":";
         }
         s += " " + p.name + ";";
         s += "";
      }
      // Line breaks between categories.
      std::string tidy;
      for (size_t i = 0; i < s.size(); ++i) {
         tidy += s[i];
         if (s[i] == ';' && i + 3 < s.size() && s[i + 1] == ' ' && s[i + 2] == ' ')
            tidy += '\n';
      }
      tidy += "\nUser presets:";
      const auto user = userPresets();
      if (user.empty())
         tidy += " none yet";
      for (const Preset &p : user)
         tidy += "\n  " + p.name;
      content.push(text(tidy));
      return true;
   }

   bool getPreset(const Json &args, Json &content, std::string &error) const {
      const std::string name = args["name"].isString() ? args["name"].string() : "";
      Values values;
      bool user = false;
      if (!findPreset(name, values, user)) {
         error = "No preset named \"" + name + "\" (list_presets lists them)";
         return false;
      }
      std::string s = name + (user ? " (user preset)\n" : " (factory preset)\n");
      for (const auto &p : kParams)
         s += std::string("- ") + p.name + ": " + formatted(p.id, values.v[p.id]) + " (" +
              Json(values.v[p.id]).dump() + ")\n";
      content.push(text(s));
      return true;
   }

   static bool goodName(const std::string &name) {
      if (name.empty() || name.size() > 64 || name.front() == ' ' || name.back() == ' ' || name.front() == '.')
         return false;
      for (char c : name)
         if (!(std::isalnum(static_cast<unsigned char>(c)) || std::string(" -_().'&+").find(c) != std::string::npos))
            return false;
      return true;
   }

   // Values from `base` and `values` in args.
   bool build(const Json &args, Values &out, std::string &error) const {
      const std::string base = args["base"].isString() ? args["base"].string() : "Init";
      bool user = false;
      if (!findPreset(base, out, user)) {
         error = "No preset named \"" + base + "\" to start from";
         return false;
      }
      const Json &values = args["values"];
      if (!values.isNull() && !values.isObject()) {
         error = "values must be an object of parameter names to values";
         return false;
      }
      for (const auto &[key, v] : values.members()) {
         const int id = paramByName(key);
         if (id < 0) {
            error = "No parameter named \"" + key + "\" (describe lists them)";
            return false;
         }
         double d = 0.0;
         if (!valueFor(id, v, d, error))
            return false;
         out.v[id] = d;
      }
      return true;
   }

   bool savePreset(const Json &args, Json &content, std::string &error) const {
      const std::string name = args["name"].isString() ? args["name"].string() : "";
      if (!goodName(name)) {
         error = "A preset name is 1 to 64 letters, digits, spaces and - _ ( ) . ' & +, not starting or ending "
                 "with a space";
         return false;
      }
      for (const Preset &p : factoryPresets())
         if (p.name == name) {
            error = "\"" + name + "\" is a factory preset's name; pick another";
            return false;
         }
      Values values;
      if (!build(args, values, error))
         return false;
      const std::filesystem::path file = folder_ / (name + kPresetFormat.extension);
      std::error_code ec;
      const bool overwrite = args["overwrite"].isBool() && args["overwrite"].boolean();
      if (std::filesystem::exists(file, ec) && !overwrite) {
         error = "A user preset named \"" + name + "\" already exists; pass overwrite: true to replace it";
         return false;
      }
      if (!jclap::ui::writePresetFile(file, kPresetFormat, values)) {
         error = "Couldn't write " + file.string();
         return false;
      }
      std::string s = "Saved \"" + name + "\" to " + file.string() +
                      ". It shows under User in JTrace's preset menu the next time the menu opens.\nSettings that "
                      "differ from Init:\n";
      const auto defaults = defaultValues();
      for (const auto &p : kParams)
         if (std::fabs(values.v[p.id] - defaults[p.id]) > 1e-9)
            s += std::string("- ") + p.name + ": " + formatted(p.id, values.v[p.id]) + "\n";
      content.push(text(s));
      return true;
   }

   bool deletePreset(const Json &args, Json &content, std::string &error) const {
      const std::string name = args["name"].isString() ? args["name"].string() : "";
      if (!goodName(name)) {
         error = "No user preset named \"" + name + "\"";
         return false;
      }
      const std::filesystem::path file = folder_ / (name + kPresetFormat.extension);
      std::error_code ec;
      if (!std::filesystem::remove(file, ec)) {
         error = "No user preset named \"" + name + "\"";
         return false;
      }
      content.push(text("Deleted the user preset \"" + name + "\"."));
      return true;
   }

   bool preview(const Json &args, Json &content, std::string &error) const {
      Values values;
      Json source = args;
      if (args["name"].isString()) {
         // A named preset, with any values on top of it.
         source.set("base", args["name"]);
      }
      if (!build(source, values, error))
         return false;
      OfflineRender r;
      const int shape = int(std::lround(values.v[kShape]));
      const Figure &fig = figures()[std::clamp(shape, 0, int(figures().size()) - 1)];
      if (args["notes"].isArray()) {
         for (const Json &n : args["notes"].items())
            if (n.isNumber() && n.number() >= 0 && n.number() <= 127 && r.notes.size() < 8)
               r.notes.push_back(int(n.number()));
      } else if (fig.scene) {
         r.notes = {48, 50, 52, 53, 55, 57, 59, 60};
      } else {
         r.notes = {48, 52, 55};
      }
      if (r.notes.empty()) {
         error = "notes must hold MIDI notes 0 to 127";
         return false;
      }
      r.seconds = args["seconds"].isNumber() ? std::clamp(args["seconds"].number(), 0.1, 600.0) : 4.0;
      const int size = args["size"].isNumber() ? std::clamp(int(args["size"].number()), 128, 768) : 384;
      const std::vector<float> xy = renderXY(values.v, r);
      const std::vector<uint8_t> png = encodePng(rasterize(xy, size), size, size);
      content.push(Json::object().set("type", "image").set("data", base64(png)).set("mimeType", "image/png"));
      std::string notes;
      for (int n : r.notes)
         notes += (notes.empty() ? "" : " ") + std::to_string(n);
      char line[256];
      std::snprintf(line, sizeof(line), "%s, notes %s held, %.1f s in. Left is X, right is Y.", fig.name.c_str(),
                    notes.c_str(), r.seconds);
      content.push(text(line));
      return true;
   }

   std::filesystem::path folder_;
};

} // namespace jtrace::mcp
