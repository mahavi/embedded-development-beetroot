#ifndef __SENSOR_READING_H
#define __SENSOR_READING_H

#include <stdint.h>
#include "ds1307.h"

typedef struct {
    DS1307_DateTime datetime;
    uint16_t lux;
} SensorReading;

#endif /* __SENSOR_READING_H */
