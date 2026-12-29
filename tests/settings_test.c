// Synthetic flash and credentials only. Compile the real settings code against
// the host partition mock and the project's Mbed TLS implementation.
#include "settings.h"
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

enum { SECTOR = 4096, ESP_PARTITION_TYPE_DATA = 1 };
static uint8_t flash[2 * SECTOR];
static unsigned mutations;
static bool fail_record_write;
typedef struct { size_t address, size; } esp_partition_t;
static const esp_partition_t memory = {0xfe0000, sizeof(flash)};

static esp_err_t esp_partition_register_external(void *chip, size_t address, size_t size,
        const char *name, unsigned type, unsigned subtype, const esp_partition_t **out)
{
    assert(!chip && address == memory.address && size == memory.size);
    assert(!strcmp(name, "livecfg") && type == ESP_PARTITION_TYPE_DATA && subtype == 0x40);
    *out = &memory;
    return ESP_OK;
}
static esp_err_t esp_partition_read(const esp_partition_t *p, size_t off, void *dst, size_t n)
{
    assert(p == &memory && off <= p->size && n <= p->size - off);
    memcpy(dst, flash + off, n);
    return ESP_OK;
}
static esp_err_t esp_partition_write(const esp_partition_t *p, size_t off, const void *src, size_t n)
{
    assert(p == &memory && off <= p->size && n <= p->size - off);
    if (fail_record_write && off % SECTOR == 0) return ESP_FAIL;
    for (size_t i = 0; i < n; ++i) assert(flash[off+i] == 0xff);
    ++mutations;
    memcpy(flash + off, src, n);
    return ESP_OK;
}
static esp_err_t esp_partition_erase_range(const esp_partition_t *p, size_t off, size_t n)
{
    assert(p == &memory && off <= p->size && n <= p->size - off);
    assert(off % SECTOR == 0 && n % SECTOR == 0);
    ++mutations;
    memset(flash + off, 0xff, n);
    return ESP_OK;
}
static void esp_fill_random(void *dst, size_t n)
{
    static unsigned counter;
    for (size_t i = 0; i < n; ++i) ((uint8_t *)dst)[i] = (uint8_t)++counter;
}

#include "settings.c"

// Make a v1 sector independently of the current save routine. The old AAD was
// the two header words. Only the 610 credential bytes were authenticated as data.
static live_settings_t legacy_fixture(void)
{
    struct { char ssid[33], password[65], key[512]; } old = {0};
    _Static_assert(sizeof(old) == 610, "v1 payload");
    memset(old.ssid, 'S', 32);
    memset(old.password, 'b', 64);
    memset(old.key, 'X', 511);
    memset(flash, 0xff, sizeof(flash));
    uint32_t header[] = {0x34434631, 42};
    memcpy(flash, header, sizeof(header));
    uint8_t *nonce = flash + 8, *tag = flash + 20, *data = flash + 36;
    uint8_t *local = flash + SECTOR - 32;
    esp_fill_random(local, 32);
    esp_fill_random(nonce, 12);
    mbedtls_gcm_context ctx;
    mbedtls_gcm_init(&ctx);
    assert(!mbedtls_gcm_setkey(&ctx, MBEDTLS_CIPHER_ID_AES, local, 256));
    assert(!mbedtls_gcm_crypt_and_tag(&ctx, MBEDTLS_GCM_ENCRYPT, sizeof(old),
        nonce, 12, flash, 8, (const uint8_t *)&old, data, 16, tag));
    mbedtls_gcm_free(&ctx);
    live_settings_t expected = {.language = LANG_KO};
    memcpy(&expected, &old, sizeof(old));
    return expected;
}

static void check_load(const live_settings_t *expected)
{
    unsigned before = mutations;
    live_settings_t got, empty = {0};
    memset(&got, 0xa5, sizeof(got));
    assert(settings_load(&got) == (expected ? ESP_OK : ESP_ERR_NOT_FOUND));
    assert(!memcmp(&got, expected ? expected : &empty, sizeof(got)));
    assert(mutations == before);
}

int main(void)
{
    live_settings_t old = legacy_fixture();
    check_load(&old);
    flash[20] ^= 1; // damaged v1 tag
    check_load(NULL);
    flash[20] ^= 1;

    live_settings_t edit;
    assert(settings_load(&edit) == ESP_OK && mutations == 0);
    edit.language = LANG_JA;
    fail_record_write = true;
    assert(settings_save(&edit) == ESP_FAIL);
    check_load(&old);
    fail_record_write = false;
    assert(settings_save(&edit) == ESP_OK);
    uint32_t header[2];
    memcpy(header, flash + SECTOR, sizeof(header));
    assert(header[0] == 0x34434632 && header[1] == 43);
    for (unsigned i = 0; i < SECTOR; ++i) assert(flash[i] == 0xff);
    old.language = LANG_JA;
    check_load(&old);
    flash[SECTOR + 36 + 610] ^= 1; // damaged v2 language byte
    check_load(NULL);
    flash[SECTOR + 36 + 610] ^= 1;

    unsigned before = mutations;
    edit.language = LANG_COUNT;
    assert(settings_save(&edit) == ESP_ERR_INVALID_ARG);
    edit.language = UINT8_MAX;
    assert(settings_save(&edit) == ESP_ERR_INVALID_ARG && mutations == before);
    check_load(&old);
    for (unsigned i = 0; i < LANG_COUNT; ++i) {
        old.language = i;
        assert(settings_save(&old) == ESP_OK);
        check_load(&old);
    }
    assert(settings_erase() == ESP_OK);
    check_load(NULL);
    live_settings_t empty = {0};
    assert(settings_save(&empty) == ESP_ERR_INVALID_ARG);
    for (unsigned i = 1; i < LANG_COUNT; ++i) {
        empty.language = i;
        assert(settings_save(&empty) == ESP_OK);
        check_load(&empty);
    }
    assert(settings_erase() == ESP_OK);
    check_load(NULL);
    puts("PASS settings migration, interrupted save, validation and language preferences");
    return 0;
}
