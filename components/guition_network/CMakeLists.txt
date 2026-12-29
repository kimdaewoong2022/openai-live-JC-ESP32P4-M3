idf_component_register(
    SRCS "network.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES esp_event esp_netif esp_timer esp_wifi esp_driver_uart esp_rom nvs_flash guition_keys
)
