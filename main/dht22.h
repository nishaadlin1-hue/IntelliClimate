/*
 * DHT22 Temperature and Humidity Sensor Driver
 * Manual implementation without external dependencies
 */

#ifndef DHT22_H
#define DHT22_H

#include <stdint.h>
#include <esp_err.h>

#ifdef __cplusplus
extern "C" {
#endif

// DHT22 sensor types
#define DHT22_DATA_BITS 40
#define DHT22_TIMEOUT_US 1000000  // 1 second timeout

// Function prototypes
esp_err_t dht22_init(int gpio_pin);
esp_err_t dht22_read(int gpio_pin, float *temperature, float *humidity);

#ifdef __cplusplus
}
#endif

#endif // DHT22_H


