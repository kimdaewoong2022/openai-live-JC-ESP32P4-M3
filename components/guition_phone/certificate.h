#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// mbedTLS DER writers place encoded bytes at the END of each buffer.
typedef struct {
    unsigned char cert[1024], key[256];
    size_t cert_size, key_size;
} phone_identity_t;

bool phone_identity_generate(phone_identity_t *id, char fingerprint[65], const uint8_t ip[4]);
