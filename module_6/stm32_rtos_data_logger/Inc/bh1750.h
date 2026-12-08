#ifndef BH1750_H
#define BH1750_H

#include "stm32f4xx_hal.h"
#include <stdint.h>

HAL_StatusTypeDef bh1750_start(I2C_HandleTypeDef *hi2c);
HAL_StatusTypeDef bh1750_read_lux(I2C_HandleTypeDef *hi2c, uint16_t *lux);

#endif /* BH1750_H */