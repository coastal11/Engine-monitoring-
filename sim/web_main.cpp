// Engine Data Monitor - browser build (Emscripten). The page drives time and
// touch input from JavaScript and copies the frame buffer to a <canvas>.
#include <emscripten/emscripten.h>

#include <cstdint>
#include <vector>

#include "edm/alarms.h"
#include "edm/decoder.h"
#include "edm/simulator.h"
#include "lvgl.h"
#include "ui.h"

using namespace edm;

namespace {

constexpr int W = 800, H = 480;
EngineBus g_bus;
AlarmManager g_alarms;
Settings g_settings;
EngineSimulator g_sim(SimProtocol::J1939, 2);
uint32_t g_ms = 1;
uint32_t g_last_ui = 0;
std::vector<uint16_t> g_fb(W * H);
std::vector<uint32_t> g_rgba(W * H);
int g_px = 0, g_py = 0;
bool g_pressed = false;        // finger currently down
bool g_press_pending = false;  // a press the UI has not read yet
bool g_dirty = true;

uint32_t tick() { return g_ms; }
void flush_cb(lv_display_t* d, const lv_area_t*, uint8_t*) {
    g_dirty = true;
    lv_display_flush_ready(d);
}
void read_cb(lv_indev_t*, lv_indev_data_t* data) {
    data->point.x = g_px;
    data->point.y = g_py;
    // A quick tap can go down and up between two input reads; report it as
    // pressed once so the tap is never lost.
    data->state = (g_pressed || g_press_pending) ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    g_press_pending = false;
}
struct Ctx { uint32_t now; };
void sink(const CanFrame& f, void* c) { g_bus.on_frame(f, static_cast<Ctx*>(c)->now); }
void on_settings(const Settings&, void*) {}

}  // namespace

extern "C" {

EMSCRIPTEN_KEEPALIVE void edm_init() {
    lv_init();
    lv_tick_set_cb(tick);
    lv_display_t* d = lv_display_create(W, H);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(d, g_fb.data(), nullptr, g_fb.size() * 2, LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(d, flush_cb);
    lv_indev_t* in = lv_indev_create();
    lv_indev_set_type(in, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(in, read_cb);
    g_settings.demo_mode = true;
    ui::Callbacks cb;
    cb.settings_changed = on_settings;
    ui::create(&g_bus, &g_alarms, &g_settings, cb, "web demo");
}

// Restart the simulated engines. proto: 0 = J1939, 1 = NMEA 2000.
EMSCRIPTEN_KEEPALIVE void edm_restart(int proto, int engines, int start_s) {
    g_bus.reset();
    g_sim = EngineSimulator(proto ? SimProtocol::Nmea2000 : SimProtocol::J1939, engines);
    g_ms = static_cast<uint32_t>(start_s) * 1000 + 1;
    g_last_ui = 0;
    ui::select_engine(0);
}

// Advance simulated time by dt milliseconds.
EMSCRIPTEN_KEEPALIVE void edm_step(int dt) {
    Ctx c{0};
    for (int left = dt; left > 0; left -= 20) {
        g_ms += left < 20 ? left : 20;
        c.now = g_ms;
        g_sim.poll(g_ms, sink, &c);
    }
    if (g_ms - g_last_ui >= 200) {
        g_last_ui = g_ms;
        g_alarms.update(g_bus, g_settings, g_ms);
        ui::LinkStatus link;
        link.demo = true;
        ui::refresh(g_ms, link);
    }
    lv_timer_handler();
}

EMSCRIPTEN_KEEPALIVE void edm_pointer(int x, int y, int pressed) {
    g_px = x;
    g_py = y;
    if (pressed && !g_pressed) g_press_pending = true;
    g_pressed = pressed != 0;
}

EMSCRIPTEN_KEEPALIVE int edm_cycle_seconds() { return static_cast<int>((g_ms / 1000) % 120); }

// Returns a pointer to an RGBA frame (W*H*4 bytes), or 0 if unchanged.
EMSCRIPTEN_KEEPALIVE uint32_t* edm_frame() {
    if (!g_dirty) return nullptr;
    g_dirty = false;
    for (int i = 0; i < W * H; ++i) {
        uint16_t p = g_fb[i];
        uint32_t r = (p >> 11) & 0x1F, g = (p >> 5) & 0x3F, b = p & 0x1F;
        r = (r << 3) | (r >> 2);
        g = (g << 2) | (g >> 4);
        b = (b << 3) | (b >> 2);
        g_rgba[i] = 0xFF000000u | (b << 16) | (g << 8) | r;
    }
    return g_rgba.data();
}

}  // extern "C"
