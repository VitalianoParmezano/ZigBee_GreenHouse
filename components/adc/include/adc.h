
#pragma once

#include <stdint.h>
#include "esp_err.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"

// ADC configuration
#define ADC_BATTERY_UNIT          ADC_UNIT_1
#define ADC_BATTERY_CHANNEL       ADC_CHANNEL_1
#define ADC_BATTERY_ATTEN         ADC_ATTEN_DB_12
#define ADC_BATTERY_BITWIDTH      ADC_BITWIDTH_DEFAULT

// Voltage divider coefficient
// 1 = no voltage divider
// Example: (R1 + R2) / R2
#define ADC_BATTERY_DIVIDER_GAIN  1.0f

esp_err_t adc_init(void);

esp_err_t adc_get_raw(int *raw_value);

esp_err_t adc_get_voltage_mv(uint16_t *voltage_mv);
