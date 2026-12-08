#ifndef SSD1306_H
#define SSD1306_H

#include "stm32f4xx_hal.h"
#include <stdint.h>

#define SSD1306_LINE_COUNT 8U
#define SSD1306_LINE_COLUMNS 21U

HAL_StatusTypeDef ssd1306_init(I2C_HandleTypeDef *i2c);

HAL_StatusTypeDef ssd1306_write_line(I2C_HandleTypeDef *i2c, uint8_t line,
                                     const char *text);

#endif /* SSD1306_H */
