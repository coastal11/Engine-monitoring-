// Board bring-up for the Waveshare ESP32-S3-Touch-LCD-4.3B. The init sequence
// follows Waveshare's ESP-IDF example for this board.
#include "board.h"

#include "driver/gpio.h"
#include "driver/i2c.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_rgb.h"
#include "esp_lcd_touch_gt911.h"
#include "esp_log.h"
#include "esp_rom_sys.h"

static const char* TAG = "board";

#define I2C_PORT 0
#define I2C_SDA 8
#define I2C_SCL 9
#define I2C_FREQ_HZ 400000
#define I2C_TIMEOUT_MS 1000
#define TOUCH_INT_GPIO 4

// CH422G I/O expander: write 0x01 to 0x24 to enable outputs, then write the
// EXIO0-7 output byte to 0x38.
#define CH422G_MODE_ADDR 0x24
#define CH422G_OUT_ADDR 0x38
#define EXIO_TOUCH_RST (1 << 1)
#define EXIO_BACKLIGHT (1 << 2)
#define EXIO_LCD_RST (1 << 3)
#define EXIO_SD_CS (1 << 4)

static uint8_t s_exio = EXIO_TOUCH_RST | EXIO_LCD_RST | EXIO_SD_CS;

static esp_err_t i2c_init(void) {
    static bool done = false;
    if (done) return ESP_OK;
    i2c_config_t conf = {
        .mode = I2C_MODE_MASTER,
        .sda_io_num = I2C_SDA,
        .scl_io_num = I2C_SCL,
        .sda_pullup_en = GPIO_PULLUP_ENABLE,
        .scl_pullup_en = GPIO_PULLUP_ENABLE,
        .master.clk_speed = I2C_FREQ_HZ,
    };
    esp_err_t err = i2c_param_config(I2C_PORT, &conf);
    if (err != ESP_OK) return err;
    err = i2c_driver_install(I2C_PORT, conf.mode, 0, 0, 0);
    if (err == ESP_OK) done = true;
    return err;
}

static esp_err_t exio_write(uint8_t value) {
    uint8_t mode = 0x01;
    esp_err_t err = i2c_master_write_to_device(I2C_PORT, CH422G_MODE_ADDR, &mode, 1, pdMS_TO_TICKS(I2C_TIMEOUT_MS));
    if (err != ESP_OK) return err;
    s_exio = value;
    return i2c_master_write_to_device(I2C_PORT, CH422G_OUT_ADDR, &s_exio, 1, pdMS_TO_TICKS(I2C_TIMEOUT_MS));
}

esp_err_t board_backlight(int on) {
    uint8_t v = on ? (s_exio | EXIO_BACKLIGHT) : (s_exio & ~EXIO_BACKLIGHT);
    return exio_write(v);
}

static void touch_reset(void) {
    // Hold INT low while releasing reset so the GT911 takes address 0x5D.
    gpio_config_t io = {
        .pin_bit_mask = 1ULL << TOUCH_INT_GPIO,
        .mode = GPIO_MODE_OUTPUT,
    };
    gpio_config(&io);
    exio_write(s_exio & ~EXIO_TOUCH_RST);
    esp_rom_delay_us(100 * 1000);
    gpio_set_level(TOUCH_INT_GPIO, 0);
    esp_rom_delay_us(100 * 1000);
    exio_write(s_exio | EXIO_TOUCH_RST);
    esp_rom_delay_us(200 * 1000);
}

esp_err_t board_init(esp_lcd_panel_handle_t* panel, esp_lcd_touch_handle_t* touch) {
    *panel = NULL;
    *touch = NULL;

    ESP_LOGI(TAG, "RGB LCD init");
    esp_lcd_rgb_panel_config_t cfg = {
        .clk_src = LCD_CLK_SRC_DEFAULT,
        .timings =
            {
                .pclk_hz = 16 * 1000 * 1000,
                .h_res = BOARD_LCD_H_RES,
                .v_res = BOARD_LCD_V_RES,
                .hsync_pulse_width = 4,
                .hsync_back_porch = 8,
                .hsync_front_porch = 8,
                .vsync_pulse_width = 4,
                .vsync_back_porch = 8,
                .vsync_front_porch = 8,
                .flags = {.pclk_active_neg = 1},
            },
        .data_width = 16,
        .bits_per_pixel = 16,
        .num_fbs = 1,
        .bounce_buffer_size_px = BOARD_LCD_H_RES * 10,
        .dma_burst_size = 64,
        .hsync_gpio_num = 46,
        .vsync_gpio_num = 3,
        .de_gpio_num = 5,
        .pclk_gpio_num = 7,
        .disp_gpio_num = -1,
        .data_gpio_nums = {14, 38, 18, 17, 10, 39, 0, 45, 48, 47, 21, 1, 2, 42, 41, 40},
        .flags = {.fb_in_psram = 1},
    };
    esp_err_t err = esp_lcd_new_rgb_panel(&cfg, panel);
    if (err != ESP_OK) return err;
    ESP_ERROR_CHECK(esp_lcd_panel_reset(*panel));
    ESP_ERROR_CHECK(esp_lcd_panel_init(*panel));

    ESP_LOGI(TAG, "I2C / IO expander / touch init");
    ESP_ERROR_CHECK(i2c_init());
    touch_reset();

    esp_lcd_panel_io_handle_t tp_io = NULL;
    esp_lcd_panel_io_i2c_config_t tp_io_cfg = ESP_LCD_TOUCH_IO_I2C_GT911_CONFIG();
    tp_io_cfg.scl_speed_hz = 0;  // legacy I2C driver: bus speed set above
    err = esp_lcd_new_panel_io_i2c((esp_lcd_i2c_bus_handle_t)I2C_PORT, &tp_io_cfg, &tp_io);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "touch IO init failed: %s", esp_err_to_name(err));
        return ESP_OK;  // run without touch rather than not at all
    }
    esp_lcd_touch_config_t tp_cfg = {
        .x_max = BOARD_LCD_H_RES,
        .y_max = BOARD_LCD_V_RES,
        .rst_gpio_num = -1,
        .int_gpio_num = -1,
    };
    err = esp_lcd_touch_new_i2c_gt911(tp_io, &tp_cfg, touch);
    if (err != ESP_OK) ESP_LOGE(TAG, "GT911 init failed: %s", esp_err_to_name(err));
    return ESP_OK;
}
