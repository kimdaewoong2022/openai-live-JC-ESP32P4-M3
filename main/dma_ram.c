// Only linked into this RAM diagnostic. ESP-IDF 5.5.6 esp_mm/heap_align_hw.c
// rejects MALLOC_CAP_DMA in pure RAM mode on the P4. For the I2S driver's
// specific request, use an explicitly padded, aligned internal SRAM allocation
// and validate both ends against the DMA address range. Keep IDF cache sync.
#include <stdint.h>
#include "esp_heap_caps.h"
#include "esp_memory_utils.h"
#include "sdkconfig.h"

#if !CONFIG_APP_BUILD_TYPE_PURE_RAM_APP || !CONFIG_IDF_TARGET_ESP32P4
#error "Not applicable to normal firmware"
#endif

void *__real_heap_caps_aligned_calloc(size_t alignment, size_t n, size_t size, uint32_t caps);

void *__wrap_heap_caps_aligned_calloc(size_t alignment, size_t n, size_t size, uint32_t caps)
{
    if (caps != (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT | MALLOC_CAP_DMA) ||
            alignment != 4 || n != 1 || !size || size > 4096)
        return __real_heap_caps_aligned_calloc(alignment, n, size, caps);
    const size_t line = 128;
    size_t padded = (size + line - 1) & ~(line - 1);
    uint8_t *buf = __real_heap_caps_aligned_calloc(line, 1, padded,
                                                  MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!buf) return NULL;
    if ((uintptr_t)buf % line || !esp_ptr_dma_capable(buf) || !esp_ptr_dma_capable(buf+padded-1)) {
        heap_caps_free(buf);
        return NULL;
    }
    return buf;
}
