cmake_minimum_required(VERSION 3.24)

# ==============================================================================
# 単一バージョンソース (VERSION ファイル: MITOSIS と同じ方式)
# ==============================================================================
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" QUADMORPH_VERSION_RAW)
string(REGEX MATCH "([0-9]+)\\.([0-9]+)\\.([0-9]+)" QUADMORPH_VERSION_MATCH "${QUADMORPH_VERSION_RAW}")
if(NOT QUADMORPH_VERSION_MATCH)
    message(FATAL_ERROR "Invalid VERSION file content: '${QUADMORPH_VERSION_RAW}'")
endif()
set(QUADMORPH_VERSION "${CMAKE_MATCH_0}")
set(QUADMORPH_VERSION_MAJOR "${CMAKE_MATCH_1}")
set(QUADMORPH_VERSION_MINOR "${CMAKE_MATCH_2}")
set(QUADMORPH_VERSION_PATCH "${CMAKE_MATCH_3}")

if(POLICY CMP0141)
    cmake_policy(SET CMP0141 NEW)
    set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<$<CONFIG:Debug,RelWithDebInfo>:Embedded>")
endif()

project(QuadMorphFilter VERSION ${QUADMORPH_VERSION} LANGUAGES C CXX)

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/BuildVersion.h.in"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/BuildVersion.h"
    @ONLY
)

# VST3 の互換エラーと過去キャッシュの干渉を排除
set(JUCE_VST3_AUTO_MANIFEST OFF)
add_compile_definitions(JUCE_VST3_CAN_REPLACE_VST2=0)

# C++20
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ビルド出力ディレクトリ
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

# JUCE の組み込み (C:/JUCE = JUCE 9.0.4)
if(NOT DEFINED JUCE_DIR)
    set(JUCE_DIR "C:/JUCE")
endif()
add_subdirectory(${JUCE_DIR} build_juce)

option(QUADMORPH_BUILD_TESTS "Build console verification targets" ON)
option(QUADMORPH_COPY_PLUGIN_AFTER_BUILD "Copy built VST3 to Common Files after build" OFF)

# ============================================================================
# 埋め込みフォント (BinaryData)
# ============================================================================
juce_add_binary_data(QuadMorph_Fonts
    HEADER_NAME BinaryFonts.h
    NAMESPACE   BinaryFonts
    SOURCES
        Source/Assets/Fonts/Inter-Regular.ttf
        Source/Assets/Fonts/Inter-Bold.ttf
        Source/Assets/Fonts/JetBrainsMono-Regular.ttf
        Source/Assets/Fonts/JetBrainsMono-Bold.ttf)

set(QUADMORPH_SHARED_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/DSP/TptFilter.cpp
    Source/DSP/TptFilter.h
    Source/DSP/TptFilterState.h
    Source/DSP/ModelCapabilities.h
    Source/DSP/TptFilter/SVF/TptFilter_SVF.h
    Source/DSP/TptFilter/SVF/TptFilter_SVF.cpp
    Source/DSP/TptFilter/Ladder/TptFilter_Ladder.h
    Source/DSP/TptFilter/Ladder/TptFilter_Ladder.cpp
    Source/DSP/TptFilter/AnalogEmulation/TptFilter_AnalogEmulation.h
    Source/DSP/TptFilter/AnalogEmulation/TptFilter_AnalogEmulation.cpp
    Source/DSP/TptFilter/DigitalPrecision/TptFilter_DigitalPrecision.h
    Source/DSP/TptFilter/DigitalPrecision/TptFilter_DigitalPrecision.cpp
    Source/DSP/TptFilter/Spectral/TptFilter_Spectral.h
    Source/DSP/TptFilter/Spectral/TptFilter_Spectral.cpp
    Source/DSP/TptFilter/Experimental/TptFilter_Experimental.h
    Source/DSP/TptFilter/Experimental/TptFilter_Experimental.cpp
    Source/DSP/LfoEngine.cpp
    Source/DSP/LfoEngine.h
    Source/DSP/Lfo5Engine.h
    Source/DSP/MorphEngine.cpp
    Source/DSP/MorphEngine.h
    Source/UI/QuadMorphLookAndFeel.cpp
    Source/UI/QuadMorphLookAndFeel.h
    Source/UI/FilterVisualizer.cpp
    Source/UI/FilterVisualizer.h
    Source/UI/XYPadComponent.cpp
    Source/UI/XYPadComponent.h
    Source/UI/ColorPalette.h
    Source/UI/UiCommon.h
    Source/UI/FilterPanel.cpp
    Source/UI/FilterPanel.h
    Source/UI/ModPanel.cpp
    Source/UI/ModPanel.h
    Source/UI/ConfigPanel.cpp
    Source/UI/ConfigPanel.h
    Source/UI/PresetBrowser.h
    Source/FactoryPresets.cpp
    Source/FactoryPresets.h
    Source/PresetRandomiser.cpp
    Source/PresetRandomiser.h
)

# プラグイン定義 (VST3 + Standalone)
juce_add_plugin(QuadMorphFilter
    COMPANY_NAME "OTODESK"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD ${QUADMORPH_COPY_PLUGIN_AFTER_BUILD}
    VST3_AUTO_MANIFEST FALSE
    PLUGIN_MANUFACTURER_CODE "Otdk"
    PLUGIN_CODE "Qmfl"
    FORMATS VST3 Standalone
    PRODUCT_NAME "Quad-Morph Filter"
    VERSION "${QUADMORPH_VERSION}")

target_compile_options(QuadMorphFilter PRIVATE
    $<$<OR:$<CXX_COMPILER_ID:Clang>,$<CXX_COMPILER_ID:AppleClang>,$<CXX_COMPILER_ID:GNU>>:
        $<$<CONFIG:Release>:-O3 -ffast-math> -mavx2 -mfma -Wall -Wextra
    >
    $<$<CXX_COMPILER_ID:MSVC>:
        $<$<OR:$<CONFIG:Release>,$<CONFIG:RelWithDebInfo>>:/O2 /fp:fast> /arch:AVX2 /W4 /wd4819 /utf-8
    >
)

target_include_directories(QuadMorphFilter PRIVATE
    Source
    "${CMAKE_CURRENT_BINARY_DIR}/generated")

target_sources(QuadMorphFilter PRIVATE ${QUADMORPH_SHARED_SOURCES})

target_compile_definitions(QuadMorphFilter PRIVATE
    QUADMORPH_VERSION="${QUADMORPH_VERSION}")

target_link_libraries(QuadMorphFilter PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_dsp
    juce::juce_gui_basics
    juce::juce_gui_extra
    QuadMorph_Fonts
)

# ---------------------------------------------------------------------------
# 検証用コンソールターゲット (MITOSIS 方式)
# ---------------------------------------------------------------------------
if(QUADMORPH_BUILD_TESTS)
    juce_add_console_app(QuadMorphFilterTests PRODUCT_NAME "QuadMorphFilterTests")
    target_sources(QuadMorphFilterTests PRIVATE
        Tests/QuadMorphFilterTests.cpp
        ${QUADMORPH_SHARED_SOURCES})
    target_include_directories(QuadMorphFilterTests PRIVATE
        Source
        "${CMAKE_CURRENT_BINARY_DIR}/generated")
    target_compile_options(QuadMorphFilterTests PRIVATE
        $<$<OR:$<CXX_COMPILER_ID:Clang>,$<CXX_COMPILER_ID:AppleClang>,$<CXX_COMPILER_ID:GNU>>:
            $<$<CONFIG:Release>:-O3 -ffast-math> -mavx2 -mfma -Wall -Wextra
        >
        $<$<CXX_COMPILER_ID:MSVC>:
            $<$<OR:$<CONFIG:Release>,$<CONFIG:RelWithDebInfo>>:/O2 /fp:fast> /arch:AVX2 /W4 /wd4819 /utf-8
        >
    )
    target_compile_definitions(QuadMorphFilterTests PRIVATE
        QUADMORPH_VERSION="${QUADMORPH_VERSION}"
        JucePlugin_Name="Quad-Morph Filter"
        JUCE_VST3_CAN_REPLACE_VST2=0)
    target_link_libraries(QuadMorphFilterTests PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_dsp
        juce::juce_gui_basics
        juce::juce_gui_extra
        QuadMorph_Fonts
    )
    if(DEFINED QUADMORPH_BASELINE_V110 AND QUADMORPH_BASELINE_V110)
        target_compile_definitions(QuadMorphFilterTests PRIVATE QUADMORPH_BASELINE_V110=1)
    endif()
endif()
