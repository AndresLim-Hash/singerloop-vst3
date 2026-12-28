cmake_minimum_required(VERSION 3.22)

# macOS: binario universal (Apple Silicon + Intel), desde macOS 11. Debe ir antes de project().
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")

project(SingerLoop VERSION 1.3.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# Runtime estático en Windows: los binarios no dependen de las DLL de Visual C++.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
if(MSVC)
    add_compile_options(/utf-8)
endif()

option(SINGERLOOP_BUILD_PLUGIN "Compilar el plugin (necesita JUCE)" ON)
option(SINGERLOOP_BUILD_TESTS "Compilar las pruebas" ON)

# JUCE y el adaptador CLAP: los de apeSCape si está al lado (mismas versiones); si no, se descargan.
set(_familia "${CMAKE_SOURCE_DIR}/../../apeSCape/external")
if(NOT EXISTS "${_familia}/JUCE/CMakeLists.txt")
    set(_familia "")
endif()
set(SINGERLOOP_EXTERNAL_DIR "${_familia}" CACHE PATH "Carpeta con JUCE y clap-juce-extensions (vacía: se descargan)")

# --- Motor de audio (sin dependencias)
add_library(singerloop_engine STATIC Source/Engine/SingerLoopEngine.cpp)
target_include_directories(singerloop_engine PUBLIC Source/Engine)

if(SINGERLOOP_BUILD_TESTS)
    enable_testing()
    find_package(Threads REQUIRED)
    add_executable(singerloop_engine_tests Tests/engine_tests.cpp)
    target_link_libraries(singerloop_engine_tests PRIVATE singerloop_engine Threads::Threads)
    add_test(NAME engine COMMAND singerloop_engine_tests)
endif()

if(NOT SINGERLOOP_BUILD_PLUGIN)
    return()
endif()

if(SINGERLOOP_EXTERNAL_DIR)
    add_subdirectory("${SINGERLOOP_EXTERNAL_DIR}/JUCE" juce EXCLUDE_FROM_ALL)
    add_subdirectory("${SINGERLOOP_EXTERNAL_DIR}/clap-juce-extensions" clap-juce-extensions EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(juce GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 9.0.4 GIT_SHALLOW TRUE)
    FetchContent_Declare(clapjuce GIT_REPOSITORY https://github.com/free-audio/clap-juce-extensions.git
        GIT_TAG 6bde108329ff9fc24404b79b8b397261a75cf6a8)
    FetchContent_MakeAvailable(juce clapjuce)
endif()

set(_formats VST3)
if(APPLE)
    list(APPEND _formats AU)
endif()

# Los códigos (Bpnd, Sglp) y los identificadores de los parámetros son los de la 1.0: los proyectos guardados con ella se abren igual.
juce_add_plugin(SingerLoop
    PRODUCT_NAME "Singer Loop"
    COMPANY_NAME "Blackpanda"
    BUNDLE_ID com.blackpanda.singerloop
    PLUGIN_MANUFACTURER_CODE Bpnd
    PLUGIN_CODE Sglp
    FORMATS ${_formats}
    VST3_CATEGORIES Fx Tools
    AU_MAIN_TYPE kAudioUnitType_Effect      # "aufx": así Logic lo ofrece en pistas de audio y buses
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    ICON_BIG Assets/icono_1024.png
    ICON_SMALL Assets/icono_256.png
    COPY_PLUGIN_AFTER_BUILD FALSE)

set(_fuentes Source/link/MasterLink.cpp Source/link/LiveInfo.cpp Source/Plugin/PluginProcessor.cpp Source/UI/PluginEditor.cpp)
set(_defs JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0 JUCE_STRICT_REFCOUNTEDPOINTER=1)

target_sources(SingerLoop PRIVATE ${_fuentes})
target_include_directories(SingerLoop PRIVATE Source/Plugin Source/UI)
target_compile_definitions(SingerLoop PUBLIC ${_defs})
target_link_libraries(SingerLoop
    PRIVATE singerloop_engine juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

clap_juce_extensions_plugin(TARGET SingerLoop
    CLAP_ID "com.blackpanda.singerloop"
    CLAP_FEATURES audio-effect utility stereo)

# Pruebas del plugin entero sin DAW y capturas de la ventana para revisar y para los manuales.
if(SINGERLOOP_BUILD_TESTS)
    juce_add_console_app(SingerLoopUiPreview PRODUCT_NAME "SingerLoopUiPreview")
    target_sources(SingerLoopUiPreview PRIVATE Tools/UiPreview.cpp ${_fuentes})
    target_include_directories(SingerLoopUiPreview PRIVATE Source/Plugin Source/UI)
    target_compile_definitions(SingerLoopUiPreview PRIVATE ${_defs} JUCE_MODAL_LOOPS_PERMITTED=1 MASTERLINK_FIRST_PORT=47900
        JucePlugin_WantsMidiInput=1 JucePlugin_Name="Singer Loop" JucePlugin_VersionString="${PROJECT_VERSION}")
    target_link_libraries(SingerLoopUiPreview PRIVATE singerloop_engine juce::juce_audio_utils
        juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

    # Abre con el plugin nuevo un proyecto guardado con uno anterior (necesita los dos .vst3).
    juce_add_console_app(SingerLoopCompat PRODUCT_NAME "SingerLoopCompat")
    target_sources(SingerLoopCompat PRIVATE Tests/compat.cpp)
    target_compile_definitions(SingerLoopCompat PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_PLUGINHOST_VST3=1)
    target_link_libraries(SingerLoopCompat PRIVATE juce::juce_audio_processors juce::juce_recommended_config_flags)
endif()
