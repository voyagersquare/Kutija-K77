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

FetchContent_Declare(
    shine
    GIT_REPOSITORY https://github.com/toots/shine.git
    GIT_TAG        main
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(shine)

add_library(shine_mp3 STATIC
    "${shine_SOURCE_DIR}/src/lib/bitstream.c"
    "${shine_SOURCE_DIR}/src/lib/huffman.c"
    "${shine_SOURCE_DIR}/src/lib/info.c"
    "${shine_SOURCE_DIR}/src/lib/kernels.c"
    "${shine_SOURCE_DIR}/src/lib/kernels_arm.c"
    "${shine_SOURCE_DIR}/src/lib/kernels_x86.c"
    "${shine_SOURCE_DIR}/src/lib/l3bitstream.c"
    "${shine_SOURCE_DIR}/src/lib/l3loop.c"
    "${shine_SOURCE_DIR}/src/lib/l3mdct.c"
    "${shine_SOURCE_DIR}/src/lib/l3subband.c"
    "${shine_SOURCE_DIR}/src/lib/layer3.c"
    "${shine_SOURCE_DIR}/src/lib/precomputed_tables.c"
    "${shine_SOURCE_DIR}/src/lib/psy.c"
    "${shine_SOURCE_DIR}/src/lib/resample.c"
    "${shine_SOURCE_DIR}/src/lib/reservoir.c"
    "${shine_SOURCE_DIR}/src/lib/tables.c"
)
set_target_properties(shine_mp3 PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
target_include_directories(shine_mp3 PUBLIC "${shine_SOURCE_DIR}/src/lib")
if(MSVC)
    target_compile_options(shine_mp3 PRIVATE /W0)
else()
    target_compile_options(shine_mp3 PRIVATE -w)
endif()

# Embed Blender-rendered UI assets & K app emblem directly into the standalone executable
juce_add_binary_data(KutijaAssets
    HEADER_NAME "KutijaAssets.h"
    NAMESPACE   KutijaAssets
    SOURCES
        assets/ui/faceplate_base.png
        assets/ui/knob_selector.png
        assets/ui/knob_pot.png
        assets/ui/app_icon.png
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
    src/Audio/SongExporter.h
    src/Audio/SongExporter.cpp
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
    src/UI/SongExportDialog.h
    src/UI/SongExportDialog.cpp
    src/UI/SongArrangerWindow.h
    src/UI/SongArrangerWindow.cpp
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
    VERSION      1.9.0
    ICON_BIG     "${CMAKE_CURRENT_SOURCE_DIR}/assets/ui/app_icon.png"
    ICON_SMALL   "${CMAKE_CURRENT_SOURCE_DIR}/assets/ui/app_icon_small.png"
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
    JUCE_APPLICATION_VERSION_STRING="1.9.0"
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
    shine_mp3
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
    shine_mp3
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
