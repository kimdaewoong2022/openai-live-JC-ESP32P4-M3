#include <stdio.h>
#include "bus.h"

static i2c_master_dev_handle_t codec;

esp_err_t write_codec(uint8_t reg, uint8_t value)
{
    uint8_t bytes[] = {reg, value};
    return i2c_master_transmit(codec, bytes, sizeof(bytes), 100);
}

esp_err_t read_codec(uint8_t reg, uint8_t *value)
{
    return i2c_master_transmit_receive(codec, &reg, 1, value, 1, 100);
}

esp_err_t identify_codec(void)
{
    i2c_master_bus_handle_t bus;
    const i2c_master_bus_config_t cfg = {
        .i2c_port = I2C_NUM_0, .sda_io_num = 7, .scl_io_num = 8,
        .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    esp_err_t err = i2c_new_master_bus(&cfg, &bus);
    if (err != ESP_OK) return err;
    err = i2c_master_probe(bus, 0x18, 100);
    printf("I2C sda=7 scl=8 addr=0x18 status=%s\n", esp_err_to_name(err));
    if (err != ESP_OK) return err;
    const i2c_device_config_t device = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = 0x18,
        .scl_speed_hz = 100000,
    };
    err = i2c_master_bus_add_device(bus, &device, &codec);
    if (err != ESP_OK) return err;
    uint8_t id[3];
    for (int i = 0; i < 3; i++) {
        err = read_codec(0xfd + i, &id[i]);
        if (err != ESP_OK) return err;
    }
    printf("CODEC id=0x%02x%02x version=0x%02x\n", id[0], id[1], id[2]);
    return id[0] == 0x83 && id[1] == 0x11 ? ESP_OK : ESP_ERR_NOT_FOUND;
}
