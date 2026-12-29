#pragma once
#include <stdint.h>

// QR version 4, medium correction. Enough for a 63-byte local HTTPS URL.
enum { PAIRING_QR_SIDE = 33 };
int pairing_qr_encode(const char *url, uint8_t modules[PAIRING_QR_SIDE * PAIRING_QR_SIDE]);
