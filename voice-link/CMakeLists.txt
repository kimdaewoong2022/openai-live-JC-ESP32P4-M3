cmake_minimum_required(VERSION 3.20)
get_filename_component(root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(sdk "${root}/vendor/openai-live-esp32/components")
# Offline ESP-IDF resolves the codec's dependency by its short name.
set(codec "${CMAKE_CURRENT_BINARY_DIR}/esp_audio_codec")
if(NOT EXISTS "${codec}")
    file(CREATE_LINK "${root}/.tools/components/espressif__esp_audio_codec" "${codec}" SYMBOLIC)
endif()
set(EXTRA_COMPONENT_DIRS "${sdk}/live" "${sdk}/live_esp32" "${sdk}/live_peer"
    "$ENV{LIVE_PEER_DEPS_DIR}/mbedtls" "${codec}")
set(COMPONENTS main)
set(PROJECT_VER "0.1.0")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(p4_voice_link)
