cmake_minimum_required(VERSION 3.25)
# Embedded debug symbols, as in ACID CORE: no dependency on the compiler PDB server.
cmake_policy(SET CMP0141 NEW)
set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<$<CONFIG:Debug,RelWithDebInfo>:Embedded>")
project(PercussionLab VERSION 0.4.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(PL_BUILD_APP "Build the JUCE adapter, standalone, VST3 and adapter tests" ON)
option(PL_TEST_NATIVE "Include tests that create native windows" ON)
set(PL_JUCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/external/JUCE" CACHE PATH "JUCE 9.0.6 source tree")

# ---- JUCE-free core: plain C++17, no JUCE include path or link ----
add_library(perc_core STATIC core/ClickVoice.cpp core/ClickVoice.h core/StepClock.h core/HostGrid.h
  core/VoiceShape.h core/MasterBus.h core/DrumKit.h core/SamplePlayer.h core/TestSounds.h core/TestSounds.cpp core/DrumMachine.h core/DrumMachine.cpp core/MidiInput.h core/LiveState.h)
target_include_directories(perc_core PUBLIC core)
if(MSVC)
  target_compile_options(perc_core PRIVATE /W4 /permissive-)
endif()

include(CTest)
if(BUILD_TESTING)
  add_executable(perc_clock_tests tests/StepClockTests.cpp)
  target_link_libraries(perc_clock_tests PRIVATE perc_core)
  add_test(NAME clock_contract COMMAND perc_clock_tests)

  add_executable(perc_click_tests tests/ClickVoiceTests.cpp tests/TestMain.h)
  target_link_libraries(perc_click_tests PRIVATE perc_core)
  add_test(NAME click_voice_contract COMMAND perc_click_tests)

  add_executable(perc_drum_tests tests/DrumTests.cpp tests/TestMain.h)
  target_link_libraries(perc_drum_tests PRIVATE perc_core)
  add_test(NAME drum_machine_contract COMMAND perc_drum_tests)
  add_executable(perc_master_tests tests/MasterTests.cpp tests/TestMain.h)
  target_link_libraries(perc_master_tests PRIVATE perc_core)
  add_test(NAME master_bus_contract COMMAND perc_master_tests)
  add_executable(perc_live_tests tests/LiveTests.cpp tests/TestMain.h)
  target_link_libraries(perc_live_tests PRIVATE perc_core)
  add_test(NAME live_state_contract COMMAND perc_live_tests)
  add_executable(perc_shape_tests tests/ShapeTests.cpp tests/TestMain.h)
  target_link_libraries(perc_shape_tests PRIVATE perc_core)
  add_test(NAME voice_shape_contract COMMAND perc_shape_tests)

  if(MSVC)
    target_compile_options(perc_clock_tests PRIVATE /W4 /permissive-)
    target_compile_options(perc_click_tests PRIVATE /W4 /permissive-)
    target_compile_options(perc_drum_tests PRIVATE /W4 /permissive-)
    target_compile_options(perc_live_tests PRIVATE /W4 /permissive-)
    target_compile_options(perc_shape_tests PRIVATE /W4 /permissive-)
    target_compile_options(perc_master_tests PRIVATE /W4 /permissive-)
  endif()
endif()

# Evidence for "the core is free of JUCE": print what the core targets see.
foreach(target perc_core perc_clock_tests perc_click_tests perc_drum_tests perc_shape_tests perc_master_tests perc_live_tests)
  if(TARGET ${target})
    get_target_property(includes ${target} INCLUDE_DIRECTORIES)
    get_target_property(links ${target} LINK_LIBRARIES)
    message(STATUS "JUCE-free check: ${target} INCLUDE_DIRECTORIES=${includes} LINK_LIBRARIES=${links}")
  endif()
endforeach()

# ---- JUCE adapter: standalone and VST3 ----
if(PL_BUILD_APP)
  add_subdirectory("${PL_JUCE_DIR}" "${CMAKE_BINARY_DIR}/JUCE")
  juce_add_plugin(PercussionLab
    VERSION 0.4.0
    COMPANY_NAME "Esoteric Instruments"
    BUNDLE_ID "instruments.esoteric.percussionlab"
    PLUGIN_MANUFACTURER_CODE Esot
    PLUGIN_CODE Pc01
    PRODUCT_NAME "PERCUSSION LAB"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    FORMATS Standalone VST3)
  target_sources(PercussionLab PRIVATE app/PercussionProcessor.cpp app/PercussionProcessor.h
    app/PercussionEditor.cpp app/PercussionEditor.h app/LivePanel.cpp app/LivePanel.h)
  target_include_directories(PercussionLab PRIVATE app)
  target_compile_definitions(PercussionLab PUBLIC
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_ASIO=0 JUCE_VST3_CAN_REPLACE_VST2=0)
  target_link_libraries(PercussionLab PRIVATE perc_core juce::juce_audio_utils
    PUBLIC juce::juce_recommended_warning_flags)
  if(MSVC)
    target_compile_options(PercussionLab PUBLIC /EHsc /bigobj)
  endif()

  if(BUILD_TESTING)
    foreach(test_src IN ITEMS Adapter Panel)
      string(TOLOWER "${test_src}" test_name)
      set(test_target "perc_${test_name}_tests")
      add_executable(${test_target} tests/${test_src}Tests.cpp tests/AudioThreadWatch.h tests/TestMain.h)
      target_link_libraries(${test_target} PRIVATE PercussionLab perc_core)
      target_include_directories(${test_target} PRIVATE app $<TARGET_PROPERTY:PercussionLab,INCLUDE_DIRECTORIES>)
      target_compile_definitions(${test_target} PRIVATE $<TARGET_PROPERTY:PercussionLab,COMPILE_DEFINITIONS>
      PL_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests")
    endforeach()
    add_test(NAME live_panel COMMAND perc_panel_tests)
    if(NOT PL_TEST_NATIVE)
      set(panel_test_args --headless)
    endif()
    add_test(NAME adapter_smoke COMMAND perc_adapter_tests ${panel_test_args})

    # The built VST3, loaded from its bundle by JUCE's plug-in host.
    add_executable(perc_vst3_tests tests/Vst3Tests.cpp tests/TestMain.h)
    target_link_libraries(perc_vst3_tests PRIVATE juce::juce_audio_formats juce::juce_audio_processors juce::juce_recommended_warning_flags)
    target_compile_definitions(perc_vst3_tests PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_STANDALONE_APPLICATION=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
      NOMINMAX PL_VERSION="${PROJECT_VERSION}" PL_VST3_PATH="$<TARGET_GENEX_EVAL:PercussionLab_VST3,$<TARGET_PROPERTY:PercussionLab_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>"
      PL_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests")
    if(MSVC)
      target_compile_options(perc_vst3_tests PRIVATE /EHsc /bigobj)
    endif()
    add_dependencies(perc_vst3_tests PercussionLab_VST3)
    add_test(NAME vst3_in_a_host COMMAND perc_vst3_tests ${panel_test_args})
  endif()
endif()
