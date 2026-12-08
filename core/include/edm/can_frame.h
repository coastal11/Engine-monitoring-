// Engine Data Monitor - CAN frame and J1939/NMEA 2000 identifier helpers.
#pragma once

#include <cstdint>
#include <cstring>

namespace edm {

struct CanFrame {
    uint32_t id = 0;       // 29-bit identifier (extended frames only are used by J1939/N2K)
    uint8_t len = 0;       // 0..8
    bool extended = true;
    uint8_t data[8] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
};

// Fields decoded from a 29-bit J1939 / NMEA 2000 identifier (same layout for both).
struct J1939Id {
    uint8_t priority;  // 0..7
    uint32_t pgn;      // parameter group number (destination removed for PDU1)
    uint8_t dest;      // destination address (0xFF = global, PDU2 is always global)
    uint8_t source;    // source address
};

inline J1939Id decode_id(uint32_t id) {
    J1939Id r{};
    r.priority = static_cast<uint8_t>((id >> 26) & 0x7);
    r.source = static_cast<uint8_t>(id & 0xFF);
    uint32_t pgn = (id >> 8) & 0x3FFFF;
    uint8_t pf = static_cast<uint8_t>((pgn >> 8) & 0xFF);
    if (pf < 240) {  // PDU1: PS is a destination address
        r.dest = static_cast<uint8_t>(pgn & 0xFF);
        pgn &= 0x3FF00;
    } else {
        r.dest = 0xFF;
    }
    r.pgn = pgn;
    return r;
}

inline uint32_t encode_id(uint8_t priority, uint32_t pgn, uint8_t source, uint8_t dest = 0xFF) {
    uint8_t pf = static_cast<uint8_t>((pgn >> 8) & 0xFF);
    uint32_t p = pgn & 0x3FFFF;
    if (pf < 240) p = (p & 0x3FF00) | dest;
    return (static_cast<uint32_t>(priority & 7) << 26) | (p << 8) | source;
}

// Little-endian readers.
inline uint16_t rd_u16(const uint8_t* d) { return static_cast<uint16_t>(d[0] | (d[1] << 8)); }
inline uint32_t rd_u32(const uint8_t* d) {
    return static_cast<uint32_t>(d[0]) | (static_cast<uint32_t>(d[1]) << 8) |
           (static_cast<uint32_t>(d[2]) << 16) | (static_cast<uint32_t>(d[3]) << 24);
}
inline void wr_u16(uint8_t* d, uint16_t v) { d[0] = v & 0xFF; d[1] = v >> 8; }
inline void wr_u32(uint8_t* d, uint32_t v) {
    d[0] = v & 0xFF; d[1] = (v >> 8) & 0xFF; d[2] = (v >> 16) & 0xFF; d[3] = (v >> 24) & 0xFF;
}

}  // namespace edm
