/* Shared I2C master bus (GPIO10 SDA / GPIO9 SCL) for TCA9534 + SE050. */
#pragma once

#include "esp_err.h"
#include "driver/i2c_master.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Create the bus. Call once from app_main before any device init. */
esp_err_t i2c_bus_init(void);

/* The bus handle, for adding devices (i2c_master_bus_add_device). */
i2c_master_bus_handle_t i2c_bus_handle(void);

/* Add a 7-bit device on the shared bus. */
esp_err_t i2c_bus_add_device(uint8_t addr, i2c_master_dev_handle_t *out);

/* Register helpers: write reg then read / write payload. */
esp_err_t i2c_bus_read_reg(i2c_master_dev_handle_t dev, uint8_t reg,
                           uint8_t *data, size_t len);
esp_err_t i2c_bus_write_reg(i2c_master_dev_handle_t dev, uint8_t reg,
                            const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif