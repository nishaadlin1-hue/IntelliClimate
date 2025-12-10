/*
 * DHT22 Temperature and Humidity Sensor Driver Implementation
 * Manual implementation without external dependencies
 */

#include "dht22.h"
#include <driver/gpio.h>
#include <esp_timer.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <string.h>
#include <stdio.h>

// Simple logging without ESP_LOG macros to avoid configuration issues
#define DHT_LOGI(format, ...) printf("[DHT22] " format "\n", ##__VA_ARGS__)
#define DHT_LOGE(format, ...) printf("[DHT22 ERROR] " format "\n", ##__VA_ARGS__)

static const char *TAG = "dht22";

// Timing constants (in microseconds)
#define DHT22_START_SIGNAL_LOW_US   2000   // MCU pulls low for 1-10ms (increased for reliability)
#define DHT22_START_SIGNAL_HIGH_US  30     // MCU pulls high for 20-40us
#define DHT22_RESPONSE_LOW_US       80     // Sensor pulls low for ~80us
#define DHT22_RESPONSE_HIGH_US      80     // Sensor pulls high for ~80us
#define DHT22_BIT_START_LOW_US      50     // Each bit starts with 50us low
#define DHT22_BIT_ZERO_HIGH_US      26     // 0 bit: high for 26-28us
#define DHT22_BIT_ONE_HIGH_US       70     // 1 bit: high for 70us
//#define DHT22_TIMEOUT_US            200000 // 200ms timeout for operations (increased)

// Internal functions
static esp_err_t send_start_signal(int gpio_pin);
static esp_err_t wait_for_response(int gpio_pin);
static esp_err_t read_bit(int gpio_pin, uint8_t *bit);
static esp_err_t read_data(int gpio_pin, uint8_t data[5]);
static uint8_t calculate_checksum(uint8_t data[4]);

esp_err_t dht22_init(int gpio_pin) {
    // Configure GPIO as input initially
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << gpio_pin),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };

    esp_err_t ret = gpio_config(&io_conf);
    if (ret != ESP_OK) {
        DHT_LOGE("Failed to configure GPIO %d: %s", gpio_pin, esp_err_to_name(ret));
        return ret;
    }

    DHT_LOGI("DHT22 initialized on GPIO %d", gpio_pin);
    return ESP_OK;
}

esp_err_t dht22_read(int gpio_pin, float *temperature, float *humidity) {
    uint8_t data[5] = {0};

    // Send start signal
    esp_err_t ret = send_start_signal(gpio_pin);
    if (ret != ESP_OK) {
        return ret;
    }

    // Wait for sensor response
    ret = wait_for_response(gpio_pin);
    if (ret != ESP_OK) {
        return ret;
    }

    // Read 40 bits of data
    ret = read_data(gpio_pin, data);
    if (ret != ESP_OK) {
        return ret;
    }

    // Verify checksum
    uint8_t checksum = calculate_checksum(data);
    if (checksum != data[4]) {
        DHT_LOGE("Checksum mismatch: calculated 0x%02x, received 0x%02x", checksum, data[4]);
        return ESP_ERR_INVALID_CRC;
    }

    // Convert raw data to temperature and humidity
    uint16_t raw_humidity = (data[0] << 8) | data[1];
    uint16_t raw_temperature = (data[2] << 8) | data[3];

    *humidity = (float)raw_humidity / 10.0f;
    *temperature = (float)raw_temperature / 10.0f;

    // Handle negative temperatures (DHT22 uses 2's complement for negative)
    if (raw_temperature & 0x8000) {
        *temperature = -(*temperature);
    }

    // Apply calibration offsets
    *temperature -= 9.0f;  // Offset by -9°C
    *humidity += 37.0f;     // Offset by +7%

    DHT_LOGI("DHT22 read: Temp=%.1f°C, Hum=%.1f%%", *temperature, *humidity);
    return ESP_OK;
}

static esp_err_t send_start_signal(int gpio_pin) {
    // Configure as output
    gpio_set_direction(gpio_pin, GPIO_MODE_OUTPUT);

    // Pull low for start signal
    gpio_set_level(gpio_pin, 0);
    esp_rom_delay_us(DHT22_START_SIGNAL_LOW_US);

    // Pull high and wait for response
    gpio_set_level(gpio_pin, 1);
    esp_rom_delay_us(DHT22_START_SIGNAL_HIGH_US);

    // Configure back to input
    gpio_set_direction(gpio_pin, GPIO_MODE_INPUT);

    return ESP_OK;
}

static esp_err_t wait_for_response(int gpio_pin) {
    uint64_t start_time = esp_timer_get_time();

    // Wait for sensor to pull low (80us)
    while (gpio_get_level(gpio_pin) == 1) {
        if (esp_timer_get_time() - start_time > DHT22_TIMEOUT_US) {
            DHT_LOGE("Timeout waiting for sensor response (low)");
            return ESP_ERR_TIMEOUT;
        }
    }

    // Wait for sensor to pull high (80us)
    start_time = esp_timer_get_time();
    while (gpio_get_level(gpio_pin) == 0) {
        if (esp_timer_get_time() - start_time > DHT22_TIMEOUT_US) {
            DHT_LOGE("Timeout waiting for sensor response (high)");
            return ESP_ERR_TIMEOUT;
        }
    }

    return ESP_OK;
}

static esp_err_t read_bit(int gpio_pin, uint8_t *bit) {
    uint64_t start_time;

    // Wait for bit start (50us low)
    start_time = esp_timer_get_time();
    while (gpio_get_level(gpio_pin) == 1) {
        if (esp_timer_get_time() - start_time > DHT22_TIMEOUT_US) {
            DHT_LOGE("Timeout waiting for bit start");
            return ESP_ERR_TIMEOUT;
        }
    }

    // Wait for bit data (high pulse)
    start_time = esp_timer_get_time();
    while (gpio_get_level(gpio_pin) == 0) {
        if (esp_timer_get_time() - start_time > DHT22_TIMEOUT_US) {
            DHT_LOGE("Timeout waiting for bit data");
            return ESP_ERR_TIMEOUT;
        }
    }

    // Measure high pulse duration
    start_time = esp_timer_get_time();
    while (gpio_get_level(gpio_pin) == 1) {
        if (esp_timer_get_time() - start_time > DHT22_TIMEOUT_US) {
            DHT_LOGE("Timeout during bit read");
            return ESP_ERR_TIMEOUT;
        }
    }

    uint64_t pulse_duration = esp_timer_get_time() - start_time;

    // Determine bit value based on pulse duration
    // 0 bit: ~26-28us, 1 bit: ~70us
    *bit = (pulse_duration > 50) ? 1 : 0;

    return ESP_OK;
}

static esp_err_t read_data(int gpio_pin, uint8_t data[5]) {
    for (int byte = 0; byte < 5; byte++) {
        for (int bit = 0; bit < 8; bit++) {
            uint8_t bit_value;
            esp_err_t ret = read_bit(gpio_pin, &bit_value);
            if (ret != ESP_OK) {
                return ret;
            }
            data[byte] |= (bit_value << (7 - bit));
        }
    }
    return ESP_OK;
}

static uint8_t calculate_checksum(uint8_t data[4]) {
    return data[0] + data[1] + data[2] + data[3];
}
