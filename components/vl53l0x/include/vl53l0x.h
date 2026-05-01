#pragma once

#include <stdint.h>
#include "esp_err.h"
#include "driver/i2c_master.h"

#ifdef __cplusplus
extern "C" {
#endif

#define VL53L0X_I2C_ADDR  0x29

/**
 * @brief Initialize the VL53L0X sensor
 * @param bus_handle I2C master bus handle
 * @return ESP_OK on success
 */
esp_err_t vl53l0x_register_device(i2c_master_bus_handle_t bus_handle);
esp_err_t vl53l0x_init(i2c_master_bus_handle_t bus_handle);

/**
 * @brief Read distance in millimeters from VL53L0X
 * @param range_mm Output: distance in mm
 * @return ESP_OK on success
 */
esp_err_t vl53l0x_read_range(uint16_t *range_mm);

/**
 * @brief Get the I2C device handle for address change or other ops
 */
i2c_master_dev_handle_t vl53l0x_get_dev_handle(void);

#ifdef __cplusplus
}
#endif
