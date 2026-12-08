#include "app.h"
#include "app_uart.h"
#include "bh1750.h"
#include "cmsis_os2.h"
#include "ds1307.h"
#include "ssd1306.h"
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#define LOG_INTERVAL_MINUTES 1U
#define SENSOR_READ_REQUEST (1U << 0)
#define LOG_SECTOR_ADDRESS 0x0800C000U
#define LOG_SECTOR_SIZE (16U * 1024U)
#define LOG_RECORD_SIZE 8U
#define LOG_RECORD_CAPACITY (LOG_SECTOR_SIZE / LOG_RECORD_SIZE)
#define LOG_FULL_FLAG (1U << 0)
#define LOG_ERROR_FLAG (1U << 1)
#define LOG_PAUSED_FLAG (1U << 2)
#define LOG_FLUSH_REQUEST_FLAG (1U << 3)

extern const uint8_t __logdata_start[];
extern const uint8_t __logdata_end[];

static osEventFlagsId_t s_log_events;

static uint8_t s_log_buffer[LOG_SECTOR_SIZE];
static osMutexId_t i2c_mutex;
static osMutexId_t s_latest_reading_mutex;
static bool s_has_latest_reading;
static SensorReading s_latest_reading;

static const uint8_t days_in_month[] = {31, 28, 31, 30, 31, 30,
                                        31, 31, 30, 31, 30, 31};

static bool datetime_is_valid(const DS1307_DateTime *time) {
  if (time->year < 2000U || time->year > 2099U || time->month < 1U ||
      time->month > 12U || time->hours > 23U || time->minutes > 59U ||
      time->seconds > 59U) {
    return false;
  }

  bool leap_year = (time->year % 4U) == 0U;
  uint32_t max_day = days_in_month[time->month - 1U];
  if (time->month == 2U && leap_year) {
    max_day++;
  }
  return time->day >= 1U && time->day <= max_day;
}

static uint32_t datetime_to_timestamp(const DS1307_DateTime *time) {
  bool leap_year = (time->year % 4U) == 0U;
  uint32_t days = 0U;
  for (uint32_t year = 2000U; year < time->year; year++) {
    days += (year % 4U == 0U) ? 366U : 365U;
  }
  for (uint32_t month = 1U; month < time->month; month++) {
    days += days_in_month[month - 1U];
    if (month == 2U && leap_year) {
      days++;
    }
  }
  days += time->day - 1U;

  return days * 86400U + time->hours * 3600U + time->minutes * 60U +
         time->seconds;
}

osStatus_t app_init(void) {
  const osMutexAttr_t i2c_mutex_attr = {.name = "I2CMutex",
                                        .attr_bits = osMutexPrioInherit};
  i2c_mutex = osMutexNew(&i2c_mutex_attr);

  const osMutexAttr_t latest_reading_attr = {.name = "LatestReadingMutex",
                                             .attr_bits = osMutexPrioInherit};
  s_latest_reading_mutex = osMutexNew(&latest_reading_attr);

  s_log_events = osEventFlagsNew(NULL);

  return i2c_mutex != NULL && s_latest_reading_mutex != NULL &&
                 s_log_events != NULL
             ? osOK
             : osError;
}

bool app_get_latest_reading(SensorReading *out) {
  if (out == NULL ||
      osMutexAcquire(s_latest_reading_mutex, osWaitForever) != osOK) {
    return false;
  }

  bool has_reading = s_has_latest_reading;
  if (has_reading) {
    *out = s_latest_reading;
  }

  osMutexRelease(s_latest_reading_mutex);
  return has_reading;
}

const char *app_get_log_alert(void) {
  uint32_t flags = osEventFlagsGet(s_log_events);
  if ((flags & LOG_ERROR_FLAG) != 0U) {
    return "FLASH ERROR";
  }
  if ((flags & LOG_FULL_FLAG) != 0U) {
    return "LOG FULL";
  }
  return NULL;
}

void app_log_set_status(bool log_on) {
  if (log_on) {
    osEventFlagsClear(s_log_events, LOG_PAUSED_FLAG);
  } else {
    osEventFlagsSet(s_log_events, LOG_PAUSED_FLAG);
  }
}

void app_log_flush(void) {
  if (app_get_log_alert() == NULL) {
    osEventFlagsSet(s_log_events, LOG_FLUSH_REQUEST_FLAG);
  }
}

static void log_forward_flush(osMessageQueueId_t flash_queue) {
  // Clearing the request returns the flags from before the clear.
  uint32_t flags = osEventFlagsClear(s_log_events, LOG_FLUSH_REQUEST_FLAG);
  if ((flags & (osFlagsError | LOG_FULL_FLAG | LOG_ERROR_FLAG)) != 0U ||
      (flags & LOG_FLUSH_REQUEST_FLAG) == 0U) {
    return;
  }

  const FlashMessage message = {.flush = true};
  if (osMessageQueuePut(flash_queue, &message, 0U, 0U) != osOK) {
    osEventFlagsSet(s_log_events, LOG_FLUSH_REQUEST_FLAG);
  }
}

void app_manager_run(I2C_HandleTypeDef *hi2c1, UART_HandleTypeDef *huart1,
                     osThreadId_t sensor_task, osMessageQueueId_t display_queue,
                     osMessageQueueId_t flash_queue,
                     osMessageQueueId_t sensor_queue) {
  if (ds1307_start_clock(hi2c1) != HAL_OK) {
    uint8_t message[] = "DS1307 clock startup failed\r\n";
    HAL_UART_Transmit(huart1, message, sizeof(message) - 1U, 100U);
  }

  if (bh1750_start(hi2c1) != HAL_OK) {
    uint8_t message[] = "bh1750 sensor startup failed\r\n";
    HAL_UART_Transmit(huart1, message, sizeof(message) - 1U, 100U);
  }

  if (ssd1306_init(hi2c1) != HAL_OK) {
    uint8_t message[] = "SSD1306 display startup failed\r\n";
    HAL_UART_Transmit(huart1, message, sizeof(message) - 1U, 100U);
  }

  osDelay(osKernelGetTickFreq());

  const uint32_t ticks_per_second = osKernelGetTickFreq();
  const uint32_t sensor_timeout = (ticks_per_second + 1U) / 2U;
  uint32_t next_wake = osKernelGetTickCount();

  const uint32_t log_interval_ticks =
      LOG_INTERVAL_MINUTES * 60U * ticks_per_second;
  uint32_t last_log_tick = next_wake;

  for (;;) {
    log_forward_flush(flash_queue);

    DisplayMessage display_message = {0};
    uint32_t flags = osThreadFlagsSet(sensor_task, SENSOR_READ_REQUEST);

    if ((flags & osFlagsError) == 0U) {
      osStatus_t status =
          osMessageQueueGet(sensor_queue, &display_message.reading, NULL,
                            sensor_timeout);

      if (status == osOK) {
        display_message.has_reading = true;

        uint32_t now = osKernelGetTickCount();
        if ((now - last_log_tick) >= log_interval_ticks &&
            (osEventFlagsGet(s_log_events) &
             (LOG_PAUSED_FLAG | LOG_FULL_FLAG | LOG_ERROR_FLAG)) == 0U) {
          const FlashMessage message = {.reading = display_message.reading};
          if (osMessageQueuePut(flash_queue, &message, 0U, 0U) == osOK) {
            last_log_tick = now;
          }
        }

        if (osMutexAcquire(s_latest_reading_mutex, osWaitForever) == osOK) {
          s_latest_reading = display_message.reading;
          s_has_latest_reading = true;
          osMutexRelease(s_latest_reading_mutex);
        }
      }
    }

    osMessageQueuePut(display_queue, &display_message, 0U, 0U);

    next_wake += ticks_per_second;
    if (osDelayUntil(next_wake) != osOK) {
      // Resume from the current tick if this cycle missed its deadline.
      next_wake = osKernelGetTickCount();
    }
  }
}

static const char *log_display_status(void) {
  uint32_t flags = osEventFlagsGet(s_log_events);
  if ((flags & LOG_ERROR_FLAG) != 0U) {
    return "LOG ERROR";
  }
  if ((flags & LOG_FULL_FLAG) != 0U) {
    return "LOG FULL";
  }
  return (flags & LOG_PAUSED_FLAG) != 0U ? "LOG OFF" : "LOG ON";
}

void app_display_run(I2C_HandleTypeDef *hi2c1,
                     osMessageQueueId_t display_queue) {
  bool received_reading = false;
  const char *shown_log_status = NULL;

  for (;;) {
    DisplayMessage message;
    if (osMessageQueueGet(display_queue, &message, NULL, osWaitForever) != osOK) {
      continue;
    }

    bool has_reading = message.has_reading;
    received_reading = received_reading || has_reading;
    if (!received_reading) {
      continue;
    }

    const char *log_status = log_display_status();
    bool log_status_changed =
        shown_log_status == NULL || strcmp(log_status, shown_log_status) != 0;
    if (!has_reading && !log_status_changed) {
      continue;
    }

    char clock_line[32];
    char light_line[SSD1306_LINE_COLUMNS + 1U];
    if (has_reading) {
      snprintf(clock_line, sizeof(clock_line), "TIME        %02u:%02u:%02u",
               (unsigned int)message.reading.datetime.hours,
               (unsigned int)message.reading.datetime.minutes,
               (unsigned int)message.reading.datetime.seconds);
      snprintf(light_line, sizeof(light_line), "LIGHT       %5u LX",
               (unsigned int)message.reading.lux);
    }

    if (osMutexAcquire(i2c_mutex, osWaitForever) == osOK) {
      if (has_reading && ssd1306_write_line(hi2c1, 2U, clock_line) == HAL_OK) {
        ssd1306_write_line(hi2c1, 4U, light_line);
      }
      if (log_status_changed &&
          ssd1306_write_line(hi2c1, 6U, log_status) == HAL_OK) {
        shown_log_status = log_status;
      }
      osMutexRelease(i2c_mutex);
    }
  }
}

static bool log_erase_and_program(size_t record_count) {
  uintptr_t flash_start = (uintptr_t)__logdata_start;
  uintptr_t flash_end = (uintptr_t)__logdata_end;
  if (flash_start != LOG_SECTOR_ADDRESS ||
      flash_end - flash_start != LOG_SECTOR_SIZE) {
    return false;
  }

  if (HAL_FLASH_Unlock() != HAL_OK) {
    return false;
  }

  FLASH_EraseInitTypeDef erase = {
      .TypeErase = FLASH_TYPEERASE_SECTORS,
      .Sector = FLASH_SECTOR_3,
      .NbSectors = 1U,
      .VoltageRange = FLASH_VOLTAGE_RANGE_3,
  };
  uint32_t sector_error;
  HAL_StatusTypeDef status = HAL_FLASHEx_Erase(&erase, &sector_error);

  // Unused bytes stay at 0xFF after erase.
  const size_t bytes_to_write = record_count * LOG_RECORD_SIZE;
  for (uint32_t offset = 0; status == HAL_OK && offset < bytes_to_write;
       offset += sizeof(uint32_t)) {
    uint32_t word;
    memcpy(&word, &s_log_buffer[offset], sizeof(word));
    status =
        HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD, flash_start + offset, word);
  }

  HAL_StatusTypeDef lock_status = HAL_FLASH_Lock();
  return status == HAL_OK && lock_status == HAL_OK;
}

static void log_buffer_reading(SensorReading reading, size_t record_index) {
  uint32_t timestamp = datetime_to_timestamp(&reading.datetime);
  uint8_t *record = &s_log_buffer[record_index * LOG_RECORD_SIZE];

  // Encode the timestamp and lux in little-endian order.
  record[0] = (uint8_t)timestamp;
  record[1] = (uint8_t)(timestamp >> 8);
  record[2] = (uint8_t)(timestamp >> 16);
  record[3] = (uint8_t)(timestamp >> 24);
  record[4] = (uint8_t)reading.lux;
  record[5] = (uint8_t)(reading.lux >> 8);
  record[6] = 0xFFU;
  record[7] = 0xFFU;
}

void app_flash_writer_run(osMessageQueueId_t flash_queue) {
  size_t buffered_records = 0U;

  while (buffered_records < LOG_RECORD_CAPACITY) {
    FlashMessage message;
    if (osMessageQueueGet(flash_queue, &message, NULL, osWaitForever) != osOK) {
      continue;
    }

    if (message.flush) {
      if (buffered_records != 0U) {
        break;
      }
      continue;
    }

    log_buffer_reading(message.reading, buffered_records);
    ++buffered_records;
  }

  bool written = log_erase_and_program(buffered_records);
  osEventFlagsSet(s_log_events, written ? LOG_FULL_FLAG : LOG_ERROR_FLAG);
  app_uart_notify_log_alert();
  osThreadExit();
}

void app_sensor_run(I2C_HandleTypeDef *hi2c1, osMessageQueueId_t sensor_queue) {
  for (;;) {
    uint32_t flags =
        osThreadFlagsWait(SENSOR_READ_REQUEST, osFlagsWaitAny, osWaitForever);

    if ((flags & osFlagsError) != 0U) {
      continue;
    }

    uint16_t lux;
    DS1307_DateTime date;

    HAL_StatusTypeDef lux_status = HAL_ERROR;
    HAL_StatusTypeDef rtc_status = HAL_ERROR;

    if (osMutexAcquire(i2c_mutex, osWaitForever) == osOK) {
      lux_status = bh1750_read_lux(hi2c1, &lux);
      rtc_status = ds1307_read_time(hi2c1, &date);
      osMutexRelease(i2c_mutex);
    }

    if (lux_status == HAL_OK && rtc_status == HAL_OK &&
        datetime_is_valid(&date)) {
      SensorReading reading = {
          .datetime = date,
          .lux = lux,
      };

      osMessageQueuePut(sensor_queue, &reading, 0U, osWaitForever);
    }
  }
}
