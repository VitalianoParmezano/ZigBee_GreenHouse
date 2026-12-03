#include <stdio.h>
#include "deep_sleep.h"
#include "esp_sleep.h"
#include "esp_log.h"
#include <stdint.h>

static const char *TAG = "DEEP_SLEEP";


void deep_sleep_immidiately(void)
{
    esp_deep_sleep_start();
}

void deep_sleep_after(uint32_t time_ms)
{
    esp_sleep_enable_timer_wakeup(time_ms * 1000);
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

    // За потреби тут же налаштовують джерела пробудження, наприклад таймер:
    // esp_sleep_enable_timer_wakeup(60ULL * 1000000ULL);

    esp_deep_sleep_start();
}