#include <freertos/FreeRTOS.h>
#include <freertos/timers.h>
#include <freertos/task.h>
#include <sdkconfig.h>
#include <esp_log.h>
#include <esp_rmaker_core.h>
#include <esp_rmaker_standard_types.h>
#include <esp_rmaker_standard_params.h>
#include <esp_insights.h>
#include <esp_system.h>
#include <driver/gpio.h>
#include <string.h>

// Add your libraries
#include "ssd1306.h"
#include "dht22.h"

#include <app_reset.h>
#include "app_priv.h"

static const char *TAG = "app_driver";

/* ===== OLED Display Variables ===== */
static SSD1306_t oled_dev;
static bool oled_initialized = false;

/* ===== Global Variables ===== */
// Sensor variables
static float g_temperature = DEFAULT_TEMPERATURE;
static float g_humidity = DEFAULT_HUMIDITY;
static TimerHandle_t sensor_timer;

// Alarm control variables (DEFINED HERE)
bool temperature_alarm_active = false;
bool humidity_alarm_active = false;
bool manual_override_active = false;  // Manual override via RainMaker

// Buzzer and LED states for RainMaker control
bool buzzer_manual_state = false;    // Manual control state
bool led_manual_state = false;       // Manual control state

// RainMaker device pointers (EXTERN - defined in app_main.c)
extern esp_rmaker_device_t *light_device;
extern esp_rmaker_device_t *temp_sensor_device;
extern esp_rmaker_device_t *alert_device;
extern esp_rmaker_device_t *buzzer_device;

/* ===== OLED Display Functions ===== */
void oled_init(void) {
    // Initialize OLED
    i2c_master_init(&oled_dev, OLED_SDA_GPIO, OLED_SCL_GPIO, OLED_RST_GPIO);
    ssd1306_init(&oled_dev, 128, 64);
    ssd1306_clear_screen(&oled_dev, false);
    ssd1306_contrast(&oled_dev, 0xFF);
    oled_initialized = true;
    ESP_LOGI(TAG, "OLED initialized");
}

void oled_display_temp_humidity(float temp, float humidity) {
    if (!oled_initialized) return;
    
    char temp_str[20];
    char hum_str[20];
    char status_str[20];
    
    snprintf(temp_str, sizeof(temp_str), "Temp: %.1f C", temp);
    snprintf(hum_str, sizeof(hum_str), "Hum:  %.1f %%", humidity);
    
    ssd1306_clear_screen(&oled_dev, false);
    
    // Page 0: Title
    ssd1306_display_text(&oled_dev, 0, "Environment", 11, false);
    
    // Page 1: Temperature
    ssd1306_display_text(&oled_dev, 1, temp_str, strlen(temp_str), false);
    
    // Page 2: Humidity
    ssd1306_display_text(&oled_dev, 2, hum_str, strlen(hum_str), false);
    
    // Page 3: Status
    if (temperature_alarm_active || humidity_alarm_active) {
        strcpy(status_str, "! ALARM !");
    } else {
        strcpy(status_str, "Normal");
    }
    ssd1306_display_text(&oled_dev, 3, status_str, strlen(status_str), false);
}

void oled_display_message(const char *message) {
    if (!oled_initialized) return;
    
    ssd1306_clear_screen(&oled_dev, false);
    // Display on page 2 (middle of screen)
    ssd1306_display_text(&oled_dev, 2, (char *)message, strlen(message), false);
}

void oled_clear(void) {
    if (!oled_initialized) return;
    ssd1306_clear_screen(&oled_dev, false);
}

/* ===== Buzzer Functions ===== */
void buzzer_init(void) {
    gpio_reset_pin(BUZZER_GPIO);
    gpio_set_direction(BUZZER_GPIO, GPIO_MODE_OUTPUT);
    gpio_set_level(BUZZER_GPIO, 0);
    ESP_LOGI(TAG, "Buzzer initialized on GPIO %d", BUZZER_GPIO);
}

void buzzer_beep(int duration_ms) {
    gpio_set_level(BUZZER_GPIO, 1);
    vTaskDelay(duration_ms / portTICK_PERIOD_MS);
    gpio_set_level(BUZZER_GPIO, 0);
}

void buzzer_alarm_pattern(void) {
    for (int i = 0; i < 3; i++) {
        gpio_set_level(BUZZER_GPIO, 1);
        vTaskDelay(200 / portTICK_PERIOD_MS);
        gpio_set_level(BUZZER_GPIO, 0);
        vTaskDelay(200 / portTICK_PERIOD_MS);
    }
}

void buzzer_stop(void) {
    gpio_set_level(BUZZER_GPIO, 0);
}

// Set buzzer state (for RainMaker control)
void buzzer_set_state(bool state) {
    buzzer_manual_state = state;
    if (state) {
        gpio_set_level(BUZZER_GPIO, 1);
        ESP_LOGI(TAG, "Buzzer turned ON manually");
    } else {
        gpio_set_level(BUZZER_GPIO, 0);
        ESP_LOGI(TAG, "Buzzer turned OFF manually");
    }
}

bool buzzer_get_state(void) {
    return buzzer_manual_state;
}

/* ===== LED Functions ===== */
void leds_init(void) {
    gpio_reset_pin(RED_LED_GPIO);
    gpio_reset_pin(GREEN_LED_GPIO);
    
    gpio_set_direction(RED_LED_GPIO, GPIO_MODE_OUTPUT);
    gpio_set_direction(GREEN_LED_GPIO, GPIO_MODE_OUTPUT);
    
    gpio_set_level(RED_LED_GPIO, 0);
    gpio_set_level(GREEN_LED_GPIO, 0);
    
    ESP_LOGI(TAG, "LEDs initialized - Red: GPIO %d, Green: GPIO %d", 
             RED_LED_GPIO, GREEN_LED_GPIO);
}

void set_red_led(bool state) {
    gpio_set_level(RED_LED_GPIO, state ? 1 : 0);
}

void set_green_led(bool state) {
    gpio_set_level(GREEN_LED_GPIO, state ? 1 : 0);
}

// Set LED state (for RainMaker control)
void led_set_state(bool state) {
    led_manual_state = state;
    if (state) {
        set_green_led(true);
        set_red_led(false);
        ESP_LOGI(TAG, "LEDs turned ON manually");
    } else {
        set_green_led(false);
        set_red_led(false);
        ESP_LOGI(TAG, "LEDs turned OFF manually");
    }
}

bool led_get_state(void) {
    return led_manual_state;
}

/* ===== Temperature/Humidity Alarm Functions ===== */
static void alarm_task(void *pvParameters) {
    while (1) {
        if ((temperature_alarm_active || humidity_alarm_active) && !manual_override_active) {
            // Blink red LED and sound buzzer for alarm
            set_red_led(!gpio_get_level(RED_LED_GPIO)); // Toggle red LED
            set_green_led(false); // Turn off green LED
            
            // Sound alarm pattern
            buzzer_alarm_pattern();
        } else if (!manual_override_active) {
            // Normal state - green LED on, red off
            set_green_led(true);
            set_red_led(false);
        }
        
        vTaskDelay(2000 / portTICK_PERIOD_MS); // Check every 2 seconds
    }
}

void check_temperature_humidity_alarms(float temp, float humidity) {
    // Check if manual override is active
    if (manual_override_active) {
        // Manual control via RainMaker - don't trigger automatic alarms
        return;
    }
    
    bool temp_alarm = false;
    bool hum_alarm = false;
    
    // Check temperature thresholds
    if (temp < TEMP_ALARM_LOW) {
        temp_alarm = true;
        ESP_LOGW(TAG, "Temperature ALARM: %.1f°C < %.1f°C (LOW)", temp, TEMP_ALARM_LOW);
    } else if (temp > TEMP_ALARM_HIGH) {
        temp_alarm = true;
        ESP_LOGW(TAG, "Temperature ALARM: %.1f°C > %.1f°C (HIGH)", temp, TEMP_ALARM_HIGH);
    }
    
    // Check humidity thresholds
    if (humidity < HUMIDITY_ALARM_LOW) {
        hum_alarm = true;
        ESP_LOGW(TAG, "Humidity ALARM: %.1f%% < %.1f%% (LOW)", humidity, HUMIDITY_ALARM_LOW);
    } else if (humidity > HUMIDITY_ALARM_HIGH) {
        hum_alarm = true;
        ESP_LOGW(TAG, "Humidity ALARM: %.1f%% > %.1f%% (HIGH)", humidity, HUMIDITY_ALARM_HIGH);
    }
    
    // Update alarm states
    if (temp_alarm != temperature_alarm_active || hum_alarm != humidity_alarm_active) {
        temperature_alarm_active = temp_alarm;
        humidity_alarm_active = hum_alarm;
        
        if (temp_alarm || hum_alarm) {
            // Start alarm
            char alert_msg[100];
            if (temp_alarm && hum_alarm) {
                snprintf(alert_msg, sizeof(alert_msg), 
                         "Temperature (%.1f°C) and Humidity (%.1f%%) out of range!", 
                         temp, humidity);
            } else if (temp_alarm) {
                snprintf(alert_msg, sizeof(alert_msg), 
                         "Temperature (%.1f°C) out of range!", temp);
            } else {
                snprintf(alert_msg, sizeof(alert_msg), 
                         "Humidity (%.1f%%) out of range!", humidity);
            }
            send_environment_alert(alert_msg, temp, humidity);
        } else {
            // All alarms cleared
            ESP_LOGI(TAG, "All alarms cleared. Temperature: %.1f°C, Humidity: %.1f%%", 
                     temp, humidity);
            send_environment_alert("Environment back to normal", temp, humidity);
        }
    }
}

void start_alarm(void) {
    if (!manual_override_active) {
        temperature_alarm_active = true;
        ESP_LOGW(TAG, "Manual alarm triggered");
    }
}

void stop_all_alarms(void) {
    temperature_alarm_active = false;
    humidity_alarm_active = false;
    buzzer_stop();
    set_red_led(false);
    set_green_led(true);
    ESP_LOGI(TAG, "All alarms stopped");
}

/* ===== Sensor Functions ===== */
static void sensor_update(TimerHandle_t handle) {
    float temp, hum;
    esp_err_t ret = dht22_read(DHT22_GPIO, &temp, &hum);
    
    if (ret == ESP_OK) {
        g_temperature = temp;
        g_humidity = hum;
        
        // Update OLED display
        if (oled_initialized) {
            oled_display_temp_humidity(temp, hum);
        }
        
        // Check for temperature/humidity alarms
        check_temperature_humidity_alarms(temp, hum);
        
        // Report to RainMaker if devices are initialized
        if (temp_sensor_device) {
            esp_rmaker_param_update_and_report(
                esp_rmaker_device_get_param_by_type(temp_sensor_device, ESP_RMAKER_PARAM_TEMPERATURE),
                esp_rmaker_float(temp));
            
            esp_rmaker_param_t *humidity_param = esp_rmaker_device_get_param_by_name(temp_sensor_device, "Humidity");
            if (humidity_param) {
                esp_rmaker_param_update_and_report(humidity_param, esp_rmaker_float(hum));
            }
        }
        
        ESP_LOGI(TAG, "Temperature: %.1f°C, Humidity: %.1f%%", temp, hum);
    } else {
        ESP_LOGE(TAG, "Failed to read DHT22: %s", esp_err_to_name(ret));
    }
}

/* ===== Main Driver Functions ===== */
esp_err_t app_light_set_power(bool power) {
    // Set manual override flag
    manual_override_active = power;
    
    if (power) {
        // Manual ON - use manual control states
        if (led_manual_state) {
            set_green_led(true);
            set_red_led(false);
        } else {
            set_green_led(false);
            set_red_led(false);
        }
    } else {
        // Manual OFF - return to automatic control
        manual_override_active = false;
        // Let alarm_task handle LED states
    }
    
    ESP_LOGI(TAG, "Light power: %s, Manual override: %s", 
             power ? "ON" : "OFF", manual_override_active ? "YES" : "NO");
    return ESP_OK;
}

esp_err_t app_light_set_brightness(uint16_t brightness) {
    // For simple LEDs, brightness just controls on/off
    app_light_set_power(brightness > 0);
    ESP_LOGI(TAG, "Light brightness: %d", brightness);
    return ESP_OK;
}

esp_err_t app_light_set_hue(uint16_t hue) { 
    ESP_LOGI(TAG, "Light hue: %d (ignored for simple LEDs)", hue);
    return ESP_OK; 
}

esp_err_t app_light_set_saturation(uint16_t saturation) { 
    ESP_LOGI(TAG, "Light saturation: %d (ignored for simple LEDs)", saturation);
    return ESP_OK; 
}

float app_get_current_temperature(void) { 
    return g_temperature; 
}

float app_get_current_humidity(void) { 
    return g_humidity; 
}

void app_driver_init() {
    ESP_LOGI(TAG, "Initializing hardware...");
    
    // Initialize DHT22
    esp_err_t ret = dht22_init(DHT22_GPIO);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to initialize DHT22: %s", esp_err_to_name(ret));
    } else {
        ESP_LOGI(TAG, "DHT22 initialized on GPIO %d", DHT22_GPIO);
    }
    
    // Initialize OLED
    oled_init();
    if (oled_initialized) {
        oled_display_message("System Starting");
    }
    
    // Initialize LEDs
    leds_init();
    
    // Initialize buzzer
    buzzer_init();
    buzzer_beep(100); // Startup beep
    
    // Create alarm task
    xTaskCreate(alarm_task, "alarm_task", 2048, NULL, 5, NULL);
    
    // Create sensor timer
    sensor_timer = xTimerCreate("sensor_timer", pdMS_TO_TICKS(REPORTING_PERIOD * 1000),
                                pdTRUE, NULL, sensor_update);
    if (sensor_timer) {
        xTimerStart(sensor_timer, 0);
        ESP_LOGI(TAG, "Sensor timer started (%d seconds interval)", REPORTING_PERIOD);
    }
    
    ESP_LOGI(TAG, "Hardware initialization complete");
    ESP_LOGI(TAG, "Temperature thresholds: %.1f°C - %.1f°C", TEMP_ALARM_LOW, TEMP_ALARM_HIGH);
    ESP_LOGI(TAG, "Humidity thresholds: %.1f%% - %.1f%%", HUMIDITY_ALARM_LOW, HUMIDITY_ALARM_HIGH);
}