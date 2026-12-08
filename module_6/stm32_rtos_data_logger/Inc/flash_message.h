#ifndef FLASH_MESSAGE_H
#define FLASH_MESSAGE_H

#include "sensor_reading.h"
#include <stdbool.h>

typedef struct {
  SensorReading reading;
  bool flush;
} FlashMessage;

#endif /* FLASH_MESSAGE_H */
