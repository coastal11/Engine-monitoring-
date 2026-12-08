// CAN (TWAI) receive with automatic 250k / 500k detection.
#pragma once

#include <cstdint>

#include "edm/can_frame.h"
#include "edm/settings.h"

namespace can_bus {

void start(const edm::Settings& s);
// Re-apply mode / bitrate after a settings change.
void configure(const edm::Settings& s);

// Non-blocking: returns true and fills `f` if a frame is waiting.
bool receive(edm::CanFrame* f);

uint32_t bitrate();
bool bus_error();

}  // namespace can_bus
