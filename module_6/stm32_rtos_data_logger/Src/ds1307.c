#include "ds1307.h"

#include <stddef.h>

#define DS1307_I2C_ADDRESS (0x68U << 1) // STM32 HAL expects a shifted address
#define DS1307_SECONDS_REG 0x00U
#define DS1307_CLOCK_HALT_BIT 0x80U

static uint8_t bcd_to_decimal(uint8_t value) {
  return (uint8_t)((value >> 4) * 10U + (value & 0x0FU));
}

HAL_StatusTypeDef ds1307_start_clock(I2C_HandleTypeDef *hi2c) {
  if (hi2c == NULL) {
    return HAL_ERROR;
  }

  uint8_t seconds_register;
  HAL_StatusTypeDef status = HAL_I2C_Mem_Read(
      hi2c, DS1307_I2C_ADDRESS, DS1307_SECONDS_REG, I2C_MEMADD_SIZE_8BIT,
      &seconds_register, sizeof(seconds_register), 100U);

  if (status != HAL_OK || (seconds_register & DS1307_CLOCK_HALT_BIT) == 0U) {
    return status;
  }

  seconds_register &= (uint8_t)~DS1307_CLOCK_HALT_BIT;
  return HAL_I2C_Mem_Write(hi2c, DS1307_I2C_ADDRESS, DS1307_SECONDS_REG,
                           I2C_MEMADD_SIZE_8BIT, &seconds_register,
                           sizeof(seconds_register), 100U);
}

HAL_StatusTypeDef ds1307_read_time(I2C_HandleTypeDef *hi2c,
                                   DS1307_DateTime *time) {
  if (hi2c == NULL || time == NULL) {
    return HAL_ERROR;
  }

  uint8_t registers[7];
  HAL_StatusTypeDef status = HAL_I2C_Mem_Read(
      hi2c, DS1307_I2C_ADDRESS, DS1307_SECONDS_REG, I2C_MEMADD_SIZE_8BIT,
      registers, sizeof(registers), 100U);

  if (status != HAL_OK) {
    return status;
  }

  if ((registers[0] & DS1307_CLOCK_HALT_BIT) != 0U) {
    return HAL_ERROR; // CH bit is set: the oscillator is stopped
  }

  time->seconds = bcd_to_decimal(registers[0] & 0x7FU);
  time->minutes = bcd_to_decimal(registers[1] & 0x7FU);

  uint8_t hour_register = registers[2];
  if ((hour_register & 0x40U) != 0U) {
    uint8_t hour = bcd_to_decimal(hour_register & 0x1FU);
    uint8_t pm_offset = (hour_register & 0x20U) != 0U ? 12U : 0U;
    time->hours = (uint8_t)((hour % 12U) + pm_offset);
  } else {
    time->hours = bcd_to_decimal(hour_register & 0x3FU);
  }

  time->day = bcd_to_decimal(registers[4] & 0x3FU);
  time->month = bcd_to_decimal(registers[5] & 0x1FU);
  time->year = (uint16_t)(2000U + bcd_to_decimal(registers[6]));

  return HAL_OK;
}
