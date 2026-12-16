// Тип джерела запиту на глибокий сон, ідея така: 
// коли кожен надішле запит тоді буде глибокий сон
#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

#define DEEP_SLEEP_TIME_MS  (60000) // час сну
#define DEEP_SLEEP_WATCHDOG_TIME_MS  (10000) // час вотчдога

typedef enum {
    DEEP_SLEEP_REQUEST_BY_LIGHT_SENSOR = 0,
    DEEP_SLEEP_REQUEST_BY_BATTERY,
    DEEP_SLEEP_REQUEST_BY_BATTERY_MEASUREMENT,
    DEEP_SLEEP_REQUEST_MAX   /* Кількість джерел запиту (має бути останнім) */
} deep_sleep_requester_t;

void deep_sleep_request(deep_sleep_requester_t who_requested);
void deep_sleep_for_time(uint32_t time_ms);

/* Вотчдог засинання: якщо за timeout_ms ніхто штатно не заснув (deep_sleep_request),
 * пристрій примусово піде в глибокий сон. Працює на esp_timer, без окремої таски. */
esp_err_t deep_sleep_watchdog_start(uint32_t timeout_ms);

/* "Додати час до таймера": зсуває дедлайн примусового сну на extra_ms вперед.
 * Можна викликати з будь-якої таски (Zigbee колбеки, таски сенсорів).
 * Повертає ESP_ERR_INVALID_STATE, якщо вотчдог не запущений. */
esp_err_t deep_sleep_watchdog_add_time(uint32_t extra_ms);

/* Скільки мілісекунд лишилось до примусового сну (0 - вотчдог не активний) */
uint32_t deep_sleep_watchdog_get_remaining_ms(void);

/* Чи активний зараз вотчдог */
bool deep_sleep_watchdog_is_running(void);

/* Зупинити вотчдог (наприклад, коли штатне засинання вже виконано) */
esp_err_t deep_sleep_watchdog_stop(void);

/* Старий API, лишений для сумісності: таска лише стартує вотчдог і самознищується.
 * Використовуйте deep_sleep_watchdog_start() напряму. */
void deep_sleep_task_watchdog(void *pvParameters);