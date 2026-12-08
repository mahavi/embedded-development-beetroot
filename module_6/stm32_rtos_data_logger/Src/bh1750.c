#include "bh1750.h"

#include <stddef.h>

#define BH1750_I2C_ADDRESS (0x23U << 1) // ADDR low, shifted for STM32 HAL
#define BH1750_CONTINUOUS_HIGH_RES 0x10U
#define BH1750_TIMEOUT_MS 100U

HAL_StatusTypeDef bh1750_start(I2C_HandleTypeDef *hi2c) {
  if (hi2c == NULL) {
    return HAL_ERROR;
  }

  uint8_t command = BH1750_CONTINUOUS_HIGH_RES;
  return HAL_I2C_Master_Transmit(hi2c, BH1750_I2C_ADDRESS, &command, 1U,
                                 BH1750_TIMEOUT_MS);
}

HAL_StatusTypeDef bh1750_read_lux(I2C_HandleTypeDef *hi2c, uint16_t *lux) {
  if (hi2c == NULL || lux == NULL) {
    return HAL_ERROR;
  }

  uint8_t data[2];
  HAL_StatusTypeDef status = HAL_I2C_Master_Receive(
      hi2c, BH1750_I2C_ADDRESS, data, sizeof(data), BH1750_TIMEOUT_MS);

  if (status != HAL_OK) {
    return status;
  }

  uint16_t raw = (uint16_t)(((uint16_t)data[0] << 8) | data[1]);

  // raw / 1.2 = raw * 5 / 6. Add 3 to round to the nearest whole lux.
  *lux = (uint16_t)(((uint32_t)raw * 5U + 3U) / 6U);
  return HAL_OK;
}