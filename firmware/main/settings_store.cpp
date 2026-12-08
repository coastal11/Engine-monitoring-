#include "settings_store.h"

#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

namespace settings_store {

namespace {
const char* TAG = "settings";
const char* kNs = "edm";
const char* kKey = "settings";
edm::Settings s_pending;
bool s_dirty = false;
uint32_t s_due = 0;
}  // namespace

void load(edm::Settings* s) {
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }
    nvs_handle_t h;
    if (nvs_open(kNs, NVS_READONLY, &h) != ESP_OK) return;  // first boot: defaults
    edm::Settings tmp;
    size_t len = sizeof(tmp);
    if (nvs_get_blob(h, kKey, &tmp, &len) == ESP_OK && len == sizeof(tmp) && tmp.version == edm::Settings{}.version) {
        *s = tmp;
        ESP_LOGI(TAG, "loaded");
    }
    nvs_close(h);
}

void save_later(const edm::Settings& s, uint32_t now_ms) {
    s_pending = s;
    s_dirty = true;
    s_due = now_ms + 2000;
}

void poll(uint32_t now_ms) {
    if (!s_dirty || static_cast<int32_t>(now_ms - s_due) < 0) return;
    s_dirty = false;
    nvs_handle_t h;
    if (nvs_open(kNs, NVS_READWRITE, &h) != ESP_OK) return;
    if (nvs_set_blob(h, kKey, &s_pending, sizeof(s_pending)) == ESP_OK) nvs_commit(h);
    nvs_close(h);
    ESP_LOGI(TAG, "saved");
}

}  // namespace settings_store
