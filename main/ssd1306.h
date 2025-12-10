#ifndef SSD1306_H
#define SSD1306_H

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

// SSD1306 OLED Display structure
typedef struct {
    int _address;
    int _sda;
    int _scl;
    int _rst;
} SSD1306_t;

// Function declarations
esp_err_t i2c_master_init(SSD1306_t *dev, int sda, int scl, int rst);
void ssd1306_init(SSD1306_t *dev, int width, int height);
void ssd1306_clear_screen(SSD1306_t *dev, bool invert);
void ssd1306_display_text(SSD1306_t *dev, int page, char *text, int text_len, bool invert);
void ssd1306_contrast(SSD1306_t *dev, int contrast);

#endif // SSD1306_H
