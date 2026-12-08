// Engine Data Monitor - LVGL touchscreen user interface.
//
// The same UI runs on the ESP32 display and in the desktop simulator. The
// platform owns the EngineBus, AlarmManager and Settings; the UI reads them
// in refresh() and writes Settings when the user changes something.
#pragma once

#include <cstdint>

#include "edm/alarms.h"
#include "edm/decoder.h"
#include "edm/settings.h"
#include "lvgl.h"

namespace ui {

struct LinkStatus {
    bool demo = false;          // simulated data
    uint32_t bitrate = 250000;  // current CAN bitrate
    bool bus_error = false;     // CAN controller error passive / bus off
};

struct Callbacks {
    // Called after the user changes any setting (save it, apply CAN mode, ...).
    void (*settings_changed)(const edm::Settings& s, void* ctx) = nullptr;
    void* ctx = nullptr;
};

enum class Page : uint8_t { Gauges, Data, Faults, Settings };

void create(edm::EngineBus* bus, edm::AlarmManager* alarms, edm::Settings* settings, const Callbacks& cb,
            const char* version);

// Update every widget from the data model. Call 4-10 times per second.
void refresh(uint32_t now_ms, const LinkStatus& link);

void show_page(Page p);
// -1 = both engines side by side, otherwise engine index.
void select_engine(int index);
void acknowledge_alarms();

}  // namespace ui
