// Engine Data Monitor - engine simulator.
//
// Produces realistic J1939 or NMEA 2000 CAN frames for one or two engines,
// following a repeating 2-minute run: start and idle, warm up, cruise, an
// overheat with active fault codes, and cool down. Used for the showroom demo
// mode, the PC simulator and the unit tests.
#pragma once

#include <cstdint>

#include "edm/can_frame.h"

namespace edm {

enum class SimProtocol : uint8_t { J1939, Nmea2000 };

struct SimState {
    float rpm, load, coolant_c, oil_kpa, oil_c, boost_kpa, intake_c, egt_c, fuel_lph, battery_v, hours;
    float gearbox_kpa, gearbox_c, fuel_level;
    bool overheat_fault;
    bool water_in_fuel;
};

class EngineSimulator {
public:
    using Sink = void (*)(const CanFrame& f, void* ctx);

    EngineSimulator(SimProtocol proto = SimProtocol::J1939, int engines = 2) : proto_(proto), engines_(engines) {}

    void set_protocol(SimProtocol p) { proto_ = p; }
    void set_engines(int n) { engines_ = n < 1 ? 1 : (n > 2 ? 2 : n); }

    // Emit all frames due up to now_ms.
    void poll(uint32_t now_ms, Sink sink, void* ctx);

    // State of engine `index` at time t (deterministic).
    static SimState state_at(int index, uint32_t t_ms);

private:
    void emit_j1939(int engine, const SimState& s, uint32_t slot, Sink sink, void* ctx);
    void emit_n2k(int engine, const SimState& s, uint32_t slot, Sink sink, void* ctx);

    SimProtocol proto_;
    int engines_;
    uint32_t next_ms_ = 0;
    uint32_t slot_ = 0;   // 100 ms slots since start
    uint8_t fp_seq_ = 0;
};

}  // namespace edm
