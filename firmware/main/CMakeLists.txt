get_filename_component(repo "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
idf_component_register(SRCS "main.c" "p4_audio.c" "p4_live.c" "wifi.c" "settings.c"
    "p4_bus.c" "screen.c" "motion.c" "p4_panel.c" "ui.c" "p4_notes.c" "phone/p4_phone.c"
    "ui_text.c" "p4_keyboard.c" "note_text.c" "hid_text.c"
    "${repo}/main/pairing_qr.c" "${repo}/vendor/qrcodegen/qrcodegen.c"
    PRIV_INCLUDE_DIRS "." "phone" "${repo}/main" "${repo}/vendor/qrcodegen" "${repo}/components/guition_network/include"
    EMBED_FILES "font.bin" "${repo}/main/orb.bin"
    PRIV_REQUIRES mbedtls esp_hw_support live_esp32 esp_timer log esp_driver_i2c esp_driver_i2s esp_driver_gpio
    esp_driver_usb_serial_jtag espressif__tinyusb espressif__esp_tinyusb esp_wifi esp_event esp_netif lwip esp_psram esp_partition
    esp_lcd esp_driver_ledc guition_phone espressif__esp_hosted espressif__esp_wifi_remote)

# Restrict higher optimization to the small drawing routines.
set_source_files_properties(motion.c p4_panel.c PROPERTIES COMPILE_OPTIONS "-O2")
