// The MCP server's tools, called as an agent would: describe, save a preset, read it back, preview
// it, delete it. In a temporary folder, so it never touches the user's presets.

#include <jclap/core/test_host.h>

#include <chrono>
#include <filesystem>
#include <string>

#include "tools.h"

using namespace jtrace;
using namespace jtrace::mcp;

namespace {

Json request(const std::string &method, Json params, int id = 1) {
   return Json::object().set("jsonrpc", "2.0").set("id", id).set("method", method).set("params", std::move(params));
}

Json callTool(Tools &tools, const std::string &name, Json args) {
   return tools.handle(request("tools/call", Json::object().set("name", name).set("arguments", std::move(args))))["result"];
}

std::string firstText(const Json &result) {
   for (const Json &c : result["content"].items())
      if (c["type"].isString() && c["type"].string() == "text")
         return c["text"].string();
   return {};
}

} // namespace

int main() {
   // JSON round trip.
   {
      Json j;
      std::string error;
      JCLAP_CHECK(Json::parse(R"({"a":[1,2.5,"x\né"],"b":{"c":true,"d":null}})", j, error));
      JCLAP_CHECK_EQ(j["a"].items().size(), size_t(3));
      JCLAP_CHECK(j["a"].items()[2].string() == std::string("x\n\xc3\xa9"));
      JCLAP_CHECK(j["b"]["c"].boolean());
      Json again;
      JCLAP_CHECK(Json::parse(j.dump(), again, error));
      JCLAP_CHECK(again.dump() == j.dump());
      JCLAP_CHECK(!Json::parse("{\"a\":", j, error));
   }

   const auto folder = std::filesystem::temp_directory_path() /
                       ("jtrace-mcp-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
   Tools tools(folder);

   // The handshake and the tool list.
   const Json init = tools.handle(request("initialize", Json::object().set("protocolVersion", "2025-06-18")));
   JCLAP_CHECK(init["result"]["serverInfo"]["name"].string() == std::string("jtrace"));
   JCLAP_CHECK(tools.handle(Json::object().set("jsonrpc", "2.0").set("method", "notifications/initialized")).isNull());
   const Json list = tools.handle(request("tools/list", Json::object()));
   JCLAP_CHECK_EQ(list["result"]["tools"].items().size(), size_t(6));
   JCLAP_CHECK(tools.handle(request("nonsense", Json::object())).has("error"));

   // describe names every param and shape.
   const std::string description = firstText(callTool(tools, "describe", Json::object()));
   for (const auto &p : kParams)
      JCLAP_CHECK(description.find(p.name) != std::string::npos);
   JCLAP_CHECK(description.find("Christmas") != std::string::npos);

   // Param names and values, the way an agent writes them.
   JCLAP_CHECK_EQ(Tools::paramByName("env_to_draw"), int(kEnvToDraw));
   JCLAP_CHECK_EQ(Tools::paramByName("Perspective"), int(kPerspective));
   JCLAP_CHECK_EQ(Tools::paramByName("nope"), -1);
   double v = 0.0;
   std::string error;
   JCLAP_CHECK(Tools::valueFor(kShape, Json("Hypercube"), v, error));
   JCLAP_CHECK_EQ(v, 12.0);
   JCLAP_CHECK(Tools::valueFor(kRate, Json("2 Hz"), v, error));
   JCLAP_CHECK(std::fabs(rateHz(v) - 2.0) < 1e-9);
   JCLAP_CHECK(Tools::valueFor(kSize, Json(5.0), v, error));
   JCLAP_CHECK_EQ(v, 1.0); // clamped
   JCLAP_CHECK(!Tools::valueFor(kShape, Json("Teapot"), v, error));

   // Save, list, read back, refuse a duplicate, overwrite, preview, delete.
   Json values = Json::object().set("Shape", "Octahedron").set("Rate", "2 Hz").set("Size", 0.6).set("Poly", "Sum");
   Json saved = callTool(tools, "save_preset", Json::object().set("name", "Agent Octa").set("values", values));
   JCLAP_CHECK(!saved.has("isError"));
   JCLAP_CHECK(std::filesystem::exists(folder / "Agent Octa.jtpreset"));
   jclap::ui::Preset read;
   JCLAP_CHECK(jclap::ui::readPresetFile(folder / "Agent Octa.jtpreset", kPresetFormat, read));
   JCLAP_CHECK_EQ(read.values.size(), size_t(kParamCount));
   JCLAP_CHECK_EQ(read.values[kShape].second, 8.0);
   JCLAP_CHECK_EQ(read.values[kPoly].second, 1.0);
   JCLAP_CHECK(firstText(callTool(tools, "list_presets", Json::object())).find("Agent Octa") != std::string::npos);
   JCLAP_CHECK(firstText(callTool(tools, "get_preset", Json::object().set("name", "Agent Octa"))).find("Octahedron") !=
               std::string::npos);
   JCLAP_CHECK(callTool(tools, "save_preset", Json::object().set("name", "Agent Octa").set("values", values)).has("isError"));
   JCLAP_CHECK(!callTool(tools, "save_preset",
                         Json::object().set("name", "Agent Octa").set("values", values).set("overwrite", true))
                   .has("isError"));
   // Bad names, a factory name, an unknown param.
   JCLAP_CHECK(callTool(tools, "save_preset", Json::object().set("name", "../escape").set("values", values)).has("isError"));
   JCLAP_CHECK(callTool(tools, "save_preset", Json::object().set("name", "Init").set("values", values)).has("isError"));
   JCLAP_CHECK(callTool(tools, "save_preset",
                        Json::object().set("name", "Odd").set("values", Json::object().set("Wobble", 1)))
                  .has("isError"));

   const Json preview = callTool(tools, "preview", Json::object().set("name", "Agent Octa").set("size", 128));
   JCLAP_CHECK(!preview.has("isError"));
   bool image = false;
   for (const Json &c : preview["content"].items())
      if (c["type"].isString() && c["type"].string() == "image") {
         image = true;
         // A PNG, base64: it starts with the signature.
         JCLAP_CHECK(c["data"].string().substr(0, 8) == std::string("iVBORw0K"));
      }
   JCLAP_CHECK(image);
   // A scene previews too, with values given and no saved preset.
   JCLAP_CHECK(!callTool(tools, "preview",
                         Json::object().set("values", Json::object().set("Shape", "Christmas")).set("seconds", 20).set("size", 128))
                   .has("isError"));

   JCLAP_CHECK(!callTool(tools, "delete_preset", Json::object().set("name", "Agent Octa")).has("isError"));
   JCLAP_CHECK(!std::filesystem::exists(folder / "Agent Octa.jtpreset"));
   JCLAP_CHECK(callTool(tools, "delete_preset", Json::object().set("name", "Agent Octa")).has("isError"));

   std::error_code ec;
   std::filesystem::remove_all(folder, ec);
   return jclap::core::testResult();
}
