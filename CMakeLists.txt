cmake_minimum_required(VERSION 3.22)
project(KutijaK77 VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(MSVC)
    add_compile_options(/utf-8 /W3)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.4
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(JUCE)

# Embed Blender-rendered UI assets directly into the standalone executable
juce_add_binary_data(KutijaAssets
    HEADER_NAME "KutijaAssets.h"
    NAMESPACE   KutijaAssets
    SOURCES
        assets/ui/faceplate_base.png
        assets/ui/knob_selector.png
        assets/ui/knob_pot.png
        assets/ui/layout.json
)

set(ENGINE_SOURCES
    src/Engine/Types.h
    src/Engine/SampleMemory.h
    src/Engine/SampleMemory.cpp
    src/Engine/EffectsProcessor.h
    src/Engine/EffectsProcessor.cpp
    src/Engine/Sequencer.h
    src/Engine/Sequencer.cpp
    src/Engine/SmartMediaStore.h
    src/Engine/SmartMediaStore.cpp
    src/Engine/SamplerEngine.h
    src/Engine/SamplerEngine.cpp
)

set(AUDIO_SOURCES
    src/Audio/SystemAudioLoopback.h
    src/Audio/SystemAudioLoopback.cpp
    src/Audio/AudioPreviewPlayer.h
    src/Audio/AudioPreviewPlayer.cpp
)

set(UI_SOURCES
    src/UI/SevenSegDisplay.h
    src/UI/SevenSegDisplay.cpp
    src/UI/HardwareFaceplate.h
    src/UI/HardwareFaceplate.cpp
    src/UI/TopUtilityBar.h
    src/UI/TopUtilityBar.cpp
    src/UI/AudioImportDialog.h
    src/UI/AudioImportDialog.cpp
    src/UI/MainComponent.h
    src/UI/MainComponent.cpp
)

if(WIN32)
    FetchContent_Declare(
        asiosdk
        GIT_REPOSITORY https://github.com/audiosdk/asio.git
        GIT_TAG        main
        GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(asiosdk)
endif()

# Standalone Windows / Linux GUI Application
juce_add_gui_app(KutijaK77
    PRODUCT_NAME "Kutija K-77"
    COMPANY_NAME "VoyagerSquare"
    VERSION      1.6.0
)

target_sources(KutijaK77 PRIVATE
    src/Main.cpp
    ${ENGINE_SOURCES}
    ${AUDIO_SOURCES}
    ${UI_SOURCES}
)

target_include_directories(KutijaK77 PRIVATE src)
if(WIN32)
    target_include_directories(KutijaK77 PRIVATE "${asiosdk_SOURCE_DIR}/common")
endif()

target_compile_definitions(KutijaK77 PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_APPLICATION_NAME_STRING="Kutija K-77"
    JUCE_APPLICATION_VERSION_STRING="1.6.0"
    JUCE_ASIO=$<IF:$<BOOL:${WIN32}>,1,0>
    JUCE_WASAPI=1
    JUCE_DIRECTSOUND=1
    JUCE_ALSA=1
    JUCE_USE_FLAC=1
    JUCE_USE_OGGVORBIS=1
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_USE_WINDOWS_MEDIA_FORMAT=$<IF:$<BOOL:${WIN32}>,1,0>
)

target_link_libraries(KutijaK77 PRIVATE
    KutijaAssets
    juce::juce_gui_extra
    juce::juce_audio_utils
    juce::juce_audio_devices
    juce::juce_audio_formats
    juce::juce_audio_basics
    juce::juce_dsp
    juce::juce_recommended_config_flags
)
if(WIN32)
    target_link_libraries(KutijaK77 PRIVATE ole32)
endif()

# Headless DSP / Engine / Sequencer / SmartMedia Verification Suite
juce_add_console_app(KutijaK77_Tests
    PRODUCT_NAME "KutijaK77_Tests"
)

target_sources(KutijaK77_Tests PRIVATE
    tests/EngineTests.cpp
    ${ENGINE_SOURCES}
    ${AUDIO_SOURCES}
)

target_include_directories(KutijaK77_Tests PRIVATE src)

target_compile_definitions(KutijaK77_Tests PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_FLAC=1
    JUCE_USE_OGGVORBIS=1
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_USE_WINDOWS_MEDIA_FORMAT=$<IF:$<BOOL:${WIN32}>,1,0>
)

target_link_libraries(KutijaK77_Tests PRIVATE
    juce::juce_audio_formats
    juce::juce_audio_basics
    juce::juce_dsp
    juce::juce_data_structures
    juce::juce_events
    juce::juce_core
)
if(WIN32)
    target_link_libraries(KutijaK77_Tests PRIVATE ole32)
endif()
