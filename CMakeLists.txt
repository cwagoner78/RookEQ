cmake_minimum_required(VERSION 3.22)
project(RookEQ VERSION 1.4.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
    add_compile_options(/utf-8)
endif()

include(CTest)
option(ROOKEQ_BUILD_PLUGIN "Build the VST3 and JUCE integration tests" ON)

if(BUILD_TESTING)
    function(rook_check name)
        add_executable(${name} ${ARGN})
        target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
        add_test(NAME ${name} COMMAND ${name})
        set_tests_properties(${name} PROPERTIES TIMEOUT 180 FAIL_REGULAR_EXPRESSION "FAIL")
    endfunction()

    foreach(check IN ITEMS banddynamics crossfade curvemap design df1 dynamics format midside spectrum)
        rook_check(${check} tools/dsptest/${check}_checks.cpp)
    endforeach()
endif()

if(NOT ROOKEQ_BUILD_PLUGIN)
    return()
endif()

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.15
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(RookEQ
    COMPANY_NAME "Red Rook"
    BUNDLE_ID com.redrookaudio.rookeq
    PLUGIN_MANUFACTURER_CODE RdRk
    PLUGIN_CODE RkEQ
    PRODUCT_NAME "Rook EQ"
    FORMATS VST3
    VST3_CATEGORIES Fx EQ
    VST3_AUTO_MANIFEST FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(RookEQ PRIVATE
    plugin/PluginProcessor.cpp
    plugin/Diagnostics.cpp
    plugin/ProblemReporter.cpp
    plugin/ProblemReportDialog.cpp
    plugin/PluginEditor.cpp
    plugin/UpdateChecker.cpp
    plugin/Theme.cpp
    plugin/RookEQLookAndFeel.cpp
    plugin/RookEQFonts.cpp
    plugin/ShapeGlyphs.cpp
    plugin/IconGlyphs.cpp)

if(WIN32)
    target_link_libraries(RookEQ PRIVATE winhttp)
endif()

target_include_directories(RookEQ PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
foreach(service IN ITEMS ROOKEQ_REPORT_URL ROOKEQ_UPLOAD_URL)
    set(${service} "" CACHE STRING "HTTPS URL for the reporting service")
    if(${service} AND NOT "${${service}}" MATCHES "^https://[A-Za-z0-9.-]+(:[0-9]+)?/[A-Za-z0-9/_-]+$")
        message(FATAL_ERROR "${service} requires an HTTPS URL without credentials or query parameters")
    endif()
    target_compile_definitions(RookEQ PRIVATE ${service}="${${service}}")
endforeach()

target_compile_definitions(RookEQ PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    ROOKEQ_PREVIEW=0
    ROOKEQ_ENABLE_LOGGING=1)
target_link_libraries(RookEQ
    PRIVATE juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags
           juce::juce_recommended_lto_flags
           juce::juce_recommended_warning_flags)
include(cmake/DiagnosticBuild.cmake)

if(BUILD_TESTING)
    rook_check(processor tools/dsptest/processor_checks.cpp tools/dsptest/diagnostics_checks.cpp)
    rook_check(editor tools/dsptest/editor_checks.cpp)
    rook_check(linearphase tools/dsptest/linear_phase_checks.cpp)
    foreach(check IN ITEMS processor editor linearphase)
        target_link_libraries(${check} PRIVATE RookEQ juce::juce_audio_utils)
        target_compile_definitions(${check} PRIVATE JUCE_STANDALONE_APPLICATION=1)
        if(MSVC)
            target_link_options(${check} PRIVATE /STACK:33554432)
        endif()
    endforeach()
    target_link_libraries(linearphase PRIVATE juce::juce_dsp)
    target_compile_definitions(editor PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1)

    find_program(ROOKEQ_PLUGINVAL NAMES pluginval)
    if(ROOKEQ_PLUGINVAL)
        get_target_property(bundle RookEQ_VST3 JUCE_PLUGIN_ARTEFACT_FILE)
        add_test(NAME pluginval COMMAND "${ROOKEQ_PLUGINVAL}" --strictness-level 10 --validate "${bundle}")
        set_tests_properties(pluginval PROPERTIES TIMEOUT 300 RUN_SERIAL TRUE)
    endif()
endif()
