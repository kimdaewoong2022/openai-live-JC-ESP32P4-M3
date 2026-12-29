#include <stdio.h>
#include "esp_chip_info.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "test_live.h"

#include "bus.h"

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(350));
    esp_chip_info_t chip;
    esp_chip_info(&chip);
    printf("P4_CORE target=%s cores=%u revision=%u\n",
           CONFIG_IDF_TARGET, (unsigned)chip.cores, (unsigned)chip.revision);
    bool initial = heap_caps_check_integrity_all(true);
    printf("RAM initial_heap_ok=%d L2_config_KiB=%d\n", initial, CONFIG_CACHE_L2_CACHE_SIZE / 1024);
    int failures = chip.model != CHIP_ESP32P4 || chip.cores != 2;
    failures += live_run_tests(true);
    // Warm up Newlib's reusable numeric conversion buffers before measuring.
    if (!failures) failures += live_run_tests(false);
    size_t before = heap_caps_get_free_size(MALLOC_CAP_8BIT);
    int count = 0;
    while (!failures && count < 100) {
        failures += live_run_tests(false);
        ++count;
        if (count % 10 == 0) vTaskDelay(1);
    }
    size_t after = heap_caps_get_free_size(MALLOC_CAP_8BIT);
    bool intact = heap_caps_check_integrity_all(true);
    printf("CORE repeats=%d heap_before=%u heap_after=%u heap_ok=%d stack_free=%u\n",
           count, (unsigned)before, (unsigned)after, intact,
           (unsigned)uxTaskGetStackHighWaterMark(NULL));
    printf("ES8311 status=%s\n", esp_err_to_name(identify_codec()));
    puts(initial && !failures && count == 100 && before == after && intact
         ? "LIVE_CORE_PASS" : "LIVE_CORE_FAIL");
    fflush(stdout);
    for (;;) vTaskDelay(pdMS_TO_TICKS(1000));
}
