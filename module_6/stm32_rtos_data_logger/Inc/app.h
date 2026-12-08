#ifndef APP_H
#define APP_H

#include "cmsis_os.h"
#include "flash_message.h"
#include "stm32f4xx_hal.h"
#include <stdbool.h>

typedef struct {
  SensorReading reading;
  bool has_reading;
} DisplayMessage;

osStatus_t app_init(void);

bool app_get_latest_reading(SensorReading *out);
const char *app_get_log_alert(void);
void app_log_set_status(bool log_on);
void app_log_flush(void);

void app_manager_run(I2C_HandleTypeDef *hi2c1, UART_HandleTypeDef *huart1,
                     osThreadId_t sensor_task, osMessageQueueId_t display_queue,
                     osMessageQueueId_t flash_queue,
                     osMessageQueueId_t sensor_queue);

void app_display_run(I2C_HandleTypeDef *hi2c1,
                     osMessageQueueId_t display_queue);

void app_flash_writer_run(osMessageQueueId_t flashQueue);

void app_sensor_run(I2C_HandleTypeDef *hi2c1, osMessageQueueId_t sensor_queue);

#endif /* APP_H */
