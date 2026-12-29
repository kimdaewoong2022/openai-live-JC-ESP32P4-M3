cmake_minimum_required(VERSION 3.20)
get_filename_component(root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
# Also hide parent paths used by components outside IDF's firmware project.
add_compile_options("-ffile-prefix-map=${root}=/jc-p4")
set(sdk "${root}/vendor/openai-live-esp32/components")
set(registry "${root}/.tools/components")
if(NOT EXISTS "${registry}/espressif__esp_audio_codec/CMakeLists.txt" OR
   NOT EXISTS "$ENV{LIVE_PEER_DEPS_DIR}/mbedtls/CMakeLists.txt")
    message(FATAL_ERROR "Run ./scripts/prepare.sh and ./firmware/build.sh from the repository root.")
endif()
# Offline ESP-IDF resolves the codec's dependency by its short name.
set(codec "${CMAKE_CURRENT_BINARY_DIR}/esp_audio_codec")
if(NOT EXISTS "${codec}")
    file(CREATE_LINK "${registry}/espressif__esp_audio_codec" "${codec}" SYMBOLIC)
endif()
set(EXTRA_COMPONENT_DIRS "${root}/components/guition_phone" "${sdk}/live" "${sdk}/live_esp32" "${sdk}/live_peer"
    "$ENV{LIVE_PEER_DEPS_DIR}/mbedtls" "${codec}")
list(APPEND EXTRA_COMPONENT_DIRS "${registry}/espressif__esp_hosted" "${registry}/espressif__esp_wifi_remote"
    "${registry}/espressif__esp_tinyusb" "${registry}/espressif__tinyusb")
set(COMPONENTS espressif__tinyusb main)
set(PROJECT_VER "1.5.0")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(jc_p4_live)

# The offline build has no component manager to apply esp_tinyusb's manifest.
idf_component_get_property(usbwrapper espressif__esp_tinyusb COMPONENT_LIB)
target_link_libraries(${usbwrapper} PUBLIC idf::espressif__tinyusb)

# The three consumers must agree on the same extended status structures.
# Other boards using these SDK sources keep their default ABI.
foreach(part live_peer live_esp32 main)
    idf_component_get_property(lib ${part} COMPONENT_LIB)
    target_compile_definitions(${lib} PRIVATE JC_P4_DIAGNOSTICS=1)
endforeach()
