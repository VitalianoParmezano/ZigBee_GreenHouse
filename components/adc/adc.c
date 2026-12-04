
#include "adc.h"

#include "esp_check.h"
#include "esp_log.h"

static const char *TAG = "BATTERY_ADC";

// Private ADC handles
static adc_oneshot_unit_handle_t s_adc_handle = NULL;
static adc_cali_handle_t s_adc_cali_handle = NULL;


esp_err_t adc_init(void)
{
    esp_err_t ret;

    // 1. Initialize ADC unit
    adc_oneshot_unit_init_cfg_t init_config = {
        .unit_id = ADC_BATTERY_UNIT,
        .ulp_mode = ADC_ULP_MODE_DISABLE,
    };

    ret = adc_oneshot_new_unit(&init_config, &s_adc_handle);
    ESP_RETURN_ON_ERROR(ret, TAG, "ADC unit initialization failed");


    // 2. Configure ADC channel
    adc_oneshot_chan_cfg_t chan_config = {
        .atten = ADC_BATTERY_ATTEN,
        .bitwidth = ADC_BATTERY_BITWIDTH,
    };

    ret = adc_oneshot_config_channel(
        s_adc_handle,
        ADC_BATTERY_CHANNEL,
        &chan_config
    );

    ESP_RETURN_ON_ERROR(ret, TAG, "ADC channel configuration failed");


    // 3. Initialize ADC calibration
    adc_cali_curve_fitting_config_t cali_config = {
        .unit_id = ADC_BATTERY_UNIT,
        .chan = ADC_BATTERY_CHANNEL,
        .atten = ADC_BATTERY_ATTEN,
        .bitwidth = ADC_BATTERY_BITWIDTH,
    };

    ret = adc_cali_create_scheme_curve_fitting(
        &cali_config,
        &s_adc_cali_handle
    );

    ESP_RETURN_ON_ERROR(ret, TAG, "ADC calibration initialization failed");

    ESP_LOGI(TAG, "ADC initialized successfully");

    return ESP_OK;
}


// Read raw ADC value
esp_err_t adc_get_raw(int *raw_value)
{
    if (s_adc_handle == NULL || raw_value == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    return adc_oneshot_read(
        s_adc_handle,
        ADC_BATTERY_CHANNEL,
        raw_value
    );
}


// Read calibrated voltage in mV
esp_err_t adc_get_voltage_mv(uint16_t *voltage_mv)
{
    if (s_adc_handle == NULL ||
        s_adc_cali_handle == NULL ||
        voltage_mv == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    int raw_value;
    int calibrated_voltage;

    esp_err_t ret = adc_oneshot_read(
        s_adc_handle,
        ADC_BATTERY_CHANNEL,
        &raw_value
    );

    if (ret != ESP_OK) {
        return ret;
    }

    ret = adc_cali_raw_to_voltage(
        s_adc_cali_handle,
        raw_value,
        &calibrated_voltage
    );

    if (ret != ESP_OK) {
        return ret;
    }

    // Restore voltage before the voltage divider
    *voltage_mv = (uint16_t)(
        calibrated_voltage * ADC_BATTERY_DIVIDER_GAIN
    );

    return ESP_OK;
}
