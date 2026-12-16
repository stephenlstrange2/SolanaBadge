#include "solana_badge/i2c_bus.h"
#include "solana_badge/board.h"
#include "esp_log.h"

static const char *TAG = "i2c";
static i2c_master_bus_handle_t s_bus;

esp_err_t i2c_bus_init(void)
{
    const i2c_master_bus_config_t cfg = {
        .i2c_port = I2C_PORT,
        .sda_io_num = PIN_I2C_SDA,
        .scl_io_num = PIN_I2C_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags = { .enable_internal_pullup = true },
    };
    esp_err_t err = i2c_new_master_bus(&cfg, &s_bus);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "bus init failed: %s", esp_err_to_name(err));
        return err;
    }
    ESP_LOGI(TAG, "bus up: SDA=%d SCL=%d @ %d Hz", PIN_I2C_SDA, PIN_I2C_SCL,
             I2C_BUS_HZ);
    return ESP_OK;
}

i2c_master_bus_handle_t i2c_bus_handle(void)
{
    return s_bus;
}

esp_err_t i2c_bus_add_device(uint8_t addr, i2c_master_dev_handle_t *out)
{
    const i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr,
        .scl_speed_hz = I2C_BUS_HZ,
    };
    return i2c_master_bus_add_device(s_bus, &cfg, out);
}

esp_err_t i2c_bus_read_reg(i2c_master_dev_handle_t dev, uint8_t reg,
                           uint8_t *data, size_t len)
{
    return i2c_master_transmit_receive(dev, &reg, 1, data, len, 100);
}

esp_err_t i2c_bus_write_reg(i2c_master_dev_handle_t dev, uint8_t reg,
                            const uint8_t *data, size_t len)
{
    uint8_t buf[1 + 8];
    if (len > sizeof(buf) - 1) return ESP_ERR_INVALID_ARG;
    buf[0] = reg;
    for (size_t i = 0; i < len; i++) buf[1 + i] = data[i];
    return i2c_master_transmit(dev, buf, 1 + len, 100);
}