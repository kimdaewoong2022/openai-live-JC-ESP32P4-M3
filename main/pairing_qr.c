#include "pairing_qr.h"
#include "qrcodegen.h"
#include <string.h>

int pairing_qr_encode(const char *url, uint8_t modules[PAIRING_QR_SIDE * PAIRING_QR_SIDE])
{
    uint8_t work[qrcodegen_BUFFER_LEN_FOR_VERSION(4)], packed[sizeof(work)];
    if (!url || strncmp(url, "https://", 8) || strlen(url) >= 64 ||
        !qrcodegen_encodeText(url, work, packed, qrcodegen_Ecc_MEDIUM,
                              4, 4, qrcodegen_Mask_AUTO, true))
        return 0;
    int size = qrcodegen_getSize(packed);
    if (size != PAIRING_QR_SIDE)
        return 0;
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x)
            modules[y * size + x] = qrcodegen_getModule(packed, x, y);
    // These buffers also contain a recoverable copy of the one-time token.
    for (unsigned i = 0; i < sizeof(work); ++i) {
        ((volatile uint8_t *)work)[i] = 0;
        ((volatile uint8_t *)packed)[i] = 0;
    }
    return size;
}
