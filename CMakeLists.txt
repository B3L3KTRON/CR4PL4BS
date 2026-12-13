cmake_minimum_required(VERSION 3.22)

# ---------------------------------------------------------------------------
#  Product name — change it here and everything follows.
# ---------------------------------------------------------------------------
set(PRODUCT_NAME "CR4PL4BS" CACHE STRING "Product name")

# Must be set BEFORE project(), otherwise the build machine's macOS becomes the minimum
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Universal binary")

project(CR4PL4BS VERSION 0.3.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# JUCE: use a local checkout if present, otherwise fetch it
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt")
    add_subdirectory(JUCE)
elseif(DEFINED JUCE_DIR AND EXISTS "${JUCE_DIR}/CMakeLists.txt")
    add_subdirectory(${JUCE_DIR} JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.9 GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

juce_add_gui_app(Cr4pl4bs
    PRODUCT_NAME "${PRODUCT_NAME}"
    COMPANY_NAME "B3L3KTRON"
    BUNDLE_ID "com.b3l3ktron.cr4pl4bs"
    VERSION ${PROJECT_VERSION}
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Resources/icon_1024.png"
    ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/Resources/icon_128.png"
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Live input is recorded into the loopers and processed by the modules."
    HARDENED_RUNTIME_ENABLED TRUE
    HARDENED_RUNTIME_OPTIONS com.apple.security.device.audio-input)

juce_generate_juce_header(Cr4pl4bs)

target_sources(Cr4pl4bs PRIVATE
    Source/app/Main.cpp
    Source/app/MainComponent.cpp)

target_include_directories(Cr4pl4bs PRIVATE Source)

target_compile_definitions(Cr4pl4bs PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:Cr4pl4bs,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:Cr4pl4bs,JUCE_VERSION>"
    CRL_PRODUCT_NAME="${PRODUCT_NAME}")

target_link_libraries(Cr4pl4bs PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_devices
    juce::juce_audio_formats
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------------------
#  Offline DSP tests (no JUCE): renders every module, checks NaN/clip/silence
# ---------------------------------------------------------------------------
add_executable(RenderTest Tests/RenderTest.cpp)
target_include_directories(RenderTest PRIVATE Source)
enable_testing()
add_test(NAME render COMMAND RenderTest WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/out)
