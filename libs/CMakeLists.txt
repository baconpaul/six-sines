add_subdirectory(sst/sst-cmake)

add_library(catch2 INTERFACE)
target_include_directories(catch2 INTERFACE catch2/include)

add_subdirectory(clap-libs/clap EXCLUDE_FROM_ALL)
add_subdirectory(clap-libs/clap-helpers EXCLUDE_FROM_ALL)
add_subdirectory(fmt EXCLUDE_FROM_ALL)

add_subdirectory(sst/sst-clap-helpers)
add_clap_juce_shim(JUCE_PATH "${JUCE_PATH}")

add_library(simde INTERFACE)
target_include_directories(simde INTERFACE simde)
add_subdirectory(sst/sst-cpputils)
add_subdirectory(sst/sst-basic-blocks)
add_subdirectory(sst/sst-jucegui)
add_subdirectory(sst/sst-voicemanager)
add_subdirectory(sst/sst-filters)
add_subdirectory(sst/tuning-library)

set(SST_PLUGININFRA_PROVIDE_TINYXML ON CACHE BOOL "yesxml")
set(SST_PLUGININFRA_PROVIDE_PATCHBASE ON CACHE BOOL "patchbase pls")
# FORCE so an existing build dir picks it up; we require it, it is not a choice
set(SST_PLUGININFRA_PROVIDE_MINIZ ON CACHE BOOL "deflate for wavetable blobs" FORCE)
add_subdirectory(sst/sst-plugininfra)

add_subdirectory(pffft EXCLUDE_FROM_ALL)

add_library(mts-esp-client STATIC MTS-ESP/client/MtsEspClient.cpp)
target_include_directories(mts-esp-client PUBLIC MTS-ESP/client)
target_link_libraries(mts-esp-client PRIVATE ${CMAKE_DL_LIBS})

set(CLAP_WRAPPER_DOWNLOAD_DEPENDENCIES TRUE CACHE BOOL "Get em")
set(CLAP_WRAPPER_DONT_ADD_TARGETS TRUE CACHE BOOL "I'll targetize")
set(CLAP_WRAPPER_BUILD_AUV2 TRUE CACHE BOOL "It's only logical")
if (APPLE)
    # BaconPaul has jack kinda installed
    set(RTAUDIO_API_JACK FALSE CACHE BOOL "Not on apple")
endif()

add_subdirectory(clap-libs/clap-wrapper)

add_subdirectory(libsamplerate)

set(TINY_PIXEL_BUILD_TESTS OFF CACHE BOOL "not ours to test")
set(TINY_PIXEL_BUILD_EXAMPLES OFF CACHE BOOL "no examples")
add_subdirectory(tiny-pixel EXCLUDE_FROM_ALL)
