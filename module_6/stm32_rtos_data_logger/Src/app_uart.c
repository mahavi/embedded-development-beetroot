#include "app_uart.h"
#include "app.h"
#include "main.h"
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#define UART_LOG_ALERT (UINT8_MAX + 1U)
#define UART_DROPPED_LINE (UINT8_MAX + 2U)

static osMessageQueueId_t s_uart_queue;
static UART_HandleTypeDef *s_uart;
static uint8_t s_rx_byte;
static bool s_rx_dropped;

osStatus_t app_uart_init(void) {
  const osMessageQueueAttr_t attributes = {.name = "uartQueue"};
  s_uart_queue = osMessageQueueNew(64U, sizeof(uint16_t), &attributes);
  return s_uart_queue != NULL ? osOK : osError;
}

void app_uart_notify_log_alert(void) {
  const uint16_t event = UART_LOG_ALERT;
  osMessageQueuePut(s_uart_queue, &event, 0U, 0U);
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart) {
  if (huart != s_uart || huart->ErrorCode != HAL_UART_ERROR_NONE) {
    return;
  }

  // After a lost byte, resynchronize at the next line ending.
  if (!s_rx_dropped || s_rx_byte == '\r' || s_rx_byte == '\n') {
    const uint16_t event = s_rx_dropped ? UART_DROPPED_LINE : s_rx_byte;
    s_rx_dropped = osMessageQueuePut(s_uart_queue, &event, 0U, 0U) != osOK;
  }
  HAL_UART_Receive_IT(huart, &s_rx_byte, 1U);
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart) {
  if (huart != s_uart) {
    return;
  }

  s_rx_dropped = true;
  if (huart->RxState == HAL_UART_STATE_READY) {
    HAL_UART_Receive_IT(huart, &s_rx_byte, 1U);
  }
}

static void uart_print_status(UART_HandleTypeDef *huart) {
  SensorReading reading;
  char reply[64];
  int length;

  if (app_get_latest_reading(&reading)) {
    length = snprintf(
        reply, sizeof(reply), "%02u:%02u:%02u | %u lx\r\n",
        (unsigned)reading.datetime.hours, (unsigned)reading.datetime.minutes,
        (unsigned)reading.datetime.seconds, (unsigned)reading.lux);
  } else {
    length = snprintf(reply, sizeof(reply), "No reading yet\r\n");
  }

  if (length > 0 && (size_t)length < sizeof(reply)) {
    HAL_UART_Transmit(huart, (uint8_t *)reply, (uint16_t)length, 100U);
  }
}

static void uart_process_command(UART_HandleTypeDef *huart, char command[16]) {
  if (strcmp(command, "status") == 0) {
    uart_print_status(huart);
  } else if (strcmp(command, "log on") == 0) {
    app_log_set_status(true);
  } else if (strcmp(command, "log off") == 0) {
    app_log_set_status(false);
  } else if (strcmp(command, "flush") == 0) {
    app_log_flush();
  }
}

void app_uart_run(UART_HandleTypeDef *huart) {
  s_uart = huart;
  if (HAL_UART_Receive_IT(huart, &s_rx_byte, 1U) != HAL_OK) {
    Error_Handler();
  }

  char command[16];
  size_t length = 0;
  bool discard_command = false;
  bool alert_sent = false;

  for (;;) {
    uint32_t receive_timeout = osWaitForever;
    const char *alert = alert_sent ? NULL : app_get_log_alert();
    if (alert != NULL) {
      char reply[32];
      int count = snprintf(reply, sizeof(reply), "%s\r\n", alert);
      if (count > 0 && (size_t)count < sizeof(reply)) {
        alert_sent = HAL_UART_Transmit(huart, (uint8_t *)reply, (uint16_t)count,
                                       100U) == HAL_OK;
      }
      if (!alert_sent) {
        receive_timeout = osKernelGetTickFreq();
      }
    }

    uint16_t event;
    if (osMessageQueueGet(s_uart_queue, &event, NULL, receive_timeout) !=
            osOK ||
        event == UART_LOG_ALERT) {
      continue;
    }

    if (event == UART_DROPPED_LINE) {
      length = 0;
      discard_command = false;
      continue;
    }
    uint8_t byte = (uint8_t)event;
    if (byte == '\r' || byte == '\n') {
      command[length] = '\0';
      if (!discard_command) {
        uart_process_command(huart, command);
      }
      length = 0;
      discard_command = false;
    } else if (length < sizeof(command) - 1U) {
      command[length++] = (char)byte;
    } else {
      discard_command = true;
    }
  }
}
