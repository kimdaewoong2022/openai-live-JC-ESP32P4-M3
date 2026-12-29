// Detect corruption and keep credentials out of plaintext files and dumps.
// A complete physical flash read also exposes the local key. No eFuse writes.
#include "settings.h"
#include "language.h"
#include <stddef.h>
#include <ctype.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "esp_partition.h"
#include "esp_random.h"

#include "mbedtls/gcm.h"
#include "mbedtls/platform_util.h"

enum { BLOCK=4096, CFG_ADDR=0xfe0000, FORMAT_V1=0x34434631, FORMAT=0x34434632 };
typedef struct {
    uint32_t magic, sequence;
    uint8_t nonce[12], tag[16], encrypted[sizeof(live_settings_t)];
} record_t;
typedef struct {
    record_t r;
    uint8_t local_key[32];
    live_settings_t plain;
    mbedtls_gcm_context gcm;
} scratch_t;
_Static_assert(sizeof(record_t)<2048, "One record per sector");
_Static_assert(offsetof(live_settings_t, language)==610, "v1 credential layout must stay intact");
_Static_assert(sizeof(live_settings_t)==611, "Update format before changing fields");
static const esp_partition_t *partition(void) {
    // Verified erased space outside the vendor partition table. The IDF
    // refuses overlaps. Register in RAM without modifying the table.
    static const esp_partition_t *p;
    if (!p && esp_partition_register_external(NULL, CFG_ADDR, 2*BLOCK, "livecfg",
        ESP_PARTITION_TYPE_DATA, 0x40, &p) != ESP_OK) return NULL;
    return p && p->address==CFG_ADDR && p->size==2*BLOCK ? p : NULL;
}
static bool valid(const live_settings_t *s) {
    size_t a=strnlen(s->ssid,sizeof(s->ssid)), b=strnlen(s->password,sizeof(s->password));
    size_t k=strnlen(s->key,sizeof(s->key));
    if (s->language >= LANG_COUNT || (!a && !k && s->language==LANG_KO) ||
        a>32 || (a ? (b<8 || b>64) : b!=0)) return false;
    if (b==64)
        for (size_t i=0;i<b;++i) if (!isxdigit((unsigned char)s->password[i])) return false;
    if (k && (k<16 || k>511)) return false;
    for (size_t i=0;i<k;++i) if (s->key[i]<33 || s->key[i]>126) return false;
    return true;
}
static void dispose(scratch_t *s) {
    mbedtls_platform_zeroize(s,sizeof(*s));
    free(s);
}
static esp_err_t read_slot(const esp_partition_t *p, unsigned i, scratch_t *s) {
    record_t *r=&s->r;
    size_t offset=i*BLOCK;
    esp_err_t err=esp_partition_read(p,offset,r,sizeof(*r));
    if (err) return err;
    if (r->magic!=FORMAT && r->magic!=FORMAT_V1) return ESP_ERR_NOT_FOUND;
    // Authenticate a previous record using its original length and AAD. Do
    // not rewrite at boot. A later explicit save upgrades the inactive slot.
    size_t length = r->magic == FORMAT_V1 ? offsetof(live_settings_t, language) : sizeof(s->plain);
    s->plain.language = LANG_KO;
    err=esp_partition_read(p,offset+BLOCK-sizeof(s->local_key),s->local_key,sizeof(s->local_key));
    if (err) return err;
    mbedtls_gcm_init(&s->gcm);
    int rc=mbedtls_gcm_setkey(&s->gcm,MBEDTLS_CIPHER_ID_AES,s->local_key,256);
    if (!rc) rc=mbedtls_gcm_auth_decrypt(&s->gcm,length,r->nonce,sizeof(r->nonce),
                        (const uint8_t*)r,8,r->tag,sizeof(r->tag),r->encrypted,(uint8_t*)&s->plain);
    mbedtls_gcm_free(&s->gcm);
    return !rc && valid(&s->plain) ? ESP_OK : ESP_ERR_INVALID_CRC;
}
static esp_err_t latest(const esp_partition_t *p,scratch_t *s,live_settings_t *out,
                          int *slot,uint32_t *seq) {
    *slot=-1;
    *seq=0;
    for (int i=0;i<2;++i) {
        esp_err_t err=read_slot(p,i,s);
        if (err==ESP_ERR_NOT_FOUND || err==ESP_ERR_INVALID_CRC) continue;
        if (err) return err;
        if (*slot<0 || s->r.sequence>*seq) {
            *slot=i;
            *seq=s->r.sequence;
            if(out) *out=s->plain;
        }
    }
    return ESP_OK;
}
esp_err_t settings_load(live_settings_t *out) {
    if (!out) return ESP_ERR_INVALID_ARG;
    mbedtls_platform_zeroize(out,sizeof(*out));
    const esp_partition_t *p=partition();
    if (!p) return ESP_ERR_NOT_FOUND;
    scratch_t *s=calloc(1,sizeof(*s));
    if (!s) return ESP_ERR_NO_MEM;
    int slot;
    uint32_t seq;
    esp_err_t err=latest(p,s,out,&slot,&seq);
    dispose(s);
    if (err) mbedtls_platform_zeroize(out,sizeof(*out));
    return err ? err : slot<0 ? ESP_ERR_NOT_FOUND : ESP_OK;
}

esp_err_t settings_save(const live_settings_t *in) {
    if (!in || !valid(in)) return ESP_ERR_INVALID_ARG;
    const esp_partition_t *p=partition();
    if (!p) return ESP_ERR_NOT_FOUND;

    scratch_t *s=calloc(1,sizeof(*s));
    if (!s) return ESP_ERR_NO_MEM;
    int slot;
    uint32_t seq;
    esp_err_t err=latest(p,s,NULL,&slot,&seq);
    if (err || seq==UINT32_MAX) {
        dispose(s);
        return err ? err : ESP_ERR_INVALID_STATE;
    }
    int target=slot==0 ? 1 : 0;
    size_t offset=target*BLOCK;
    mbedtls_platform_zeroize(s,sizeof(*s));
    record_t *r=&s->r;
    r->magic=FORMAT;
    r->sequence=seq+1;
    esp_fill_random(s->local_key,sizeof(s->local_key));
    esp_fill_random(r->nonce,sizeof(r->nonce));
    // Never retain removed secrets in unused bytes after a terminator.
    live_settings_t clean={0};
    clean.language=in->language;
    memcpy(clean.ssid,in->ssid,strlen(in->ssid));
    memcpy(clean.password,in->password,strlen(in->password));
    memcpy(clean.key,in->key,strlen(in->key));
    mbedtls_gcm_init(&s->gcm);
    int rc=mbedtls_gcm_setkey(&s->gcm,MBEDTLS_CIPHER_ID_AES,s->local_key,256);
    if (!rc) rc=mbedtls_gcm_crypt_and_tag(&s->gcm,MBEDTLS_GCM_ENCRYPT,sizeof(clean),
                        r->nonce,sizeof(r->nonce),(const uint8_t*)r,8,(const uint8_t*)&clean,
                        r->encrypted,sizeof(r->tag),r->tag);
    mbedtls_gcm_free(&s->gcm);
    if (rc) err=ESP_FAIL;
    if (!err) err=esp_partition_erase_range(p,offset,BLOCK);
    if (!err) err=esp_partition_write(p,offset+BLOCK-sizeof(s->local_key),s->local_key,sizeof(s->local_key));
    if (!err) err=esp_partition_write(p,offset,r,sizeof(*r));
    if (!err) err=read_slot(p,target,s);
    if (!err && (s->r.sequence!=seq+1 || memcmp(&s->plain,&clean,sizeof(clean)))) err=ESP_ERR_INVALID_CRC;
    mbedtls_platform_zeroize(&clean,sizeof(clean));
    // Keep the previous record until the replacement is fully readable.
    if (!err && slot>=0) err=esp_partition_erase_range(p,slot*BLOCK,BLOCK);
    dispose(s);
    return err;
}

esp_err_t settings_erase(void) {
    const esp_partition_t *p=partition();
    return p ? esp_partition_erase_range(p,0,2*BLOCK) : ESP_ERR_NOT_FOUND;
}
