cmake_minimum_required(VERSION 3.28)

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_OSX_DEPLOYMENT_TARGET 11.0 CACHE STRING "Build for 10.14")
set(CMAKE_POSITION_INDEPENDENT_CODE ON)


project(six-sines VERSION 1.3.0 LANGUAGES C CXX)
set(PRODUCT_NAME "Six Sines")


option(USE_SANITIZER "Build and link with ASAN" FALSE)
option(COPY_AFTER_BUILD "Will copy after build" TRUE)
option(BUILD_SINGLE_ONLY "Only build the one plugin - no seven sines out" FALSE)
set(SIX_SINES_FORCE_ENGINE_RATE "" CACHE STRING "Ignore the patch engine rate and run at 2X or 1X the host rate")

include(cmake/compile-options.cmake)

## New version
include(libs/sst/sst-plugininfra/cmake/git-version-functions.cmake)
version_from_versionfile_or_git()
message(STATUS "DISPLAY_VERSION=${GIT_IMPLIED_DISPLAY_VERSION}; COMMIT_HASH=${GIT_COMMIT_HASH}; BRANCH=${GIT_BRANCH}")


include(cmake/CmakeRC.cmake)
file(GLOB_RECURSE PATCHES  "resources/factory_patches/*.sxsnp")
cmrc_add_resource_library(${PROJECT_NAME}-patches NAMESPACE sixsines_patches ${PATCHES})

file(GLOB THEMES "resources/factory_themes/*.sixtheme")
cmrc_add_resource_library(${PROJECT_NAME}-themes NAMESPACE sixsines_themes ${THEMES})

file(GLOB FONTS
        "resources/fonts/Manrope/static/*.ttf"
        "resources/fonts/Anonymous_Pro/*.ttf")
# The fonts library also carries the about-screen assets (icon + acknowledgements)
# so we don't need a separate cmrc target for two files.
cmrc_add_resource_library(${PROJECT_NAME}-fonts NAMESPACE sixsines_fonts
        ${FONTS}
        resources/icon/SixSinesIcon.png
        doc/ack.md)

set(JUCE_PATH "${CMAKE_SOURCE_DIR}/libs/JUCE")
add_subdirectory(libs)

add_library(${PROJECT_NAME}-impl STATIC
        src/clap/six-sines-clap.cpp
        src/clap/six-sines-clap-entry-impl.cpp
        src/clap/preset-discovery-impl.cpp
        src/clap/remote-controls.cpp

        src/ui/six-sines-editor.cpp
        src/ui/about-screen.cpp
        src/ui/spectrum-analyzer.cpp

        src/ui/clipboard.cpp
        src/ui/main-panel.cpp
        src/ui/main-sub-panel.cpp
        src/ui/matrix-panel.cpp
        src/ui/matrix-sub-panel.cpp
        src/ui/self-sub-panel.cpp
        src/ui/mixer-panel.cpp
        src/ui/mixer-sub-panel.cpp
        src/ui/source-panel.cpp
        src/ui/source-sub-panel.cpp
        src/ui/segmented-ratio-editor.cpp
        src/ui/macro-panel.cpp
        src/ui/macro-sub-panel.cpp
        src/ui/finetune-sub-panel.cpp
        src/ui/mainpan-sub-panel.cpp
        src/ui/playmode-sub-panel.cpp
        src/ui/settings-panel.cpp
        src/ui/tuning-screen.cpp

        src/presets/preset-manager.cpp
        src/presets/ui-theme-manager.cpp

        src/dsp/sintable.cpp
        src/dsp/wavetable_build.cpp
        src/dsp/wavetable_io.cpp

        src/synth/synth.cpp
        src/synth/main_thread_patch_controller.cpp
        src/synth/voice.cpp
        src/synth/patch.cpp
        src/synth/mod_matrix.cpp
        src/synth/macro_usage.cpp
        src/synth/tuning.cpp

)
target_include_directories(${PROJECT_NAME}-impl PUBLIC src)

# the clap.embedded-hardware ui; impl links it, and it takes the synth headers back from impl
add_library(${PROJECT_NAME}-embedded-ui STATIC
        src/embedded_ui/embedded-editor.cpp
        src/embedded_ui/segmented-switch.cpp
        src/embedded_ui/glyph-button.cpp
        src/embedded_ui/embedded-hardware.cpp
)
target_link_libraries(${PROJECT_NAME}-embedded-ui PUBLIC
        clap tiny-pixel::tiny-pixel tiny-pixel::default-font)
target_link_libraries(${PROJECT_NAME}-embedded-ui PRIVATE ${PROJECT_NAME}-impl)
target_link_libraries(${PROJECT_NAME}-impl PUBLIC ${PROJECT_NAME}-embedded-ui)
target_compile_definitions(${PROJECT_NAME}-impl PRIVATE
        PRODUCT_NAME="${PRODUCT_NAME}"
)

if (${BUILD_SINGLE_ONLY})
    message(STATUS "Building single plugin version only")
    target_compile_definitions(${PROJECT_NAME}-impl PRIVATE
            CLAP_PLUGIN_COUNT=1
    )
endif()

if (SIX_SINES_FORCE_ENGINE_RATE STREQUAL "2X")
    message(STATUS "Forcing the engine rate to 2x the host rate")
    target_compile_definitions(${PROJECT_NAME}-impl PUBLIC SIX_SINES_FORCE_ENGINE_RATE_2X=1)
elseif (SIX_SINES_FORCE_ENGINE_RATE STREQUAL "1X")
    message(STATUS "Forcing the engine rate to 1x the host rate")
    target_compile_definitions(${PROJECT_NAME}-impl PUBLIC SIX_SINES_FORCE_ENGINE_RATE_1X=1)
elseif (NOT SIX_SINES_FORCE_ENGINE_RATE STREQUAL "")
    message(FATAL_ERROR "SIX_SINES_FORCE_ENGINE_RATE must be empty, 2X or 1X")
endif()

if (WIN32)
    message(STATUS "Activating wchar presets")
    target_compile_definitions(${PROJECT_NAME}-impl PUBLIC USE_WCHAR_PRESET=1)
endif()

target_link_libraries(${PROJECT_NAME}-impl PUBLIC
        clap
)
target_link_libraries(${PROJECT_NAME}-impl PUBLIC  # PW change to public since we now have tests
        simde
        clap-helpers clap-wrapper-extensions
        mts-esp-client
        tuning-library
        fmt-header-only
        sst-basic-blocks sst-voicemanager sst-jucegui sst-cpputils
        sst-plugininfra
        sst-plugininfra::filesystem
        sst-plugininfra::tinyxml
        sst-plugininfra::strnatcmp
        sst-plugininfra::patchbase
        sst-plugininfra::miniz
        pffft
        sst-plugininfra::version_information
        sst-filters
        sst::clap_juce_shim sst::clap_juce_shim_headers
        juce::juce_dsp
        ${PROJECT_NAME}-patches
        ${PROJECT_NAME}-themes
        ${PROJECT_NAME}-fonts
        samplerate
)

target_compile_definitions(clap-wrapper-compile-options-public INTERFACE CLAP_WRAPPER_LOGLEVEL=0)

make_clapfirst_plugins(
        TARGET_NAME ${PROJECT_NAME}
        IMPL_TARGET ${PROJECT_NAME}-impl

        OUTPUT_NAME "${PRODUCT_NAME}"

        ENTRY_SOURCE src/clap/six-sines-clap-entry.cpp

        BUNDLE_IDENTIFER "org.baconpaul.six-sines"
        BUNDLE_VERSION ${PROJECT_VERSION}

        COPY_AFTER_BUILD ${COPY_AFTER_BUILD}

        PLUGIN_FORMATS CLAP VST3 AUV2

        ASSET_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PROJECT_NAME}_assets

        WINDOWS_FOLDER_VST3 TRUE

        # You can add a target-per-standalone you want. Syntax here is
        #   target-postfix output-name clap-id
        # This allows you to make multiple standalones from a multi-plugin clap
        STANDALONE_CONFIGURATIONS
            standalone "${PRODUCT_NAME}" "org.baconpaul.six-sines"

        STANDALONE_MACOS_ICON "${CMAKE_SOURCE_DIR}/resources/installer_mac/SixSinesIcon.icns"
        STANDALONE_WINDOWS_ICON "${CMAKE_SOURCE_DIR}/resources/icon/SixSinesIcon.ico"
)


include(cmake/basic_installer_clapfirst.cmake)
set(SIXSINES_EXTRA_ZIP_NAME "" CACHE STRING "Appended to the installer zip name, e.g. -aarch64")

add_clapfirst_installer(
        INSTALLER_TARGET ${PROJECT_NAME}-installer
        ASSET_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PROJECT_NAME}_assets
        INSTALLER_PREFIX "six-sines"
        EXTRA_ZIP_NAME "${SIXSINES_EXTRA_ZIP_NAME}"
        PRODUCT_NAME "${PRODUCT_NAME}"
        TARGETS
        ${PROJECT_NAME}_clap
        ${PROJECT_NAME}_vst3
        ${PROJECT_NAME}_auv2
        ${PROJECT_NAME}_standalone
)

add_subdirectory(tests EXCLUDE_FROM_ALL)





