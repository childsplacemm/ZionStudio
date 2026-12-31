cmake_minimum_required(VERSION 3.22)
if(APPLE OR CMAKE_HOST_APPLE)
  set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Native Apple Silicon target")
  set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS")
endif()
project(ZionStudio VERSION 0.2.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_executable(zion_core_tests Tests/SessionTests.cpp)
enable_testing()
add_test(NAME core COMMAND zion_core_tests)
option(ZION_CORE_ONLY "Build only dependency-free engine tests" OFF)
if(ZION_CORE_ONLY)
  return()
endif()
set(ZION_JUCE_PATH "" CACHE PATH "Optional path to a JUCE 7.0.12 checkout")
if(ZION_JUCE_PATH)
  add_subdirectory("${ZION_JUCE_PATH}" JUCE)
else()
  include(FetchContent)
  FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 7.0.12 GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(JUCE)
endif()
juce_add_gui_app(ZionStudio
  PRODUCT_NAME "Zion Studio"
  COMPANY_NAME "Zion Studio"
  BUNDLE_ID "org.zionstudio.daw"
  MICROPHONE_PERMISSION_ENABLED TRUE
  MICROPHONE_PERMISSION_TEXT "Zion Studio uses the microphone or audio interface to record your audio tracks.")
juce_generate_juce_header(ZionStudio)
target_sources(ZionStudio PRIVATE Source/Main.cpp Source/Session.h)
target_compile_definitions(ZionStudio PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=0)
target_link_libraries(ZionStudio PRIVATE juce::juce_audio_utils juce::juce_gui_extra
    juce::juce_recommended_config_flags juce::juce_recommended_warning_flags
    )
