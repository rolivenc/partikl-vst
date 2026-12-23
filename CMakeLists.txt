cmake_minimum_required(VERSION 3.22)

project(PARTIKL VERSION 1.0.1 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "")
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
endif()

# JUCE: use a local checkout if given (-DJUCE_DIR=/path/to/JUCE), else download 8.0.15
include(FetchContent)
if(JUCE_DIR)
    add_subdirectory(${JUCE_DIR} JUCE EXCLUDE_FROM_ALL)
else()
    FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
                              GIT_TAG 8.0.15 GIT_SHALLOW ON)
    FetchContent_MakeAvailable(JUCE)
endif()

juce_add_binary_data(PartiklAssets SOURCES
    Assets/partikl_logo.png Assets/partikl_mark.png
    Assets/PoppinsLight.ttf Assets/PoppinsRegular.ttf Assets/PoppinsMedium.ttf Assets/PoppinsBold.ttf)
set_target_properties(PartiklAssets PROPERTIES POSITION_INDEPENDENT_CODE ON)

# PFFFT: fast SIMD FFT for Windows / Linux (macOS uses Apple's vDSP through JUCE) - see Source/RealFFT.h
if(NOT APPLE)
    add_library(partikl_pffft STATIC Source/ThirdParty/pffft/src/pffft.c Source/ThirdParty/pffft/src/pffft_common.c)
    target_include_directories(partikl_pffft PRIVATE Source/ThirdParty/pffft/include Source/ThirdParty/pffft/include/pffft Source/ThirdParty/pffft/src)
    target_compile_definitions(partikl_pffft PUBLIC PFFFT_STATIC_DEFINE)      # Windows: built in, not a separate DLL
    set_target_properties(partikl_pffft PROPERTIES POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)
    target_compile_options(partikl_pffft PRIVATE $<IF:$<C_COMPILER_ID:MSVC>,/w,-w>)
    set(PARTIKL_FFT_LIB partikl_pffft)
endif()

juce_add_plugin(PARTIKL
    COMPANY_NAME "Soundkiller"
    COMPANY_COPYRIGHT "Copyright (c) 2026 Rafael Olivencia (Soundkiller). All rights reserved."
    PLUGIN_MANUFACTURER_CODE Sndk
    PLUGIN_CODE Prtk
    FORMATS VST3 Standalone
    PRODUCT_NAME "PARTIKL"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Fx
    NEEDS_CURL TRUE                  # Linux: licence activation talks to Gumroad over HTTPS (macOS / Windows use the OS)
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(PARTIKL PRIVATE
    Source/PluginProcessor.cpp Source/PluginProcessor.h
    Source/PluginEditor.cpp    Source/PluginEditor.h
    Source/SpectralEngine.cpp  Source/SpectralEngine.h
    Source/HarmonicTuning.h Source/RealFFT.h Source/FastMath.h Source/StereoDelay.h Source/ZeroLatencyPath.h Source/PresetManager.h
    Source/License/License.cpp Source/License/License.h Source/License/LicenseCore.h Source/License/LicenseConfig.h
    Source/UI/Theme.h Source/UI/Controls.h Source/UI/Popups.h Source/UI/Visuals.h Source/UI/Keybed.h Source/UI/SpectrumView.h Source/UI/ParamWatch.h
    Source/UI/KeyChordDock.h Source/UI/ActivationOverlay.h Source/UI/PirateNotice.h)

target_compile_definitions(PARTIKL PUBLIC
    JUCE_WEB_BROWSER=0 JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0 JUCE_REPORT_APP_USAGE=0)

option(PARTIKL_SHOW_FPS "Draw an fps / paint-time readout in the spectrum view" OFF)
if(PARTIKL_SHOW_FPS)
    target_compile_definitions(PARTIKL PUBLIC PARTIKL_SHOW_FPS=1)
endif()

# (no LTO: it made the link step very slow for no audible benefit)
target_link_libraries(PARTIKL
    PRIVATE PartiklAssets ${PARTIKL_FFT_LIB} juce::juce_audio_utils juce::juce_dsp juce::juce_cryptography
    PUBLIC  juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# ---- headless DSP + processor tests:  cmake --build . --target PartiklTests ----
juce_add_console_app(PartiklTests PRODUCT_NAME "PartiklTests")
target_sources(PartiklTests PRIVATE Tests/EngineTests.cpp Source/SpectralEngine.cpp)
target_compile_definitions(PartiklTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(PartiklTests PRIVATE ${PARTIKL_FFT_LIB} juce::juce_dsp juce::juce_cryptography juce::juce_recommended_config_flags)

# ---- whole-plugin tests (windows, licence state, latency, automation):  HOME=$(mktemp -d) ./PartiklPluginTests ----
juce_add_console_app(PartiklPluginTests PRODUCT_NAME "PartiklPluginTests")
set_target_properties(PartiklPluginTests PROPERTIES EXCLUDE_FROM_ALL ON)
target_sources(PartiklPluginTests PRIVATE Tests/PluginTests.cpp
    Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/SpectralEngine.cpp Source/License/License.cpp)
target_compile_definitions(PartiklPluginTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_MODAL_LOOPS_PERMITTED=1
    JucePlugin_Name="PARTIKL" JucePlugin_VersionString="${PROJECT_VERSION}")
target_link_libraries(PartiklPluginTests PRIVATE PartiklAssets ${PARTIKL_FFT_LIB} juce::juce_audio_utils juce::juce_dsp juce::juce_cryptography
    juce::juce_recommended_config_flags)
if(UNIX AND NOT APPLE)
    target_link_libraries(PartiklPluginTests PRIVATE curl)
endif()
