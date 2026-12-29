#include "p4_bus.h"

// GT911 and ES8311 share this controller across audio session boundaries.
static i2c_master_bus_handle_t bus;
esp_err_t p4_bus_init(void)
{
    const i2c_master_bus_config_t cfg = {
        .i2c_port = I2C_NUM_0, .sda_io_num = 7, .scl_io_num = 8,
        .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    return bus ? ESP_OK : i2c_new_master_bus(&cfg, &bus);
}
i2c_master_bus_handle_t p4_shared_bus(void)
{
    return bus;
}
