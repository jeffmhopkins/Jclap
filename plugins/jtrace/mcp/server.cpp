// jtrace-mcp: an MCP server (stdio) for agents making JTrace presets. Add it to Claude Code with
//
//    claude mcp add jtrace -- /path/to/jtrace-mcp
//
// It reads one JSON-RPC message a line on stdin and answers each request with one line on stdout
// (see tools.h for what it can do). JTRACE_PRESET_DIR, if set, is the preset folder to use instead
// of the plugin's own.

#include <cstdlib>
#include <iostream>
#include <string>

#include "tools.h"

int main() {
   std::ios::sync_with_stdio(false);
   const char *dir = std::getenv("JTRACE_PRESET_DIR");
   jtrace::mcp::Tools tools(dir && *dir ? std::filesystem::path(dir) : std::filesystem::path());
   std::string line;
   while (std::getline(std::cin, line)) {
      if (line.empty() || line == "\r")
         continue;
      jtrace::mcp::Json message, reply;
      std::string error;
      if (!jtrace::mcp::Json::parse(line, message, error)) {
         reply = jtrace::mcp::Json::object()
                    .set("jsonrpc", "2.0")
                    .set("id", jtrace::mcp::Json())
                    .set("error", jtrace::mcp::Json::object().set("code", -32700).set("message", "Parse error: " + error));
      } else if (message.isArray()) {
         // A batch: each request answered, in an array.
         reply = jtrace::mcp::Json::array();
         for (const auto &m : message.items()) {
            jtrace::mcp::Json r = tools.handle(m);
            if (!r.isNull())
               reply.push(r);
         }
         if (reply.items().empty())
            continue;
      } else {
         reply = tools.handle(message);
         if (reply.isNull())
            continue;
      }
      std::cout << reply.dump() << "\n";
      std::cout.flush();
   }
   return 0;
}
