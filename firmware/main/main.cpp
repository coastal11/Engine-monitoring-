// Engine Data Monitor firmware - Waveshare ESP32-S3-Touch-LCD-4.3B.
#include <cstdio>

#include "board.h"
#include "can_bus.h"
#include "edm/alarms.h"
#include "edm/decoder.h"
#include "edm/simulator.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "settings_store.h"
#include "ui.h"

#ifndef EDM_VERSION
#define EDM_VERSION "0.1.0"
#endif

namespace {

const char* TAG = "edm";

edm::EngineBus g_bus;
edm::AlarmManager g_alarms;
edm::Settings g_settings;
edm::EngineSimulator g_sim(edm::SimProtocol::J1939, 2);
bool g_demo_active = false;

esp_lcd_panel_handle_t g_panel = nullptr;
esp_lcd_touch_handle_t g_touch = nullptr;

uint32_t now_ms() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

// ------------------------------------------------------------ LVGL glue ---
void flush_cb(lv_display_t* disp, const lv_area_t* a, uint8_t* px) {
    esp_lcd_panel_draw_bitmap(g_panel, a->x1, a->y1, a->x2 + 1, a->y2 + 1, px);
    lv_display_flush_ready(disp);
}

void touch_cb(lv_indev_t*, lv_indev_data_t* data) {
    data->state = LV_INDEV_STATE_RELEASED;
    if (!g_touch) return;
    esp_lcd_touch_read_data(g_touch);
    esp_lcd_touch_point_data_t pt[1];
    uint8_t cnt = 0;
    if (esp_lcd_touch_get_data(g_touch, pt, &cnt, 1) == ESP_OK && cnt > 0) {
        data->point.x = pt[0].x;
        data->point.y = pt[0].y;
        data->state = LV_INDEV_STATE_PRESSED;
    }
}

void init_lvgl() {
    lv_init();
    lv_tick_set_cb(now_ms);
    lv_display_t* disp = lv_display_create(BOARD_LCD_H_RES, BOARD_LCD_V_RES);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
    // Two partial draw buffers (1/10 screen each) in internal RAM for speed.
    const size_t px = BOARD_LCD_H_RES * BOARD_LCD_V_RES / 10;
    void* b1 = heap_caps_malloc(px * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    void* b2 = heap_caps_malloc(px * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!b1 || !b2) {  // fall back to PSRAM
        b1 = heap_caps_malloc(px * 2, MALLOC_CAP_SPIRAM);
        b2 = heap_caps_malloc(px * 2, MALLOC_CAP_SPIRAM);
    }
    lv_display_set_buffers(disp, b1, b2, px * 2, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(disp, flush_cb);

    lv_indev_t* indev = lv_indev_create();
    lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(indev, touch_cb);
}

// --------------------------------------------------------------- app ------
struct SinkCtx { uint32_t now; };
void sim_sink(const edm::CanFrame& f, void* ctx) { g_bus.on_frame(f, static_cast<SinkCtx*>(ctx)->now); }

void on_settings(const edm::Settings& s, void*) {
    if (s.demo_mode != g_demo_active) {
        g_demo_active = s.demo_mode;
        g_bus.reset();
    }
    can_bus::configure(s);
    settings_store::save_later(s, now_ms());
}

void ui_task(void*) {
    ui::Callbacks cb;
    cb.settings_changed = on_settings;
    ui::create(&g_bus, &g_alarms, &g_settings, cb, EDM_VERSION);
    board_backlight(1);

    uint32_t last_ui = 0;
    SinkCtx ctx{0};
    for (;;) {
        const uint32_t t = now_ms();
        ctx.now = t;
        edm::CanFrame f;
        int n = 0;
        while (n++ < 200 && can_bus::receive(&f)) {
            if (!g_demo_active) g_bus.on_frame(f, t);
        }
        if (g_demo_active) g_sim.poll(t, sim_sink, &ctx);

        if (t - last_ui >= 200) {
            last_ui = t;
            g_alarms.update(g_bus, g_settings, t);
            ui::LinkStatus link;
            link.demo = g_demo_active;
            link.bitrate = can_bus::bitrate();
            link.bus_error = !g_demo_active && can_bus::bus_error();
            ui::refresh(t, link);
            settings_store::poll(t);
        }
        uint32_t wait = lv_timer_handler();
        vTaskDelay(pdMS_TO_TICKS(wait < 5 ? 5 : (wait > 20 ? 20 : wait)));
    }
}

}  // namespace

extern "C" void app_main(void) {
    ESP_LOGI(TAG, "Engine Data Monitor %s", EDM_VERSION);
    settings_store::load(&g_settings);
    g_demo_active = g_settings.demo_mode;

    ESP_ERROR_CHECK(board_init(&g_panel, &g_touch));
    init_lvgl();
    can_bus::start(g_settings);

    xTaskCreatePinnedToCore(ui_task, "ui", 16 * 1024, nullptr, 5, nullptr, 1);
}
