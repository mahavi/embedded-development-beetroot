#ifndef DS1307_H
#define DS1307_H

#include <stdint.h>
#include "stm32f4xx_hal.h"

typedef struct {
    uint16_t year;
    uint8_t month;
    uint8_t day;
    uint8_t hours;
    uint8_t minutes;
    uint8_t seconds;
} DS1307_DateTime;

// Start the oscillator if the clock-halt bit is set.
HAL_StatusTypeDef ds1307_start_clock(I2C_HandleTypeDef *hi2c);
HAL_StatusTypeDef ds1307_read_time(I2C_HandleTypeDef *hi2c,  DS1307_DateTime *time);

#endif /* DS1307_H */
