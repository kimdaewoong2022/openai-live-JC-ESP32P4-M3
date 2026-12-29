#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// USB3 is the native high-speed peripheral. USB2 remains available for service.
bool keyboard_init(void);
bool keyboard_connected(void);
uint32_t keyboard_epoch(void);
bool keyboard_busy(void);
bool keyboard_success(void);
unsigned keyboard_progress(void);
void keyboard_cancel(void);
// Called only by the physical confirmation dialog. The worker owns a separate copy.
bool keyboard_start(const uint8_t *data, size_t size, bool sample, bool full, bool hex,
                    unsigned language);
