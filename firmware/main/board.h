// Board support for the Waveshare ESP32-S3-Touch-LCD-4.3B.
//
// Pin map taken from Waveshare's own ESP-IDF examples for this board
// (github.com/waveshareteam/ESP32-S3-Touch-LCD-4.3B):
//   LCD   : 16-bit RGB565 parallel, 800x480 @ 16 MHz pixel clock
//   Touch : GT911 on I2C0 (SDA 8, SCL 9), INT on GPIO4
//   IO    : CH422G expander on I2C0 - backlight (EXIO2), touch reset (EXIO1)
//   CAN   : TX GPIO15, RX GPIO16 (on-board transceiver, screw terminals)
#pragma once

#include "esp_err.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_touch.h"

#ifdef __cplusplus
extern "C" {
#endif

#define BOARD_LCD_H_RES 800
#define BOARD_LCD_V_RES 480
#define BOARD_CAN_TX_GPIO 15
#define BOARD_CAN_RX_GPIO 16

esp_err_t board_init(esp_lcd_panel_handle_t* panel, esp_lcd_touch_handle_t* touch);
esp_err_t board_backlight(int on);

#ifdef __cplusplus
}
#endif
