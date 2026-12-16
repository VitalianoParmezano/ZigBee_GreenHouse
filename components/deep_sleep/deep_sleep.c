#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_sleep.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_check.h"
#include "deep_sleep.h"

static const char *TAG = "DEEP_SLEEP";
static const char *TAG_WATCHDOG = "WATCHDOG";

#define DEEP_SLEEP_WATCHDOG_TIMER_NAME  "deep_sleep_wd"

// Стан вотчдога спільний для всіх тасок, тому дедлайн (int64_t) захищаємо м'ютексом:
// на 32-бітному ядрі таке читання/запис не є атомарними
static SemaphoreHandle_t s_watchdog_mutex = NULL;
static esp_timer_handle_t s_watchdog_timer = NULL;
static int64_t s_watchdog_deadline_us = 0;
static bool s_watchdog_running = false;

void deep_sleep_immidiately(void)
{
    esp_deep_sleep_start();
}

static void deep_sleep_watchdog_timeout_cb(void *arg)
{
    (void)arg;

    ESP_LOGW(TAG_WATCHDOG, "Timeout! Forcing deep sleep for %lu ms.", (unsigned long)DEEP_SLEEP_TIME_MS);

    deep_sleep_for_time(DEEP_SLEEP_TIME_MS);
}

esp_err_t deep_sleep_watchdog_start(uint32_t timeout_ms)
{
    if (timeout_ms == 0) {
        ESP_LOGE(TAG_WATCHDOG, "Invalid watchdog timeout: 0 ms");
        return ESP_ERR_INVALID_ARG;
    }

    if (s_watchdog_mutex == NULL) {
        s_watchdog_mutex = xSemaphoreCreateMutex();
    }
    ESP_RETURN_ON_FALSE(s_watchdog_mutex != NULL, ESP_ERR_NO_MEM, TAG_WATCHDOG,
                        "Failed to create watchdog mutex");

    if (s_watchdog_timer == NULL) {
        const esp_timer_create_args_t timer_args = {
            .callback = deep_sleep_watchdog_timeout_cb,
            .arg = NULL,
            .dispatch_method = ESP_TIMER_TASK, // колбек виконується в тасці esp_timer
            .name = DEEP_SLEEP_WATCHDOG_TIMER_NAME,
        };
        ESP_RETURN_ON_ERROR(esp_timer_create(&timer_args, &s_watchdog_timer), TAG_WATCHDOG,
                            "Failed to create watchdog timer");
    }

    xSemaphoreTake(s_watchdog_mutex, portMAX_DELAY);

    (void)esp_timer_stop(s_watchdog_timer); // таймер міг бути неактивним - це нормально
    s_watchdog_deadline_us = esp_timer_get_time() + (int64_t)timeout_ms * 1000;
    esp_err_t err = esp_timer_start_once(s_watchdog_timer, (uint64_t)timeout_ms * 1000);
    s_watchdog_running = (err == ESP_OK);

    xSemaphoreGive(s_watchdog_mutex);

    if (err == ESP_OK) {
        ESP_LOGI(TAG_WATCHDOG, "Emergency sleep timer started: %lu ms", (unsigned long)timeout_ms);
    } else {
        ESP_LOGE(TAG_WATCHDOG, "Failed to start watchdog timer: %s", esp_err_to_name(err));
    }

    return err;
}

esp_err_t deep_sleep_watchdog_add_time(uint32_t extra_ms)
{
    if (extra_ms == 0) {
        return ESP_OK;
    }

    if (s_watchdog_mutex == NULL) {
        ESP_LOGE(TAG_WATCHDOG, "Watchdog is not started, can not add %lu ms", (unsigned long)extra_ms);
        return ESP_ERR_INVALID_STATE;
    }

    xSemaphoreTake(s_watchdog_mutex, portMAX_DELAY);

    if (!s_watchdog_running || !esp_timer_is_active(s_watchdog_timer)) {
        xSemaphoreGive(s_watchdog_mutex);
        ESP_LOGE(TAG_WATCHDOG, "Watchdog is not running, can not add %lu ms", (unsigned long)extra_ms);
        return ESP_ERR_INVALID_STATE;
    }

    // Новий дедлайн = старий дедлайн + доданий час
    int64_t new_deadline_us = s_watchdog_deadline_us + (int64_t)extra_ms * 1000;
    int64_t remaining_us = new_deadline_us - esp_timer_get_time();

    if (remaining_us <= 0) {
        xSemaphoreGive(s_watchdog_mutex);
        ESP_LOGW(TAG_WATCHDOG, "Watchdog already timed out, can not add %lu ms", (unsigned long)extra_ms);
        return ESP_ERR_INVALID_STATE;
    }

    (void)esp_timer_stop(s_watchdog_timer);
    s_watchdog_deadline_us = new_deadline_us;

    esp_err_t err = esp_timer_start_once(s_watchdog_timer, (uint64_t)remaining_us);
    s_watchdog_running = (err == ESP_OK);

    xSemaphoreGive(s_watchdog_mutex);

    if (err == ESP_OK) {
        ESP_LOGI(TAG_WATCHDOG, "Timer extended by %lu ms, %lld ms left before forced sleep",
                 (unsigned long)extra_ms, (long long)(remaining_us / 1000));
    } else {
        ESP_LOGE(TAG_WATCHDOG, "Failed to restart watchdog timer: %s", esp_err_to_name(err));
    }

    return err;
}

uint32_t deep_sleep_watchdog_get_remaining_ms(void)
{
    if (s_watchdog_mutex == NULL) {
        return 0;
    }

    xSemaphoreTake(s_watchdog_mutex, portMAX_DELAY);

    int64_t remaining_us = s_watchdog_running ? (s_watchdog_deadline_us - esp_timer_get_time()) : 0;

    xSemaphoreGive(s_watchdog_mutex);

    if (remaining_us <= 0) {
        return 0;
    }

    return (uint32_t)(remaining_us / 1000);
}

bool deep_sleep_watchdog_is_running(void)
{
    if (s_watchdog_mutex == NULL) {
        return false;
    }

    xSemaphoreTake(s_watchdog_mutex, portMAX_DELAY);
    bool is_running = s_watchdog_running && (s_watchdog_timer != NULL) && esp_timer_is_active(s_watchdog_timer);
    xSemaphoreGive(s_watchdog_mutex);

    return is_running;
}

esp_err_t deep_sleep_watchdog_stop(void)
{
    if (s_watchdog_mutex == NULL || s_watchdog_timer == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    xSemaphoreTake(s_watchdog_mutex, portMAX_DELAY);

    s_watchdog_running = false;
    s_watchdog_deadline_us = 0;
    esp_err_t err = esp_timer_stop(s_watchdog_timer);

    xSemaphoreGive(s_watchdog_mutex);

    if (err == ESP_ERR_INVALID_STATE) { // таймер і так не був активним
        return ESP_OK;
    }

    if (err == ESP_OK) {
        ESP_LOGI(TAG_WATCHDOG, "Watchdog stopped");
    }

    return err;
}

void deep_sleep_task_watchdog(void *pvParameters)
{
    uint32_t timeout_ms = (uint32_t)(uintptr_t)pvParameters;

    // Раніше вотчдог був окремою таскою з vTaskDelay, тепер це esp_timer,
    // тому таска лише стартує його і самознищується
    deep_sleep_watchdog_start(timeout_ms);

    vTaskDelete(NULL);
}

void deep_sleep_for_time(uint32_t time_ms)
{
    esp_sleep_enable_timer_wakeup((uint64_t)time_ms * 1000);
    esp_deep_sleep_start();
}

void deep_sleep_request(deep_sleep_requester_t who_requested)
{
    static bool deep_sleep_requested[DEEP_SLEEP_REQUEST_MAX] = {false};

    if (who_requested >= DEEP_SLEEP_REQUEST_MAX) {
        ESP_LOGE(TAG, "Invalid deep sleep requester: %d", who_requested);
        return;
    }

    bool all_ready = true;

    deep_sleep_requested[who_requested] = true;

    for (int i = 0; i < DEEP_SLEEP_REQUEST_MAX; i++) {
        if (!deep_sleep_requested[i]) {
            all_ready = false;
            break;
        }
    }

    if (!all_ready) {
        ESP_LOGI(TAG, "Request from %d received, waiting for other sources...", who_requested);
        return;
    }

    ESP_LOGI(TAG, "All requests received, entering deep sleep...");

    esp_sleep_enable_timer_wakeup((uint64_t)DEEP_SLEEP_TIME_MS * 1000);
    esp_deep_sleep_start();
}