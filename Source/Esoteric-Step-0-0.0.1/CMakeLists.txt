cmake_minimum_required(VERSION 3.25)
# Embedded debug symbols avoid the compiler PDB server dependency in this runner.
# Debug information is retained; this does not change the test assertions.
cmake_policy(SET CMP0141 NEW)
set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<$<CONFIG:Debug,RelWithDebInfo>:Embedded>")
project(EsotericStep0 VERSION 0.0.1 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
add_library(ei_core core/SineSource.cpp)
target_include_directories(ei_core PUBLIC core)
if(MSVC)
  target_compile_options(ei_core PRIVATE /W4 /permissive-)
endif()
include(CTest)
if(BUILD_TESTING)
  add_executable(ei_core_tests tests/CoreTests.cpp)
  target_link_libraries(ei_core_tests PRIVATE ei_core)
  add_test(NAME core_contract COMMAND ei_core_tests)
endif()
option(EI_BUILD_APP "Build the JUCE standalone and VST3 smoke test" OFF)
if(EI_BUILD_APP)
  add_subdirectory(external/JUCE)
  juce_add_plugin(EsotericStep0
    COMPANY_NAME "Esoteric Instruments"
    BUNDLE_ID "instruments.esoteric.step0"
    PLUGIN_MANUFACTURER_CODE Esot
    PLUGIN_CODE Es00
    PRODUCT_NAME "Esoteric Step 0"
    IS_SYNTH TRUE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    FORMATS Standalone VST3)
  target_sources(EsotericStep0 PRIVATE app/Plugin.cpp)
  target_compile_definitions(EsotericStep0 PUBLIC
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_ASIO=0
    JUCE_VST3_CAN_REPLACE_VST2=0)
  target_link_libraries(EsotericStep0 PRIVATE ei_core juce::juce_audio_utils
    PUBLIC juce::juce_recommended_warning_flags)
  # JUCE's recommended config target adds /Zi and /MP in its policy scope.
  # Use CMake's normal Debug/Release optimization and embedded symbols here.
  if(MSVC)
    target_compile_options(EsotericStep0 PUBLIC /EHsc /bigobj)
  endif()
endif()
