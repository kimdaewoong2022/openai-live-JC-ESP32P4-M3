#pragma once

typedef enum {
    PHONE_IDLE, PHONE_STARTING, PHONE_READY, PHONE_PENDING, PHONE_EXPIRED, PHONE_FAILED
} phone_state_t;

typedef struct {
    phone_state_t state;
    char url[64];         // Contains a single-use secret. Display as QR only, never log.
    char fingerprint[65]; // SHA-256 of the DER certificate, uppercase hex.
    unsigned seconds;
} guition_phone_t;
