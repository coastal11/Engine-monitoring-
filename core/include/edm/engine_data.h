// Engine Data Monitor - engine data model shared by decoders, alarms and UI.
#pragma once

#include <array>
#include <cstdint>

namespace edm {

// Every value is stored in fixed base units; the UI converts for display.
enum class Param : uint8_t {
    Rpm,              // rpm
    Load,             // % load at current speed
    Torque,           // % actual torque
    CoolantTemp,      // degC
    CoolantPress,     // kPa
    CoolantLevel,     // %
    OilPress,         // kPa
    OilTemp,          // degC
    OilLevel,         // %
    FuelPress,        // kPa
    FuelTemp,         // degC
    FuelRate,         // L/h
    FuelLevel,        // %
    Boost,            // kPa (gauge, intake manifold)
    IntakeTemp,       // degC
    ExhaustTemp,      // degC
    BatteryVolts,     // V
    AltVolts,         // V (charging system)
    Hours,            // h
    TransOilPress,    // kPa (gearbox)
    TransOilTemp,     // degC (gearbox)
    Count
};
constexpr int kParamCount = static_cast<int>(Param::Count);

enum class Unit : uint8_t { None, Rpm, Percent, TempC, PressKPa, Volts, LitresPerHour, Hours };

struct ParamInfo {
    const char* name;   // long name
    const char* short_name;
    Unit unit;
    float min;          // gauge scale
    float max;
};
const ParamInfo& param_info(Param p);

// One J1939 diagnostic trouble code (DM1) or NMEA 2000 discrete warning.
struct Fault {
    uint32_t spn = 0;
    uint8_t fmi = 0;
    uint8_t occurrences = 0;
};

// J1939 DM1 lamp states (2-bit: 0 off, 1 on, 3 n/a).
struct Lamps {
    uint8_t protect = 0;   // PL  - protect lamp
    uint8_t amber = 0;     // AWL - amber warning
    uint8_t red = 0;       // RSL - red stop
    uint8_t mil = 0;       // MIL - malfunction indicator
};

enum class Protocol : uint8_t { None, J1939, Nmea2000 };

struct Reading {
    float value = 0.0f;
    uint32_t updated_ms = 0;
    bool seen = false;
};

constexpr int kMaxFaults = 16;
constexpr uint32_t kStaleMs = 3000;

// How long a reading stays valid without an update. Slow parameters (engine
// hours, tank levels) are broadcast far less often than rpm or temperatures.
inline uint32_t stale_ms(Param p) {
    switch (p) {
        case Param::Hours: return 60000;
        case Param::FuelLevel:
        case Param::OilLevel:
        case Param::CoolantLevel: return 15000;
        default: return kStaleMs;
    }
}

struct Engine {
    bool present = false;
    uint8_t source_address = 0xFF;  // last source address heard
    Protocol protocol = Protocol::None;
    uint32_t last_rx_ms = 0;
    std::array<Reading, kParamCount> readings{};

    // DM1 active faults
    std::array<Fault, kMaxFaults> faults{};
    uint8_t fault_count = 0;
    Lamps lamps{};
    uint32_t dm1_ms = 0;
    bool dm1_seen = false;

    // NMEA 2000 engine discrete status (PGN 127489)
    uint16_t n2k_status1 = 0;
    uint16_t n2k_status2 = 0;
    uint32_t n2k_status_ms = 0;

    bool has(Param p, uint32_t now_ms) const {
        const Reading& r = readings[static_cast<int>(p)];
        return r.seen && (now_ms - r.updated_ms) < stale_ms(p);
    }
    float get(Param p) const { return readings[static_cast<int>(p)].value; }
    void set(Param p, float v, uint32_t now_ms) {
        Reading& r = readings[static_cast<int>(p)];
        r.value = v;
        r.updated_ms = now_ms;
        r.seen = true;
    }
    bool online(uint32_t now_ms) const { return present && (now_ms - last_rx_ms) < kStaleMs; }
};

constexpr int kMaxEngines = 4;

const char* engine_name(int index, int engine_count);

}  // namespace edm
