#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_check.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "ha/esp_zigbee_ha_standard.h"
#include "zcl_utility.h"
#include "main.h"
#include "adc.h"
#include "deep_sleep.h"
#include "light_sensor.h"
#include <math.h>
#include "zcl\esp_zigbee_zcl_power_config.h"
#include "esp_task_wdt.h"

#if !defined ZB_ED_ROLE
#error Define ZB_ED_ROLE in idf.py menuconfig to compile light (End Device) source code.
#endif

#define LIGHT_SENSOR_UPDATE_INTERVAL_MS   (10 * 1000)  // Опитування датчика кожні 5 секунд
#define KOEFISIENT                        4           // Коефіцієнт світлопропускання корпусу

static const char *TAG = "MAIN";
static bool s_is_connected = false;                   // Прапорець з'єднання з мережею Zigbee

void send_battery_measurement_report(uint16_t battery_voltage);
uint16_t static voltage_measurement_mv = 0; // Змінна для зберігання статусу завантаження

// Конвертація сирих люксів у формат ZCL MeasuredValue: 10000*log10(Lux)+1
static uint16_t lux_to_zigbee_value(uint16_t lux) {
    if (lux == 0) {
        return 0;
    }
    
    float lux_float = (float)lux / 1.2f;
    if (lux_float < 1.0f) {
        lux_float = 1.0f;
    }
    
    float zcl_value = 10000.0f * log10f(lux_float) + 1.0f;
    if (zcl_value > 65534.0f) {
        return 0xFFFE;
    }
    
    return (uint16_t)zcl_value;
}

static void send_sensor_report(uint16_t status_value) {
    // Не надсилаємо репорт, якщо мережа ще недоступна
    if (!s_is_connected) {
        return;
    }

    esp_zb_lock_acquire(portMAX_DELAY);

    // Записуємо локально в ZCL атрибут
    esp_err_t err = esp_zb_zcl_set_attribute_val(
        HA_ESP_LIGHT_ENDPOINT, 
        ESP_ZB_ZCL_CLUSTER_ID_ILLUMINANCE_MEASUREMENT,
        ESP_ZB_ZCL_CLUSTER_SERVER_ROLE, 
        ESP_ZB_ZCL_ATTR_ILLUMINANCE_MEASUREMENT_MEASURED_VALUE_ID, 
        &status_value, 
        false
    );

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Помилка запису в локальний атрибут: %s", esp_err_to_name(err));
        esp_zb_lock_release();
        return;
    }

    // Формуємо радіопакет до координатора
    esp_zb_zcl_report_attr_cmd_t report_cmd = {
        .zcl_basic_cmd = {
            .dst_addr_u.addr_short = 0x0000,
            .dst_endpoint = 1,
            .src_endpoint = HA_ESP_LIGHT_ENDPOINT,
        },
        .address_mode = ESP_ZB_APS_ADDR_MODE_16_ENDP_PRESENT,
        .clusterID = ESP_ZB_ZCL_CLUSTER_ID_ILLUMINANCE_MEASUREMENT,
        .attributeID = ESP_ZB_ZCL_ATTR_ILLUMINANCE_MEASUREMENT_MEASURED_VALUE_ID,
        .direction = ESP_ZB_ZCL_CMD_DIRECTION_TO_CLI,
        .dis_default_resp = 0,
        .manuf_specific = 0,
        .manuf_code = ESP_ZB_ZCL_ATTR_NON_MANUFACTURER_SPECIFIC
    };
    
    err = esp_zb_zcl_report_attr_cmd_req(&report_cmd);
    esp_zb_lock_release();

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Помилка відправки радіопакета Light`s Sensor: %s", esp_err_to_name(err));
    }
}

void send_battery_report(uint8_t battery_voltage){
        if (!s_is_connected) {
        return;
    }
    esp_zb_lock_acquire(portMAX_DELAY);

    // Записуємо локально в ZCL атрибут
    esp_err_t err = esp_zb_zcl_set_attribute_val(
        HA_ESP_LIGHT_ENDPOINT, 
        ESP_ZB_ZCL_CLUSTER_ID_POWER_CONFIG,
        ESP_ZB_ZCL_CLUSTER_SERVER_ROLE, 
        ESP_ZB_ZCL_ATTR_POWER_CONFIG_BATTERY_VOLTAGE_ID, 
        &battery_voltage, 
        false
    );

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Помилка запису в локальний атрибут: %s", esp_err_to_name(err));
        esp_zb_lock_release();
        return;
    }

    // Формуємо радіопакет до координатора
    esp_zb_zcl_report_attr_cmd_t report_cmd = {
        .zcl_basic_cmd = {
            .dst_addr_u.addr_short = 0x0000,
            .dst_endpoint = 1,
            .src_endpoint = HA_ESP_LIGHT_ENDPOINT,
        },
        .address_mode = ESP_ZB_APS_ADDR_MODE_16_ENDP_PRESENT,
        .clusterID = ESP_ZB_ZCL_CLUSTER_ID_POWER_CONFIG,
        .attributeID = ESP_ZB_ZCL_ATTR_POWER_CONFIG_BATTERY_VOLTAGE_ID,
        .direction = ESP_ZB_ZCL_CMD_DIRECTION_TO_CLI,
        .dis_default_resp = 0,
        .manuf_specific = 0,
        .manuf_code = ESP_ZB_ZCL_ATTR_NON_MANUFACTURER_SPECIFIC
    };
    
    err = esp_zb_zcl_report_attr_cmd_req(&report_cmd);
    esp_zb_lock_release();

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Помилка відправки радіопакета Battery`s Sensor: %s", esp_err_to_name(err));
    }

}


void send_battery_measurement_report(uint16_t battery_voltage){
        if (!s_is_connected) {
        return;
    }
    esp_zb_lock_acquire(portMAX_DELAY);

    // Записуємо локально в ZCL атрибут
    esp_err_t err = esp_zb_zcl_set_attribute_val(
        HA_ESP_LIGHT_ENDPOINT, 
        0xff01,
        ESP_ZB_ZCL_CLUSTER_SERVER_ROLE, 
        0, 
        &battery_voltage, 
        false
    );

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Помилка запису в локальний атрибут: %s", esp_err_to_name(err));
        esp_zb_lock_release();
        return;
    }

    // Формуємо радіопакет до координатора
    esp_zb_zcl_report_attr_cmd_t report_cmd = {
        .zcl_basic_cmd = {
            .dst_addr_u.addr_short = 0x0000,
            .dst_endpoint = 1,
            .src_endpoint = HA_ESP_LIGHT_ENDPOINT,
        },
        .address_mode = ESP_ZB_APS_ADDR_MODE_16_ENDP_PRESENT,
        .clusterID = 0xff01,
        .attributeID = 0,
        .direction = ESP_ZB_ZCL_CMD_DIRECTION_TO_CLI,
        .dis_default_resp = 0,
        .manuf_specific = 0,
        .manuf_code = ESP_ZB_ZCL_ATTR_NON_MANUFACTURER_SPECIFIC
    };
    
    err = esp_zb_zcl_report_attr_cmd_req(&report_cmd);
    esp_zb_lock_release();

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Помилка відправки радіопакета Battery`s Sensor: %s", esp_err_to_name(err));
    }

}


static void bdb_start_top_level_commissioning_cb(uint8_t mode_mask) {
    ESP_RETURN_ON_FALSE(esp_zb_bdb_start_top_level_commissioning(mode_mask) == ESP_OK, , TAG, "Failed to start Zigbee commissioning");
}

void esp_zb_app_signal_handler(esp_zb_app_signal_t *signal_struct) {
    uint32_t *p_sg_p       = signal_struct->p_app_signal;
    esp_err_t err_status   = signal_struct->esp_err_status;
    esp_zb_app_signal_type_t sig_type = *p_sg_p;

    switch (sig_type) {
    case ESP_ZB_ZDO_SIGNAL_SKIP_STARTUP:
        ESP_LOGI(TAG, "Initialize Zigbee stack");
        esp_zb_bdb_start_top_level_commissioning(ESP_ZB_BDB_MODE_INITIALIZATION);
        break;

    case ESP_ZB_BDB_SIGNAL_DEVICE_FIRST_START:
    case ESP_ZB_BDB_SIGNAL_DEVICE_REBOOT:
        if (err_status == ESP_OK) {
            ESP_LOGI(TAG, "Device started up in %s factory-reset mode", esp_zb_bdb_is_factory_new() ? "" : "non");
            if (esp_zb_bdb_is_factory_new()) {
                ESP_LOGI(TAG, "Start network steering");
                esp_zb_bdb_start_top_level_commissioning(ESP_ZB_BDB_MODE_NETWORK_STEERING);
            } else {
                ESP_LOGI(TAG, "Device successfully rejoined network");
                s_is_connected = true;
                xTaskCreate(init_system_send_and_sleep, "init_system_send_and_sleep", 2048, NULL, 5, NULL);

            }
        } else {
            /* Відновлення зв'язку зі старим координатором не вдалося — починаємо пошук нової мережі */
            ESP_LOGW(TAG, "Failed to rejoin network (status: %s). Starting network steering...", esp_err_to_name(err_status));
            s_is_connected = false;
            esp_zb_bdb_start_top_level_commissioning(ESP_ZB_BDB_MODE_NETWORK_STEERING);
        }
        break;

    case ESP_ZB_BDB_SIGNAL_STEERING:
        if (err_status == ESP_OK) {
            esp_zb_ieee_addr_t extended_pan_id;
            esp_zb_get_extended_pan_id(extended_pan_id);
            ESP_LOGI(TAG, "Joined network successfully (Extended PAN ID: %02x:%02x:%02x:%02x:%02x:%02x:%02x:%02x, PAN ID: 0x%04hx, Channel:%d, Short Address: 0x%04hx)",
                     extended_pan_id[7], extended_pan_id[6], extended_pan_id[5], extended_pan_id[4],
                     extended_pan_id[3], extended_pan_id[2], extended_pan_id[1], extended_pan_id[0],
                     esp_zb_get_pan_id(), esp_zb_get_current_channel(), esp_zb_get_short_address());
            s_is_connected = true;
        } else {
            ESP_LOGW(TAG, "Network steering was not successful (status: %s), retrying ...", esp_err_to_name(err_status));
            s_is_connected = false;
            // Додаємо час вотчдогу, щоб пристрій не заснув посеред пошуку мережі
            deep_sleep_watchdog_add_time(5000);
            esp_zb_scheduler_alarm((esp_zb_callback_t)bdb_start_top_level_commissioning_cb, ESP_ZB_BDB_MODE_NETWORK_STEERING, 5000);
        }
        break;

    case ESP_ZB_ZDO_DEVICE_UNAVAILABLE: {
        esp_zb_zdo_device_unavailable_params_t *p =
            (esp_zb_zdo_device_unavailable_params_t *)
            esp_zb_app_signal_get_params(signal_struct->p_app_signal);

        ESP_LOGW(TAG, "Device unavailable, IEEE: %02x:%02x:%02x:%02x:%02x:%02x:%02x:%02x",
                p->long_addr[7], p->long_addr[6], p->long_addr[5], p->long_addr[4],
                p->long_addr[3], p->long_addr[2], p->long_addr[1], p->long_addr[0]);
        break;
    }

    default:
        ESP_LOGI(TAG, "ZDO signal: %s (0x%x), status: %s", esp_zb_zdo_signal_to_string(sig_type), sig_type,
                 esp_err_to_name(err_status));
        break;
    }
}

static esp_err_t zb_attribute_handler(const esp_zb_zcl_set_attr_value_message_t *message) {
    return ESP_OK;
}

// Сістєма ніпєль, ловить колбек чи прийшли дані куди там йому треба, якщо так тоді спать
static esp_err_t zb_action_handler(esp_zb_core_action_callback_id_t callback_id, const void *message) {

    switch (callback_id) {
        case ESP_ZB_CORE_CMD_DEFAULT_RESP_CB_ID:
            esp_zb_zcl_cmd_default_resp_message_t *default_resp_msg = (esp_zb_zcl_cmd_default_resp_message_t *)message;

            if (default_resp_msg == NULL) {
                ESP_LOGE(TAG, "Received NULL pointer for default response message");
                return ESP_ERR_INVALID_ARG;
            }
            uint16_t cluster_id = default_resp_msg->info.cluster; // Оновлюємо статус у структурі info
            
            switch (cluster_id) {
                case ESP_ZB_ZCL_CLUSTER_ID_ILLUMINANCE_MEASUREMENT:
                    ESP_LOGI(TAG, "Default Response for Illuminance Measurement Cluster");
                    deep_sleep_request(DEEP_SLEEP_REQUEST_BY_LIGHT_SENSOR); // Засинаємо на 5 хвилин
                    break;
                case ESP_ZB_ZCL_CLUSTER_ID_POWER_CONFIG:
                    ESP_LOGI(TAG, "Default Response for Power Configuration Cluster");
                    deep_sleep_request(DEEP_SLEEP_REQUEST_BY_BATTERY); // Засинаємо на 5 хвилин
                    break;
                case 0xFF01: // Кастомний кластер для вимірювання мілівольт
                    ESP_LOGI(TAG, "Default Response for Custom Voltage Measurement Cluster");
                    deep_sleep_request(DEEP_SLEEP_REQUEST_BY_BATTERY_MEASUREMENT); // Засинаємо на 5 хвилин
                    break;
                default:
                    ESP_LOGI(TAG, "Default Response for Unknown Cluster (0x%04x)", cluster_id);
                    break;
            }
            break;
        default:
            break;
    }

    return ESP_OK;
}

static void esp_zb_task(void *pvParameters) {
    esp_zb_cfg_t zb_nwk_cfg = ESP_ZB_ZED_CONFIG();
    esp_zb_init(&zb_nwk_cfg);

    uint8_t model_id[] = {
        30,
        'G', 'r', 'e', 'e', 'n', 'H', 'o', 'u', 's', 'e', '_',
        'L', 'i', 'g', 'h', 't', 'S', 'e', 'n', 's', 'o', 'r', '_',
        'B', 'a', 't', 't', 'e', 'r', 'y'
    };
    uint8_t manufacturer_name[] = {3, 'E', 'S', 'V'};
    uint8_t hw_version = 1;

    //Cluster list creation
    esp_zb_cluster_list_t *cluster_list = esp_zb_zcl_cluster_list_create();
    
    //Basic cluster configuration
    esp_zb_basic_cluster_cfg_t basic_cfg = {
        .zcl_version = 0x03,
        .power_source = ESP_ZB_ZCL_BASIC_POWER_SOURCE_BATTERY,
    };
        esp_zb_attribute_list_t *basic_attr_list = esp_zb_basic_cluster_create(&basic_cfg);

    //  Додаю кастомні атрибути до списку бащового кластеру
    esp_zb_basic_cluster_add_attr(basic_attr_list, ESP_ZB_ZCL_ATTR_BASIC_MODEL_IDENTIFIER_ID, model_id);
    esp_zb_basic_cluster_add_attr(basic_attr_list, ESP_ZB_ZCL_ATTR_BASIC_MANUFACTURER_NAME_ID, manufacturer_name);
    esp_zb_basic_cluster_add_attr(basic_attr_list, ESP_ZB_ZCL_ATTR_BASIC_HW_VERSION_ID, &hw_version);


    // Кластер identify, цікава штука, час іденитифікації, скільки часу пристрій буде блимати світлодіодом (або іншийспосіб ідентифікації), щоб його можна було знайти в мережі

    esp_zb_identify_cluster_cfg_t identify_cfg = {
        .identify_time = 10,
    };
    esp_zb_attribute_list_t *identify_attr_list = esp_zb_identify_cluster_create(&identify_cfg);

    // Кластер вимірювання освітленості

    esp_zb_illuminance_meas_cluster_cfg_t illuminance_cfg = {
        .measured_value = 0,
        .min_value = ESP_ZB_ZCL_ATTR_ILLUMINANCE_MEASUREMENT_MIN_MEASURED_VALUE_MIN_VALUE,
        .max_value = ESP_ZB_ZCL_ATTR_ILLUMINANCE_MEASUREMENT_MAX_MEASURED_VALUE_MAX_VALUE,
    };
    esp_zb_attribute_list_t *illuminance_attr_list = esp_zb_illuminance_meas_cluster_create(&illuminance_cfg);
    esp_zb_cluster_list_add_illuminance_meas_cluster(cluster_list, illuminance_attr_list, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);

    // Кластер батарейки

    esp_zb_power_config_cluster_cfg_t power_config_cfg = {
        .main_voltage = 0,
        .main_freq = 0,
        .main_alarm_mask = 0,
        .main_voltage_min = 0,
        .main_voltage_max = 0,
        .main_voltage_dwell = 0,
    };
    esp_zb_attribute_list_t *power_config_cluster =
    esp_zb_power_config_cluster_create(&power_config_cfg);
    static uint16_t battery_voltage = 0xFFFF;

    esp_err_t err;

    err = esp_zb_cluster_add_attr(    // BatteryVoltage
        power_config_cluster,
        ESP_ZB_ZCL_CLUSTER_ID_POWER_CONFIG,
        ESP_ZB_ZCL_ATTR_POWER_CONFIG_BATTERY_VOLTAGE_ID,
        ESP_ZB_ZCL_ATTR_TYPE_U8,
        ESP_ZB_ZCL_ATTR_ACCESS_READ_ONLY | ESP_ZB_ZCL_ATTR_ACCESS_REPORTING,
        &battery_voltage
    );
    ESP_ERROR_CHECK(err);

    // Кастомний кластер щоб міряти мілівольти
    // ІД кластера ff01, атрибут 0
    esp_zb_attribute_list_t *cluster_custom_for_voltage_measurement = esp_zb_zcl_attr_list_create(0xFF01); 
        esp_zb_custom_cluster_add_custom_attr(
        cluster_custom_for_voltage_measurement, 
        0x0000, // attribute ID
        ESP_ZB_ZCL_ATTR_TYPE_U16, 
        ESP_ZB_ZCL_ATTR_ACCESS_READ_WRITE | ESP_ZB_ZCL_ATTR_ACCESS_REPORTING, 
        &voltage_measurement_mv
    );

    // Додавання кластерів до списку кластерів
    esp_zb_cluster_list_add_basic_cluster(cluster_list, basic_attr_list, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);
    esp_zb_cluster_list_add_identify_cluster(cluster_list, identify_attr_list, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);
    esp_zb_cluster_list_add_power_config_cluster(cluster_list, power_config_cluster, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);
    esp_zb_cluster_list_add_custom_cluster(cluster_list, cluster_custom_for_voltage_measurement, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);
    // Створення ендпоінта і туда всьо запихаю
        esp_zb_endpoint_config_t endpoint_config = { 
            .endpoint = HA_ESP_LIGHT_ENDPOINT, // Зсув для каналів
            .app_profile_id = ESP_ZB_AF_HA_PROFILE_ID, 
            .app_device_id = ESP_ZB_HA_LIGHT_SENSOR_DEVICE_ID, 
            .app_device_version = 1
        };

    esp_zb_ep_list_t *endpoint_list = esp_zb_ep_list_create();
    esp_zb_ep_list_add_ep(endpoint_list, cluster_list, endpoint_config);
    // Реєстрація ендпоінта в стеку Zigbee
    esp_zb_device_register(endpoint_list); 
    
    esp_zb_core_action_handler_register(zb_action_handler);
    esp_zb_set_primary_network_channel_set(ESP_ZB_PRIMARY_CHANNEL_MASK);
    ESP_ERROR_CHECK(esp_zb_start(false));
    esp_zb_stack_main_loop();
}

static void light_sensor_update_task(void *pvParameters) {
    for (;;) {
        uint16_t lux = light_sensor_get_value();
        lux = lux * KOEFISIENT;
        uint16_t zigbee_value = lux_to_zigbee_value(lux);

        ESP_LOGI(TAG, "Lux value: %d, Zigbee MeasuredValue: %d", lux, zigbee_value);

        send_sensor_report(zigbee_value);

        vTaskDelay(pdMS_TO_TICKS(LIGHT_SENSOR_UPDATE_INTERVAL_MS));
    }
}

static void battery_update_task(void *pvParameters) {
    for (;;) {
        uint16_t battery_voltage = 0;
        adc_get_voltage_mv(&battery_voltage); // Функція для читання напруги батареї
        ESP_LOGI(TAG, "Battery voltage: %d mV", battery_voltage);
        uint8_t battery_voltage_zcl = battery_voltage / 100;
        send_battery_report(battery_voltage_zcl);

        vTaskDelay(pdMS_TO_TICKS(5000)); // Перевірка стану батареї кожну хвилину
    }
}

// Функція отримує дані датчиків, викликає sleep request на кожному етапі. Коли все готово то засинає на x хвилин
static void init_system_send_and_sleep(void *pvParameters) {
        // Додаємо час вотчдогу: відправка трьох репортів і читання датчиків може
        // тривати довше за базовий таймаут 10 с, а заснути посеред цього не можна
        deep_sleep_watchdog_add_time(5000);

        uint16_t battery_voltage = 0;
        adc_get_voltage_mv(&battery_voltage); // Функція для читання напруги батареї
        ESP_LOGI(TAG, "Battery voltage: %d mV", battery_voltage);
        uint8_t battery_voltage_zcl = battery_voltage / 100;

        send_battery_report(battery_voltage_zcl);
        send_battery_measurement_report(battery_voltage); // Відправляємо кастомний кластер з мілівольтами

        uint16_t lux = light_sensor_get_value();
        lux = lux * KOEFISIENT;
        uint16_t zigbee_value = lux_to_zigbee_value(lux);
        ESP_LOGI(TAG, "Lux value: %d, Zigbee MeasuredValue: %d", lux, zigbee_value);
        send_sensor_report(zigbee_value);

        vTaskDelete(NULL);
}

void app_main(void) {
    // Стартую вотчдог таймер на засинання (esp_timer, окрема таска більше не потрібна)
    ESP_ERROR_CHECK(deep_sleep_watchdog_start(DEEP_SLEEP_WATCHDOG_TIME_MS));
    
    printf("Test, code will be get here?\n");
    light_sensor_init();
    light_sensor_power_on();
    adc_init(); // Ініціалізація ADC для вимірювання напруги батареї

    esp_zb_platform_config_t config = {
        .radio_config = ESP_ZB_DEFAULT_RADIO_CONFIG(),
        .host_config = ESP_ZB_DEFAULT_HOST_CONFIG(),
    };
    
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(esp_zb_platform_config(&config));
    
    xTaskCreate(esp_zb_task, "Zigbee_main", 4096, NULL, 2, NULL);
    //xTaskCreate(light_sensor_update_task, "light_upd", 4096, NULL, 4, NULL);
    //xTaskCreate(battery_update_task, "battery_upd", 4096, NULL, 4, NULL);
    // READ DATA FROM BATTERY AND SEND IT
}