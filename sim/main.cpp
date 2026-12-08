// Engine Data Monitor - desktop simulator.
//
//   edm_sim                      open an 800x480 window (needs SDL2) with two
//                                simulated J1939 engines
//   edm_sim --n2k                simulate NMEA 2000 engines instead
//   edm_sim --engines 1          single engine
//   edm_sim --size 1024x600      other screen sizes (e.g. the 5" / 7" boards)
//   edm_sim --screenshots DIR    headless: render every page to BMP files
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "edm/alarms.h"
#include "edm/decoder.h"
#include "edm/simulator.h"
#include "lvgl.h"
#include "ui.h"

#ifdef EDM_HAVE_SDL
#include <SDL2/SDL.h>
#endif

using namespace edm;

namespace {

EngineBus g_bus;
AlarmManager g_alarms;
Settings g_settings;
uint32_t g_virtual_ms = 0;

struct SinkCtx { uint32_t now; };
void sink(const CanFrame& f, void* ctx) { g_bus.on_frame(f, static_cast<SinkCtx*>(ctx)->now); }

void settings_changed(const Settings&, void*) {}

uint32_t virtual_tick() { return g_virtual_ms; }

// --------------------------------------------------------------- headless --
std::vector<uint16_t> g_fb;
int g_w = 800, g_h = 480;

void flush_cb(lv_display_t* disp, const lv_area_t*, uint8_t*) { lv_display_flush_ready(disp); }

bool write_bmp(const char* path) {
    FILE* f = std::fopen(path, "wb");
    if (!f) return false;
    const int row = g_w * 3;
    const int pad = (4 - row % 4) % 4;
    const uint32_t size = 54 + (row + pad) * g_h;
    uint8_t h[54] = {'B', 'M'};
    auto w32 = [&](int o, uint32_t v) { h[o] = v; h[o + 1] = v >> 8; h[o + 2] = v >> 16; h[o + 3] = v >> 24; };
    w32(2, size); w32(10, 54); w32(14, 40); w32(18, g_w); w32(22, g_h);
    h[26] = 1; h[28] = 24;
    std::fwrite(h, 1, 54, f);
    std::vector<uint8_t> line(row + pad, 0);
    for (int y = g_h - 1; y >= 0; --y) {
        for (int x = 0; x < g_w; ++x) {
            uint16_t p = g_fb[y * g_w + x];
            uint8_t r = (p >> 11) & 0x1F, gg = (p >> 5) & 0x3F, b = p & 0x1F;
            line[x * 3 + 0] = static_cast<uint8_t>((b << 3) | (b >> 2));
            line[x * 3 + 1] = static_cast<uint8_t>((gg << 2) | (gg >> 4));
            line[x * 3 + 2] = static_cast<uint8_t>((r << 3) | (r >> 2));
        }
        std::fwrite(line.data(), 1, line.size(), f);
    }
    std::fclose(f);
    return true;
}

// Advance simulated time, feeding the decoder and the UI.
void run_until(EngineSimulator& sim, uint32_t until_ms, const ui::LinkStatus& link) {
    SinkCtx ctx{0};
    while (g_virtual_ms < until_ms) {
        g_virtual_ms += 20;
        ctx.now = g_virtual_ms;
        sim.poll(g_virtual_ms, sink, &ctx);
        if (g_virtual_ms % 200 == 0) {
            g_alarms.update(g_bus, g_settings, g_virtual_ms);
            ui::refresh(g_virtual_ms, link);
        }
        lv_timer_handler();
    }
}

void snap(lv_display_t* disp, const std::string& dir, const char* name) {
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(disp);
    std::string path = dir + "/" + name + ".bmp";
    if (write_bmp(path.c_str())) std::printf("wrote %s\n", path.c_str());
}

int run_screenshots(const std::string& dir, EngineSimulator& sim, const char* proto_tag) {
    lv_tick_set_cb(virtual_tick);
    g_fb.assign(static_cast<size_t>(g_w) * g_h, 0);
    lv_display_t* disp = lv_display_create(g_w, g_h);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(disp, g_fb.data(), nullptr, g_fb.size() * 2, LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(disp, flush_cb);

    ui::Callbacks cb;
    cb.settings_changed = settings_changed;
    ui::create(&g_bus, &g_alarms, &g_settings, cb, "sim");
    ui::LinkStatus link;
    link.demo = true;

    std::string p = std::string(proto_tag);
    run_until(sim, 45000, link);  // cruising, everything normal
    ui::show_page(ui::Page::Gauges);
    ui::select_engine(0);
    run_until(sim, 45400, link);
    snap(disp, dir, (p + "_1_gauges").c_str());
    ui::select_engine(-1);
    run_until(sim, 45800, link);
    snap(disp, dir, (p + "_2_twin").c_str());
    ui::select_engine(0);
    ui::show_page(ui::Page::Data);
    run_until(sim, 46200, link);
    snap(disp, dir, (p + "_3_data").c_str());

    run_until(sim, 82000, link);  // engine 0 overheating + water in fuel
    ui::show_page(ui::Page::Gauges);
    run_until(sim, 82400, link);
    snap(disp, dir, (p + "_4_alarm_popup").c_str());
    ui::acknowledge_alarms();
    ui::show_page(ui::Page::Faults);
    run_until(sim, 82800, link);
    snap(disp, dir, (p + "_5_faults").c_str());
    ui::show_page(ui::Page::Gauges);
    run_until(sim, 83200, link);
    snap(disp, dir, (p + "_6_gauges_hot").c_str());
    ui::show_page(ui::Page::Settings);
    run_until(sim, 83600, link);
    snap(disp, dir, (p + "_7_settings").c_str());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    std::string shots;
    SimProtocol proto = SimProtocol::J1939;
    int engines = 2;
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--screenshots") && i + 1 < argc) shots = argv[++i];
        else if (!std::strcmp(argv[i], "--n2k")) proto = SimProtocol::Nmea2000;
        else if (!std::strcmp(argv[i], "--engines") && i + 1 < argc) engines = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--size") && i + 1 < argc) std::sscanf(argv[++i], "%dx%d", &g_w, &g_h);
        else {
            std::printf("usage: %s [--n2k] [--engines 1|2] [--size WxH] [--screenshots DIR]\n", argv[0]);
            return 1;
        }
    }

    lv_init();
    EngineSimulator sim(proto, engines);

    if (!shots.empty())
        return run_screenshots(shots, sim, proto == SimProtocol::J1939 ? "j1939" : "n2k");

#ifdef EDM_HAVE_SDL
    lv_display_t* disp = lv_sdl_window_create(g_w, g_h);
    lv_sdl_window_set_title(disp, "Engine Data Monitor - simulator");
    lv_sdl_mouse_create();
    ui::Callbacks cb;
    cb.settings_changed = settings_changed;
    ui::create(&g_bus, &g_alarms, &g_settings, cb, "sim");
    ui::LinkStatus link;
    link.demo = true;
    uint32_t last_ui = 0;
    SinkCtx ctx{0};
    while (true) {
        uint32_t now = SDL_GetTicks();
        ctx.now = now;
        sim.poll(now, sink, &ctx);
        if (now - last_ui >= 200) {
            last_ui = now;
            g_alarms.update(g_bus, g_settings, now);
            ui::refresh(now, link);
        }
        uint32_t wait = lv_timer_handler();
        SDL_Delay(wait > 10 ? 10 : wait);
    }
#else
    std::printf("Built without SDL2: only --screenshots mode is available.\n");
    return 1;
#endif
}
