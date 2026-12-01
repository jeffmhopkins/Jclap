# This plugin's version: bump it when the plugin changes (see jclap_plugin_version in cmake/JClap.cmake).
jclap_plugin_version(0.1.0)

jclap_add_plugin(jtrace
   OUTPUT_NAME "JTrace"
   BUNDLE_ID com.jeffmhopkins.jclap.jtrace
   SOURCES src/plugin.cpp src/editor.cpp)
target_include_directories(jtrace PRIVATE src)
target_link_libraries(jtrace PRIVATE jclap::ui jclap::dsp)

# Host-style test of the whole plugin. It never opens the panel, but links it.
jclap_add_test(jtrace-tests SOURCES tests/test_plugin.cpp src/plugin.cpp src/editor.cpp)
target_include_directories(jtrace-tests PRIVATE src)
target_link_libraries(jtrace-tests PRIVATE jclap::ui jclap::dsp)

# The MCP server agents use to make presets (and see them drawn): reads and writes the same preset
# files as the panel. Plain C++, no GUI.
add_executable(jtrace-mcp mcp/server.cpp)
target_include_directories(jtrace-mcp PRIVATE src)
target_link_libraries(jtrace-mcp PRIVATE jclap::ui jclap::dsp)
target_compile_features(jtrace-mcp PRIVATE cxx_std_17)
jclap_add_test(jtrace-mcp-tests SOURCES tests/test_mcp.cpp)
target_include_directories(jtrace-mcp-tests PRIVATE src mcp)
target_link_libraries(jtrace-mcp-tests PRIVATE jclap::ui jclap::dsp)

# Offscreen render of the panel, for docs and visual checks. Needs a GPU (or a software Vulkan driver).
if(JCLAP_BUILD_TOOLS)
   add_executable(jtrace-screenshot tools/screenshot.cpp src/editor.cpp)
   target_include_directories(jtrace-screenshot PRIVATE src)
   target_link_libraries(jtrace-screenshot PRIVATE jclap::ui jclap::dsp)
   jclap_add_screenshot_test(jtrace-screenshot-test TOOL jtrace-screenshot
      REFERENCE ${CMAKE_CURRENT_SOURCE_DIR}/docs/panel.png)
endif()
