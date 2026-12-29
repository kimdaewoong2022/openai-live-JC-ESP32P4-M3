idf_component_register(
    SRCS "phone.c" "certificate.c"
    INCLUDE_DIRS "include"
    EMBED_FILES "setup.html" "setup.js"
    PRIV_REQUIRES esp_https_server esp_netif esp_timer esp_hw_support mbedtls
)
