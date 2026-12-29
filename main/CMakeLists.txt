set(tests "${CMAKE_CURRENT_LIST_DIR}/../vendor/openai-live-esp32/tests")
if("$ENV{P4_PROBE}" STREQUAL "audio")
    idf_component_register(SRCS "audio.c" "bus.c" "dma_ram.c"
                           REQUIRES esp_driver_i2c esp_driver_i2s esp_driver_gpio esp_hw_support)
    target_link_options(${COMPONENT_LIB} INTERFACE "-Wl,-u,__wrap_heap_caps_aligned_calloc,--wrap=heap_caps_aligned_calloc")
else()
    idf_component_register(SRCS "core.c" "bus.c" "${tests}/test_live.c"
                           INCLUDE_DIRS "${tests}" REQUIRES live json heap esp_driver_i2c)
endif()
