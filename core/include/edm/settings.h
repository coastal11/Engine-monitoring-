// Engine Data Monitor - user settings (persisted by the platform layer).
#pragma once

#include <cstdint>

namespace edm {

enum class TempUnit : uint8_t { C, F };
enum class PressUnit : uint8_t { KPa, Bar, Psi };
enum class CanMode : uint8_t { ListenOnly, Normal };
enum class CanBitrate : uint8_t { Auto, K250, K500 };

struct Settings {
    uint8_t version = 1;
    TempUnit temp_unit = TempUnit::C;
    PressUnit press_unit = PressUnit::KPa;
    uint8_t system_volts = 12;            // 12 or 24
    CanMode can_mode = CanMode::ListenOnly;
    CanBitrate can_bitrate = CanBitrate::Auto;
    bool demo_mode = false;
    uint8_t brightness = 100;             // %

    // Alarm limits (base units)
    float coolant_warn_c = 95.0f;
    float coolant_alarm_c = 102.0f;
    float oil_press_alarm_kpa = 100.0f;   // only checked while engine running
    float egt_warn_c = 550.0f;
    float gearbox_temp_warn_c = 95.0f;
    float rpm_max = 0.0f;                 // 0 = auto (use gauge scale)
};

// Display helpers.
float temp_to_display(float c, TempUnit u);
float press_to_display(float kpa, PressUnit u);
const char* temp_unit_text(TempUnit u);
const char* press_unit_text(PressUnit u);

}  // namespace edm
