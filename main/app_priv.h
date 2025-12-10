#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <esp_rmaker_core.h>  // Add this for esp_rmaker_device_t

// Light defaults
#define DEFAULT_POWER       false  // Start with LEDs OFF
#define DEFAULT_HUE         180
#define DEFAULT_SATURATION  100
#define DEFAULT_BRIGHTNESS  100

// Sensor defaults
#define DEFAULT_TEMPERATURE 25.0
#define DEFAULT_HUMIDITY    50.0
#define REPORTING_PERIOD    10 /* Seconds */

// Temperature/Humidity Alarm Thresholds
#define TEMP_ALARM_LOW      20.0   // Alarm if temperature < 20°C
#define TEMP_ALARM_HIGH     35.0   // Alarm if temperature > 35°C
#define HUMIDITY_ALARM_LOW  30.0   // Alarm if humidity < 30%
#define HUMIDITY_ALARM_HIGH 90.0   // Alarm if humidity > 90%

// GPIO Definitions for YOUR hardware
#define BUZZER_GPIO         2     // Buzzer
#define OLED_SDA_GPIO       3     // OLED SDA
#define OLED_SCL_GPIO       4     // OLED SCL
#define OLED_RST_GPIO       -1    // OLED RST (not connected)
#define RED_LED_GPIO        5     // Red LED (for alarms)
#define GREEN_LED_GPIO      6     // Green LED (for normal status)
#define DHT22_GPIO          7     // DHT22 sensor

/* ===== EXTERN DECLARATIONS ===== */
// Device pointers (defined in app_main.c)
extern esp_rmaker_device_t *light_device;
extern esp_rmaker_device_t *temp_sensor_device;
extern esp_rmaker_device_t *alert_device;
extern esp_rmaker_device_t *buzzer_device;

// Alarm state variables (defined in app_driver.c)
extern bool temperature_alarm_active;
extern bool humidity_alarm_active;

/* ===== FUNCTION DECLARATIONS ===== */
// Driver functions
void app_driver_init(void);
esp_err_t app_light_set_power(bool power);
esp_err_t app_light_set_brightness(uint16_t brightness);
esp_err_t app_light_set_hue(uint16_t hue);
esp_err_t app_light_set_saturation(uint16_t saturation);

// Sensor functions  
float app_get_current_temperature(void);
float app_get_current_humidity(void);

// Temperature/Humidity alarm functions
void check_temperature_humidity_alarms(float temp, float humidity);
void stop_all_alarms(void);
void start_alarm(void);

// Buzzer control functions (for RainMaker override)
void buzzer_set_state(bool state);
bool buzzer_get_state(void);

// LED control functions (for RainMaker override)
void led_set_state(bool state);
bool led_get_state(void);

// OLED Display functions
void oled_init(void);
void oled_display_temp_humidity(float temp, float humidity);
void oled_display_message(const char *message);
void oled_clear(void);

// Buzzer functions
void buzzer_init(void);
void buzzer_beep(int duration_ms);
void buzzer_alarm_pattern(void);
void buzzer_stop(void);

// LED functions
void leds_init(void);
void set_red_led(bool state);
void set_green_led(bool state);

// Notification function (updated for temp/humidity alerts)
void send_environment_alert(const char *message, float temp, float humidity);