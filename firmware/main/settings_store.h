// Settings persistence in NVS flash.
#pragma once

#include "edm/settings.h"

namespace settings_store {

void load(edm::Settings* s);
// Saves after a short delay so rapid +/- presses don't wear the flash.
void save_later(const edm::Settings& s, uint32_t now_ms);
void poll(uint32_t now_ms);

}  // namespace settings_store
