#include <string.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <esp_log.h>
#include <nvs_flash.h>

#include <esp_rmaker_console.h>
#include <esp_rmaker_core.h>
#include <esp_rmaker_standard_params.h>
#include <esp_rmaker_standard_devices.h>
#include <esp_rmaker_schedule.h>
#include <esp_rmaker_scenes.h>
#include <esp_rmaker_ota.h>
#include <esp_insights.h>

#include <app_network.h>
#include <app_insights.h>

#include "app_priv.h"

static const char *TAG = "app_main";

/* ===== DEFINE DEVICE POINTERS HERE ===== */
esp_rmaker_device_t *light_device = NULL;
esp_rmaker_device_t *temp_sensor_device = NULL;
esp_rmaker_device_t *alert_device = NULL;
esp_rmaker_device_t *buzzer_device = NULL;

/* External declarations for alarm states (defined in app_driver.c) */
extern bool temperature_alarm_active;
extern bool humidity_alarm_active;

/* Callback to handle param updates for the light */
static esp_err_t light_write_cb(const esp_rmaker_device_t *device, const esp_rmaker_param_t *param,
                                const esp_rmaker_param_val_t val, void *priv_data, esp_rmaker_write_ctx_t *ctx) {
    const char *device_name = esp_rmaker_device_get_name(device);
    const char *param_name = esp_rmaker_param_get_name(param);
    
    ESP_LOGI(TAG, "Received write for %s - %s", device_name, param_name);
    
    if (strcmp(param_name, ESP_RMAKER_DEF_POWER_NAME) == 0) {
        ESP_LOGI(TAG, "Light power: %s", val.val.b ? "ON" : "OFF");
        app_light_set_power(val.val.b);
        esp_rmaker_param_update(param, val);
    } else if (strcmp(param_name, ESP_RMAKER_DEF_BRIGHTNESS_NAME) == 0) {
        ESP_LOGI(TAG, "Light brightness: %d", val.val.i);
        app_light_set_brightness(val.val.i);
        esp_rmaker_param_update(param, val);
    }
    
    return ESP_OK;
}

/* Callback to handle param updates for the buzzer */
static esp_err_t buzzer_write_cb(const esp_rmaker_device_t *device, const esp_rmaker_param_t *param,
                                 const esp_rmaker_param_val_t val, void *priv_data, esp_rmaker_write_ctx_t *ctx) {
    const char *param_name = esp_rmaker_param_get_name(param);
    
    if (strcmp(param_name, ESP_RMAKER_DEF_POWER_NAME) == 0) {
        ESP_LOGI(TAG, "Buzzer power: %s", val.val.b ? "ON" : "OFF");
        buzzer_set_state(val.val.b);
        esp_rmaker_param_update(param, val);
    }
    
    return ESP_OK;
}

/* Callback to handle param updates for the alert device */
static esp_err_t alert_write_cb(const esp_rmaker_device_t *device, const esp_rmaker_param_t *param,
                                const esp_rmaker_param_val_t val, void *priv_data, esp_rmaker_write_ctx_t *ctx) {
    const char *param_name = esp_rmaker_param_get_name(param);
    
    if (strcmp(param_name, ESP_RMAKER_DEF_POWER_NAME) == 0) {
        ESP_LOGI(TAG, "Alert device power: %s", val.val.b ? "ON" : "OFF");
        if (val.val.b) {
            start_alarm();  // Manually trigger alarm
        } else {
            stop_all_alarms();  // Stop all alarms
        }
        esp_rmaker_param_update(param, val);
    }
    
    return ESP_OK;
}

/* Send environment alert by updating alert parameters */
void send_environment_alert(const char *message, float temp, float humidity) {
    ESP_LOGI("ENV_ALERT", "%s (Temp: %.1f°C, Hum: %.1f%%)", message, temp, humidity);
    
    // Update alert status parameter
    if (alert_device) {
        esp_rmaker_param_t *alert_status = esp_rmaker_device_get_param_by_name(alert_device, "Alert Status");
        if (alert_status) {
            char full_msg[150];
            snprintf(full_msg, sizeof(full_msg), "%s (T:%.1f°C, H:%.1f%%)", message, temp, humidity);
            esp_rmaker_param_update_and_report(alert_status, esp_rmaker_str(full_msg));
        }
        
        // Update alert level parameter (shows severity)
        esp_rmaker_param_t *alert_level = esp_rmaker_device_get_param_by_name(alert_device, "Alert Level");
        if (alert_level) {
            // Set alert level: 0=Normal, 1=Warning, 2=Alarm
            int level = 0; // Normal by default
            
            if (temperature_alarm_active || humidity_alarm_active) {
                level = 2; // Alarm
            } else if (strstr(message, "Warning") || strstr(message, "warning")) {
                level = 1; // Warning
            }
            
            esp_rmaker_param_update_and_report(alert_level, esp_rmaker_int(level));
        }
    }
    
    // Log to Insights
    ESP_LOGI("ENVIRONMENT_EVENT", "%s", message);
}

void app_main()
{
    /* Initialize Application specific hardware drivers and set initial state */
    esp_rmaker_console_init();
    app_driver_init();

    /* Initialize NVS */
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK( err );

    /* Initialize Wi-Fi */
    app_network_init();

    /* Initialize the ESP RainMaker Agent */
    esp_rmaker_config_t rainmaker_cfg = {
        .enable_time_sync = true,  // Enable time sync for better reliability
    };
    esp_rmaker_node_t *node = esp_rmaker_node_init(&rainmaker_cfg, "Environment Monitor", "Temp/Humidity System");
    if (!node) {
        ESP_LOGE(TAG, "Could not initialise node. Aborting!!!");
        vTaskDelay(5000/portTICK_PERIOD_MS);
        abort();
    }

    /* Create Light Device (for LED control) */
    light_device = esp_rmaker_lightbulb_device_create("System LEDs", NULL, DEFAULT_POWER);
    esp_rmaker_device_add_cb(light_device, light_write_cb, NULL);
    esp_rmaker_device_add_param(light_device, esp_rmaker_brightness_param_create(ESP_RMAKER_DEF_BRIGHTNESS_NAME, DEFAULT_BRIGHTNESS));
    esp_rmaker_device_add_param(light_device, esp_rmaker_hue_param_create(ESP_RMAKER_DEF_HUE_NAME, DEFAULT_HUE));
    esp_rmaker_device_add_param(light_device, esp_rmaker_saturation_param_create(ESP_RMAKER_DEF_SATURATION_NAME, DEFAULT_SATURATION));
    esp_rmaker_node_add_device(node, light_device);

    /* Create Temperature Sensor Device with Humidity */
    temp_sensor_device = esp_rmaker_temp_sensor_device_create("Environment Sensor", NULL, app_get_current_temperature());
    esp_rmaker_param_t *humidity_param = esp_rmaker_param_create("Humidity", "Humidity", 
                                                                esp_rmaker_float(app_get_current_humidity()),
                                                                PROP_FLAG_READ | PROP_FLAG_TIME_SERIES);
    if (humidity_param) {
        esp_rmaker_device_add_param(temp_sensor_device, humidity_param);
    }
    esp_rmaker_node_add_device(node, temp_sensor_device);

    /* Create Buzzer Control Device */
    buzzer_device = esp_rmaker_switch_device_create("Buzzer", NULL, false);
    esp_rmaker_device_add_cb(buzzer_device, buzzer_write_cb, NULL);
    esp_rmaker_node_add_device(node, buzzer_device);

    /* Create Alert/Notification Device */
    alert_device = esp_rmaker_switch_device_create("Alarm Control", NULL, false);
    esp_rmaker_device_add_cb(alert_device, alert_write_cb, NULL);
    
    /* Add alert status parameter (shows messages) */
    esp_rmaker_param_t *alert_status = esp_rmaker_param_create("Alert Status", "Alert Status", 
                                                              esp_rmaker_str("System Ready"),
                                                              PROP_FLAG_READ | PROP_FLAG_TIME_SERIES);
    if (alert_status) {
        esp_rmaker_device_add_param(alert_device, alert_status);
    }
    
    /* Add alert level parameter (shows severity 0-2) */
    esp_rmaker_param_t *alert_level = esp_rmaker_param_create("Alert Level", "Alert Level", 
                                                             esp_rmaker_int(0),
                                                             PROP_FLAG_READ | PROP_FLAG_TIME_SERIES);
    if (alert_level) {
        esp_rmaker_device_add_param(alert_device, alert_level);
    }
    
    /* Add threshold parameters (read-only, shows current thresholds) */
    esp_rmaker_param_t *temp_thresholds = esp_rmaker_param_create("Temp Thresholds", "Temp Thresholds",
                                                                 esp_rmaker_str("20.0°C - 35.0°C"),
                                                                 PROP_FLAG_READ);
    if (temp_thresholds) {
        esp_rmaker_device_add_param(alert_device, temp_thresholds);
    }
    
    esp_rmaker_param_t *hum_thresholds = esp_rmaker_param_create("Humidity Thresholds", "Humidity Thresholds",
                                                                esp_rmaker_str("30% - 90%"),
                                                                PROP_FLAG_READ);
    if (hum_thresholds) {
        esp_rmaker_device_add_param(alert_device, hum_thresholds);
    }
    
    esp_rmaker_node_add_device(node, alert_device);

    /* Enable OTA */
    esp_rmaker_ota_enable_default();

    /* Enable timezone service */
    esp_rmaker_timezone_service_enable();

    /* Enable scheduling */
    esp_rmaker_schedule_enable();

    /* Enable Scenes */
    esp_rmaker_scenes_enable();

    /* Enable system service */
    esp_rmaker_system_serv_config_t system_serv_config = {
        .flags = SYSTEM_SERV_FLAGS_ALL,
        .reboot_seconds = 2,
        .reset_seconds = 2,
        .reset_reboot_seconds = 2,
    };
    esp_rmaker_system_service_enable(&system_serv_config);

    /* Enable Insights */
    app_insights_enable();

    /* Start the ESP RainMaker Agent */
    esp_rmaker_start();

    /* Start the network */
    err = app_network_start(POP_TYPE_RANDOM);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Could not start network. Aborting!!!");
        vTaskDelay(5000/portTICK_PERIOD_MS);
        abort();
    }

    ESP_LOGI(TAG, "Environment Monitoring System started");
    ESP_LOGI(TAG, "Temperature alarm range: %.1f°C - %.1f°C", TEMP_ALARM_LOW, TEMP_ALARM_HIGH);
    ESP_LOGI(TAG, "Humidity alarm range: %.1f%% - %.1f%%", HUMIDITY_ALARM_LOW, HUMIDITY_ALARM_HIGH);
}