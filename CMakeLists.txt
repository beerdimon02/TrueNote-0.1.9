cmake_minimum_required(VERSION 3.22)
project(TrueNote VERSION 2.2.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(DEFINED JUCE_DIR_LOCAL)
  add_subdirectory(${JUCE_DIR_LOCAL} JUCE)
else()
  include(FetchContent)
  FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
                       GIT_TAG 8.0.4 GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(JUCE)
endif()

# AAX (Pro Tools) exists on Windows and macOS only; JUCE 8 ships the AAX SDK
set(TN_FORMATS VST3)
if(WIN32 OR APPLE)
  list(APPEND TN_FORMATS AAX)
endif()

juce_add_plugin(TrueNote
    PRODUCT_NAME "TrueNote"
    COMPANY_NAME "TrueNote"
    PLUGIN_MANUFACTURER_CODE Trnt
    PLUGIN_CODE Tn02
    FORMATS ${TN_FORMATS}
    BUNDLE_ID com.truenote.truenote
    AAX_IDENTIFIER com.truenote.truenote
    AAX_CATEGORY PitchShift
    VST3_CATEGORIES Fx "Pitch Shift")

target_sources(TrueNote PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_compile_definitions(TrueNote PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(TrueNote PRIVATE juce::juce_audio_utils juce::juce_dsp
                      PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)

option(TRUENOTE_TESTS "Build the offline test" OFF)
if(TRUENOTE_TESTS)
  add_executable(tntest test/test.cpp)
  target_link_libraries(tntest PRIVATE TrueNote)
  target_include_directories(tntest PRIVATE Source $<TARGET_PROPERTY:TrueNote,INCLUDE_DIRECTORIES>)
  target_compile_definitions(tntest PRIVATE $<TARGET_PROPERTY:TrueNote,COMPILE_DEFINITIONS>)
endif()
