#include "certificate.h"

#include <string.h>
#include <time.h>
#include "esp_random.h"
#include "mbedtls/oid.h"
#include "mbedtls/pk.h"
#include "mbedtls/platform_util.h"
#include "mbedtls/sha256.h"
#include "mbedtls/x509_crt.h"

// Registration runs only on the active Wi-Fi station so the hardware RNG is
// seeded by the radio. No TLS keys, CA credentials or seeds are baked in.
static int random_bytes(void *unused, unsigned char *out, size_t bytes)
{
    (void)unused;
    esp_fill_random(out, bytes);
    return 0;
}

static bool utc(time_t seconds, char out[15])
{
    struct tm date;
    return gmtime_r(&seconds, &date) && strftime(out, 15, "%Y%m%d%H%M%S", &date) == 14;
}

bool phone_identity_generate(phone_identity_t *id, char fingerprint[65], const uint8_t ip[4])
{
    bool success = false;
    mbedtls_pk_context key;
    mbedtls_x509write_cert cert;
    mbedtls_pk_init(&key);
    mbedtls_x509write_crt_init(&cert);
    unsigned char serial[16], digest[32];
    esp_fill_random(serial, sizeof(serial));
    serial[0] = (serial[0] & 0x7f) | 1;
    const char *name = "CN=GUITION Local Setup";
    mbedtls_x509_san_list san = {0};
    san.node.type = MBEDTLS_X509_SAN_IP_ADDRESS;
    san.node.san.unstructured_name.p = (unsigned char *)ip;
    san.node.san.unstructured_name.len = 4;
    mbedtls_asn1_sequence usage = {
        .buf = {.tag = MBEDTLS_ASN1_OID, .len = MBEDTLS_OID_SIZE(MBEDTLS_OID_SERVER_AUTH),
                .p = (unsigned char *)MBEDTLS_OID_SERVER_AUTH},
    };
    // Permit time for small differences between the handset and the board.
    // The server lifetime is enforced separately using the monotonic clock.
    time_t now = time(NULL);
    char from[15], to[15];
    if (now < 1704067200) {
        // Wi-Fi can be up before SNTP. The private key is still single-session.
        strcpy(from, "20240101000000");
        strcpy(to, "20340101000000");
    } else if (!utc(now - 3600, from) || !utc(now + 3600, to)) {
        goto done;
    }
    if (mbedtls_pk_setup(&key, mbedtls_pk_info_from_type(MBEDTLS_PK_ECKEY)) ||
        mbedtls_ecp_gen_key(MBEDTLS_ECP_DP_SECP256R1, mbedtls_pk_ec(key), random_bytes, NULL))
        goto done;

    mbedtls_x509write_crt_set_version(&cert, MBEDTLS_X509_CRT_VERSION_3);
    mbedtls_x509write_crt_set_subject_key(&cert, &key);
    mbedtls_x509write_crt_set_issuer_key(&cert, &key);
    mbedtls_x509write_crt_set_md_alg(&cert, MBEDTLS_MD_SHA256);
    if (mbedtls_x509write_crt_set_serial_raw(&cert, serial, sizeof(serial)) ||
        mbedtls_x509write_crt_set_subject_name(&cert, name) ||
        mbedtls_x509write_crt_set_issuer_name(&cert, name) ||
        mbedtls_x509write_crt_set_validity(&cert, from, to) ||
        mbedtls_x509write_crt_set_basic_constraints(&cert, 0, -1) ||
        mbedtls_x509write_crt_set_key_usage(&cert, MBEDTLS_X509_KU_DIGITAL_SIGNATURE) ||
        mbedtls_x509write_crt_set_ext_key_usage(&cert, &usage) ||
        mbedtls_x509write_crt_set_subject_alternative_name(&cert, &san))
        goto done;
    int n = mbedtls_x509write_crt_der(&cert, id->cert, sizeof(id->cert), random_bytes, NULL);
    if (n <= 0) goto done;
    id->cert_size = (size_t)n;
    if (mbedtls_sha256(id->cert + sizeof(id->cert) - n, n, digest, 0)) goto done;
    n = mbedtls_pk_write_key_der(&key, id->key, sizeof(id->key));
    if (n <= 0) goto done;
    id->key_size = (size_t)n;
    static const char hex[] = "0123456789ABCDEF";
    for (int i = 0; i < 32; ++i) {
        fingerprint[2 * i] = hex[digest[i] >> 4];
        fingerprint[2 * i + 1] = hex[digest[i] & 15];
    }
    fingerprint[64] = 0;
    success = true;
done:
    mbedtls_x509write_crt_free(&cert);
    mbedtls_pk_free(&key);
    if (!success) mbedtls_platform_zeroize(id, sizeof(*id));
    return success;
}
