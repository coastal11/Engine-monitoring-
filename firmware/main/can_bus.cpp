#include "can_bus.h"

#include "board.h"
#include "driver/twai.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

namespace can_bus {

namespace {

const char* TAG = "can";

QueueHandle_t s_rx = nullptr;
SemaphoreHandle_t s_lock = nullptr;
volatile uint32_t s_bitrate = 250000;
volatile bool s_error = false;
bool s_installed = false;

edm::CanMode s_mode = edm::CanMode::ListenOnly;
edm::CanBitrate s_rate_setting = edm::CanBitrate::Auto;
bool s_locked = false;          // auto-detect found a bitrate with valid frames
volatile bool s_reconfigure = false;

uint32_t now_ms() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

void install(uint32_t bitrate, bool listen_only) {
    if (s_installed) {
        twai_stop();
        twai_driver_uninstall();
        s_installed = false;
    }
    twai_general_config_t g = TWAI_GENERAL_CONFIG_DEFAULT(static_cast<gpio_num_t>(BOARD_CAN_TX_GPIO),
                                                          static_cast<gpio_num_t>(BOARD_CAN_RX_GPIO),
                                                          listen_only ? TWAI_MODE_LISTEN_ONLY : TWAI_MODE_NORMAL);
    g.rx_queue_len = 64;
    g.tx_queue_len = 4;
    g.alerts_enabled = TWAI_ALERT_BUS_OFF | TWAI_ALERT_ERR_PASS | TWAI_ALERT_BUS_RECOVERED | TWAI_ALERT_ERR_ACTIVE;
    twai_timing_config_t t = bitrate == 500000 ? (twai_timing_config_t)TWAI_TIMING_CONFIG_500KBITS()
                                                : (twai_timing_config_t)TWAI_TIMING_CONFIG_250KBITS();
    twai_filter_config_t f = TWAI_FILTER_CONFIG_ACCEPT_ALL();
    esp_err_t err = twai_driver_install(&g, &t, &f);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "install failed: %s", esp_err_to_name(err));
        return;
    }
    twai_start();
    s_installed = true;
    s_bitrate = bitrate;
    s_error = false;
    ESP_LOGI(TAG, "started %lu bit/s, %s", static_cast<unsigned long>(bitrate), listen_only ? "listen-only" : "normal");
}

void apply() {
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_rate_setting == edm::CanBitrate::Auto) {
        s_locked = false;
        // Detect in listen-only so a wrong guess never disturbs the bus.
        install(250000, true);
    } else {
        s_locked = true;
        install(s_rate_setting == edm::CanBitrate::K500 ? 500000 : 250000, s_mode == edm::CanMode::ListenOnly);
    }
    xSemaphoreGive(s_lock);
}

void rx_task(void*) {
    uint32_t last_valid = now_ms();
    uint32_t tried_at = now_ms();
    for (;;) {
        if (s_reconfigure) {
            s_reconfigure = false;
            apply();
            last_valid = tried_at = now_ms();
        }
        twai_message_t m;
        if (s_installed && twai_receive(&m, pdMS_TO_TICKS(20)) == ESP_OK) {
            if (!m.extd || m.rtr) continue;  // J1939 / NMEA 2000 use 29-bit IDs only
            edm::CanFrame f;
            f.id = m.identifier;
            f.extended = true;
            f.len = m.data_length_code > 8 ? 8 : m.data_length_code;
            for (int i = 0; i < f.len; ++i) f.data[i] = m.data[i];
            xQueueSend(s_rx, &f, 0);
            last_valid = now_ms();
            if (!s_locked) {
                s_locked = true;
                ESP_LOGI(TAG, "bitrate detected: %lu", static_cast<unsigned long>(s_bitrate));
                if (s_mode == edm::CanMode::Normal) {
                    xSemaphoreTake(s_lock, portMAX_DELAY);
                    install(s_bitrate, false);
                    xSemaphoreGive(s_lock);
                }
            }
        } else if (!s_installed) {
            vTaskDelay(pdMS_TO_TICKS(100));
        }

        uint32_t alerts = 0;
        if (s_installed && twai_read_alerts(&alerts, 0) == ESP_OK) {
            if (alerts & (TWAI_ALERT_ERR_PASS | TWAI_ALERT_BUS_OFF)) s_error = true;
            if (alerts & (TWAI_ALERT_ERR_ACTIVE | TWAI_ALERT_BUS_RECOVERED)) s_error = false;
            if (alerts & TWAI_ALERT_BUS_OFF) twai_initiate_recovery();
            if (alerts & TWAI_ALERT_BUS_RECOVERED) twai_start();
        }

        // Auto bitrate: alternate 250k / 500k (listen-only) until frames arrive.
        const uint32_t t = now_ms();
        if (s_rate_setting == edm::CanBitrate::Auto) {
            if (s_locked && t - last_valid > 10000) {
                s_locked = false;  // bus went quiet; search again when it returns
                tried_at = t;
            }
            if (!s_locked && t - tried_at > 1500) {
                tried_at = t;
                xSemaphoreTake(s_lock, portMAX_DELAY);
                install(s_bitrate == 250000 ? 500000 : 250000, true);
                xSemaphoreGive(s_lock);
            }
        }
    }
}

}  // namespace

void start(const edm::Settings& s) {
    s_rx = xQueueCreate(256, sizeof(edm::CanFrame));
    s_lock = xSemaphoreCreateMutex();
    s_mode = s.can_mode;
    s_rate_setting = s.can_bitrate;
    apply();
    xTaskCreatePinnedToCore(rx_task, "can_rx", 4096, nullptr, 10, nullptr, 0);
}

void configure(const edm::Settings& s) {
    if (s.can_mode == s_mode && s.can_bitrate == s_rate_setting) return;
    s_mode = s.can_mode;
    s_rate_setting = s.can_bitrate;
    s_reconfigure = true;  // applied by the RX task
}

bool receive(edm::CanFrame* f) { return s_rx && xQueueReceive(s_rx, f, 0) == pdTRUE; }

uint32_t bitrate() { return s_bitrate; }
bool bus_error() { return s_error; }

}  // namespace can_bus
