cmake_minimum_required(VERSION 3.22)

project(SingerLoop VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "Versión mínima de macOS")
# Binario universal en macOS (Apple Silicon + Intel). En un Mac Intel antiguo se puede forzar con -DCMAKE_OSX_ARCHITECTURES=x86_64
if(APPLE AND NOT CMAKE_OSX_ARCHITECTURES)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
endif()

option(SINGERLOOP_BUILD_PLUGIN "Compilar el plugin VST3 (necesita JUCE)" ON)
option(SINGERLOOP_BUILD_TESTS  "Compilar los tests del motor de audio" ON)
option(SINGERLOOP_MIDI_INPUT   "El plugin acepta MIDI (aprender notas/CC dentro del plugin). En Live no llega MIDI a un efecto de audio: allí se mapean los parámetros con Cmd/Ctrl+M" ON)
option(SINGERLOOP_BUILD_STANDALONE "Compilar también la versión Standalone (sólo para pruebas)" OFF)
option(SINGERLOOP_UI_PREVIEW "Compilar la herramienta que dibuja la interfaz en un PNG (sólo para desarrollo)" OFF)
set(SINGERLOOP_JUCE_DIR "" CACHE PATH "Carpeta de una copia local de JUCE (si está vacía se descarga JUCE 8 de GitHub)")
set(SINGERLOOP_JUCE_TAG "8.0.16-security" CACHE STRING "Versión de JUCE que se descarga")

# ------------------------------------------------------------------------------------------------
# Motor de audio (sin dependencias externas)
add_library(singerloop_engine STATIC Source/Engine/SingerLoopEngine.cpp)
target_include_directories(singerloop_engine PUBLIC Source/Engine)
target_compile_features(singerloop_engine PUBLIC cxx_std_17)

if(SINGERLOOP_BUILD_TESTS)
    enable_testing()
    add_executable(singerloop_engine_tests Tests/engine_tests.cpp)
    target_link_libraries(singerloop_engine_tests PRIVATE singerloop_engine)
    find_package(Threads REQUIRED)
    target_link_libraries(singerloop_engine_tests PRIVATE Threads::Threads)
    add_test(NAME engine COMMAND singerloop_engine_tests)
endif()

# ------------------------------------------------------------------------------------------------
# Plugin
if(SINGERLOOP_BUILD_PLUGIN)
    if(SINGERLOOP_JUCE_DIR)
        add_subdirectory(${SINGERLOOP_JUCE_DIR} juce EXCLUDE_FROM_ALL)
    else()
        include(FetchContent)
        FetchContent_Declare(juce
            GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
            GIT_TAG ${SINGERLOOP_JUCE_TAG}
            GIT_SHALLOW TRUE)
        FetchContent_MakeAvailable(juce)
    endif()

    set(_formats VST3)
    if(SINGERLOOP_BUILD_STANDALONE)
        list(APPEND _formats Standalone)
    endif()
    if(SINGERLOOP_MIDI_INPUT)
        set(_midi_in TRUE)
    else()
        set(_midi_in FALSE)
    endif()

    juce_add_plugin(SingerLoop
        PRODUCT_NAME "Singer Loop"
        COMPANY_NAME "Blackpanda"
        COMPANY_WEBSITE ""
        BUNDLE_ID com.blackpanda.singerloop
        PLUGIN_MANUFACTURER_CODE Bpnd
        PLUGIN_CODE Sglp
        FORMATS ${_formats}
        VST3_CATEGORIES Fx Tools
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT ${_midi_in}
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE
        VERSION ${PROJECT_VERSION})

    juce_add_binary_data(SingerLoopAssets SOURCES Assets/blackpanda_logo.png)

    target_sources(SingerLoop PRIVATE
        Source/Plugin/PluginProcessor.cpp
        Source/Plugin/PluginEditor.cpp)

    target_include_directories(SingerLoop PRIVATE Source/Plugin)

    # Los textos de la interfaz están en UTF-8 (acentos, viñetas): sin /utf-8 Visual Studio los leería con la página de códigos local.
    if(MSVC)
        target_compile_options(SingerLoop PRIVATE /utf-8)
        target_compile_options(singerloop_engine PRIVATE /utf-8)
    endif()

    target_compile_definitions(SingerLoop PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_STRICT_REFCOUNTEDPOINTER=1
        JUCE_MODAL_LOOPS_PERMITTED=0)

    target_link_libraries(SingerLoop
        PRIVATE
            singerloop_engine
            SingerLoopAssets
            juce::juce_audio_utils
            juce::juce_audio_processors
            juce::juce_gui_basics
            juce::juce_graphics
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)

    if(SINGERLOOP_UI_PREVIEW)
        juce_add_console_app(SingerLoopUiPreview PRODUCT_NAME "SingerLoopUiPreview")
        target_sources(SingerLoopUiPreview PRIVATE
            Tools/UiPreview.cpp
            Source/Plugin/PluginProcessor.cpp
            Source/Plugin/PluginEditor.cpp)
        target_include_directories(SingerLoopUiPreview PRIVATE Source/Plugin)
        target_compile_definitions(SingerLoopUiPreview PUBLIC
            JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1 JUCE_MODAL_LOOPS_PERMITTED=1)
        target_link_libraries(SingerLoopUiPreview PRIVATE
            singerloop_engine SingerLoopAssets
            juce::juce_audio_utils juce::juce_audio_processors juce::juce_gui_basics juce::juce_graphics
            juce::juce_recommended_config_flags)
    endif()
endif()
