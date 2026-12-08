#ifndef APP_UART_H
#define APP_UART_H

#include "cmsis_os.h"
#include "stm32f4xx_hal.h"

osStatus_t app_uart_init(void);
void app_uart_notify_log_alert(void);
void app_uart_run(UART_HandleTypeDef *huart1);

#endif /* APP_UART_H */
