// Engine Data Monitor - J1939 and NMEA 2000 decoder.
//
// Feed every received CAN frame to EngineBus::on_frame(). It decodes the
// standard SAE J1939-71 engine broadcast PGNs, J1939 DM1 active fault codes
// (single frame and multi-packet BAM), and NMEA 2000 engine PGNs (single and
// fast-packet). Both protocols run at 250 kbit/s on the same physical bus, so
// one CAN port can read either.
#pragma once

#include <array>
#include <cstdint>

#include "edm/can_frame.h"
#include "edm/engine_data.h"

namespace edm {

// J1939 PGNs
namespace pgn {
constexpr uint32_t EEC2 = 61443;      // load
constexpr uint32_t EEC1 = 61444;      // rpm, torque
constexpr uint32_t TP_CM = 60416;     // transport protocol connection management
constexpr uint32_t TP_DT = 60160;     // transport protocol data transfer
constexpr uint32_t DM1 = 65226;       // active diagnostic trouble codes
constexpr uint32_t HOURS = 65253;     // engine hours
constexpr uint32_t ET1 = 65262;       // engine temperature 1
constexpr uint32_t EFLP1 = 65263;     // engine fluid level / pressure 1
constexpr uint32_t LFE1 = 65266;      // fuel economy (liquid)
constexpr uint32_t IC1 = 65270;       // inlet / exhaust conditions 1
constexpr uint32_t VEP1 = 65271;      // vehicle electrical power 1
constexpr uint32_t TRF1 = 65272;      // transmission fluids 1
constexpr uint32_t DD1 = 65276;       // dash display (fuel level)
// NMEA 2000 PGNs
constexpr uint32_t N2K_ENGINE_RAPID = 127488;
constexpr uint32_t N2K_ENGINE_DYNAMIC = 127489;
constexpr uint32_t N2K_TRANSMISSION = 127493;
constexpr uint32_t N2K_FLUID_LEVEL = 127505;
}  // namespace pgn

struct BusStats {
    uint32_t frames = 0;
    uint32_t j1939_frames = 0;
    uint32_t n2k_frames = 0;
    uint32_t last_rx_ms = 0;
};

class EngineBus {
public:
    EngineBus();

    void on_frame(const CanFrame& f, uint32_t now_ms);

    // Engines are numbered in the order they appear: J1939 source address
    // 0 -> engine 0 (port / single), 1 -> engine 1 (starboard). NMEA 2000
    // engine instance 0 -> engine 0, 1 -> engine 1, and so on.
    int engine_count() const;
    Engine& engine(int i) { return engines_[i]; }
    const Engine& engine(int i) const { return engines_[i]; }
    const BusStats& stats() const { return stats_; }
    bool bus_online(uint32_t now_ms) const { return stats_.frames > 0 && (now_ms - stats_.last_rx_ms) < kStaleMs; }

    void reset();

private:
    Engine* engine_for_j1939_source(uint8_t sa, uint32_t now_ms);
    Engine* engine_for_instance(uint8_t instance, uint8_t sa, uint32_t now_ms);

    void decode_j1939(const J1939Id& id, const uint8_t* d, uint8_t len, uint32_t now_ms);
    void decode_dm1(uint8_t sa, const uint8_t* d, uint16_t len, uint32_t now_ms);
    void decode_tp(const J1939Id& id, const uint8_t* d, uint8_t len, uint32_t now_ms);
    void decode_n2k(const J1939Id& id, const uint8_t* d, uint16_t len, uint32_t now_ms);
    bool fast_packet(const J1939Id& id, const uint8_t* d, uint8_t len, const uint8_t** out, uint16_t* out_len);

    std::array<Engine, kMaxEngines> engines_{};
    BusStats stats_{};

    // J1939 BAM reassembly, one slot per source address in use.
    struct Bam {
        bool active = false;
        uint8_t source = 0;
        uint32_t pgn = 0;
        uint16_t size = 0;
        uint8_t packets = 0;
        uint8_t next_seq = 1;
        uint32_t started_ms = 0;
        uint8_t buf[256 + 8]{};
    };
    std::array<Bam, 4> bam_{};

    // NMEA 2000 fast-packet reassembly.
    struct FastPacket {
        bool active = false;
        uint8_t source = 0;
        uint32_t pgn = 0;
        uint8_t seq = 0;
        uint8_t next_frame = 0;
        uint16_t size = 0;
        uint16_t got = 0;
        uint8_t buf[223]{};
    };
    std::array<FastPacket, 8> fp_{};
};

}  // namespace edm
