#include "edm/simulator.h"

#include <cmath>

#include "edm/decoder.h"

namespace edm {

namespace {

constexpr uint32_t kCycleMs = 120000;

float smooth(float a, float b, float t) {  // ease between a and b, t in [0,1]
    if (t <= 0) return a;
    if (t >= 1) return b;
    float s = t * t * (3 - 2 * t);
    return a + (b - a) * s;
}

uint16_t clamp16(float v) {
    if (v < 0) return 0;
    if (v > 64255.0f) return 64255;
    return static_cast<uint16_t>(v + 0.5f);
}
uint8_t clamp8(float v) {
    if (v < 0) return 0;
    if (v > 250.0f) return 250;
    return static_cast<uint8_t>(v + 0.5f);
}

}  // namespace

SimState EngineSimulator::state_at(int index, uint32_t t_ms) {
    SimState s{};
    const float t = (t_ms % kCycleMs) / 1000.0f;   // seconds into cycle
    const float wob = std::sin(t * 1.7f + index) * 0.5f + std::sin(t * 0.37f + index * 2) * 0.5f;
    const float side = index == 0 ? 1.0f : 0.97f;

    // RPM profile
    float rpm;
    if (t < 3) rpm = smooth(0, 720, t / 3);
    else if (t < 15) rpm = 720;
    else if (t < 30) rpm = smooth(720, 2350, (t - 15) / 15);
    else if (t < 100) rpm = 2350;
    else if (t < 112) rpm = smooth(2350, 720, (t - 100) / 12);
    else rpm = 720;
    rpm = rpm * side + (rpm > 100 ? wob * 18.0f : 0);
    s.rpm = rpm;

    const float r = rpm / 2350.0f;                 // 0..1 of cruise
    s.load = rpm > 100 ? 8.0f + 62.0f * r * r + wob * 2.0f : 0;
    s.boost_kpa = rpm > 100 ? 5.0f + 175.0f * r * r * r + wob * 3.0f : 0;
    s.fuel_lph = rpm > 100 ? 2.5f + 58.0f * r * r * r + wob : 0;
    s.oil_kpa = rpm > 100 ? 180.0f + 240.0f * r : 0;
    s.egt_c = rpm > 100 ? 160.0f + 330.0f * r * r + wob * 6.0f : 30;
    s.intake_c = 32.0f + 18.0f * r;
    s.battery_v = rpm > 400 ? 14.1f + wob * 0.05f : 12.6f;

    // Coolant warms up; engine 0 overheats between 60 s and 95 s.
    float cool = smooth(28, 82, t / 50.0f);
    bool hot = (index == 0 && t >= 60 && t < 95);
    if (index == 0) {
        if (t >= 60 && t < 85) cool = smooth(82, 104, (t - 60) / 20);
        else if (t >= 85 && t < 105) cool = smooth(104, 84, (t - 85) / 20);
    }
    s.coolant_c = cool + wob * 0.4f;
    s.oil_c = s.coolant_c + 6.0f * r;
    s.overheat_fault = hot && s.coolant_c > 100.0f;
    s.water_in_fuel = (index == 0 && t >= 70 && t < 100);

    s.gearbox_kpa = rpm > 400 ? 1900.0f + 300.0f * r : 0;
    s.gearbox_c = smooth(25, 68, t / 70.0f);
    s.fuel_level = 72.0f - index * 3.0f;
    s.hours = 1843.25f + index * 12.5f + t_ms / 3600000.0f;
    return s;
}

void EngineSimulator::poll(uint32_t now_ms, Sink sink, void* ctx) {
    if (next_ms_ == 0) next_ms_ = now_ms;
    int guard = 0;
    while (static_cast<int32_t>(now_ms - next_ms_) >= 0 && guard++ < 50) {
        for (int e = 0; e < engines_; ++e) {
            SimState s = state_at(e, next_ms_);
            if (proto_ == SimProtocol::J1939) emit_j1939(e, s, slot_, sink, ctx);
            else emit_n2k(e, s, slot_, sink, ctx);
        }
        slot_++;
        next_ms_ += 100;
    }
    if (guard >= 50) next_ms_ = now_ms + 100;  // fell far behind: resync
}

void EngineSimulator::emit_j1939(int engine, const SimState& s, uint32_t slot, Sink sink, void* ctx) {
    const uint8_t sa = static_cast<uint8_t>(engine);  // 0 = engine #1, 1 = engine #2
    CanFrame f;
    f.len = 8;
    auto send = [&](uint8_t prio, uint32_t pgn_) {
        f.id = encode_id(prio, pgn_, sa);
        sink(f, ctx);
        for (auto& b : f.data) b = 0xFF;
    };

    // Every 100 ms: EEC1 (rpm / torque)
    wr_u16(f.data + 3, clamp16(s.rpm / 0.125f));
    f.data[2] = clamp8(s.load + 125.0f);
    send(3, pgn::EEC1);
    // EEC2 (load) 100 ms
    f.data[2] = clamp8(s.load);
    send(3, pgn::EEC2);

    if (slot % 5 == static_cast<uint32_t>(engine)) {  // 500 ms group
        f.data[1] = clamp8(s.boost_kpa / 2.0f);
        f.data[2] = clamp8(s.intake_c + 40.0f);
        wr_u16(f.data + 5, clamp16((s.egt_c + 273.0f) / 0.03125f));
        send(6, pgn::IC1);
        f.data[0] = clamp8(380 / 4.0f);
        f.data[2] = clamp8(85 / 0.4f);
        f.data[3] = clamp8(s.oil_kpa / 4.0f);
        f.data[7] = clamp8(98 / 0.4f);
        send(6, pgn::EFLP1);
        wr_u16(f.data, clamp16(s.fuel_lph / 0.05f));
        send(6, pgn::LFE1);
    }
    if (slot % 10 == static_cast<uint32_t>(engine * 2 + 1)) {  // 1 s group
        f.data[0] = clamp8(s.coolant_c + 40.0f);
        f.data[1] = clamp8(38 + 40.0f);
        wr_u16(f.data + 2, clamp16((s.oil_c + 273.0f) / 0.03125f));
        send(6, pgn::ET1);
        wr_u16(f.data + 2, clamp16(s.battery_v / 0.05f));
        wr_u16(f.data + 4, clamp16((s.battery_v - 0.15f) / 0.05f));
        send(6, pgn::VEP1);
        f.data[1] = clamp8(s.fuel_level / 0.4f);
        send(6, pgn::DD1);

        // Gearbox ECU (SA 3 / 4)
        f.data[3] = clamp8(s.gearbox_kpa / 16.0f);
        wr_u16(f.data + 4, clamp16((s.gearbox_c + 273.0f) / 0.03125f));
        f.id = encode_id(6, pgn::TRF1, static_cast<uint8_t>(3 + engine));
        sink(f, ctx);
        for (auto& b : f.data) b = 0xFF;

        // DM1 active faults
        uint8_t dtc[2][4];
        int n = 0;
        auto put = [&](uint32_t spn, uint8_t fmi, uint8_t oc) {
            dtc[n][0] = spn & 0xFF;
            dtc[n][1] = (spn >> 8) & 0xFF;
            dtc[n][2] = static_cast<uint8_t>(((spn >> 16) & 0x7) << 5 | (fmi & 0x1F));
            dtc[n][3] = oc & 0x7F;
            n++;
        };
        if (s.overheat_fault) put(110, 0, 1);
        if (s.water_in_fuel) put(97, 15, 3);
        uint8_t lamps = 0;
        if (s.overheat_fault) lamps |= 1 << 4;      // red stop
        if (n) lamps |= 1 << 2;                     // amber
        if (n <= 1) {
            f.data[0] = lamps;
            f.data[1] = 0xFF;
            if (n == 1) for (int i = 0; i < 4; ++i) f.data[2 + i] = dtc[0][i];
            else { f.data[2] = 0; f.data[3] = 0; f.data[4] = 0; f.data[5] = 0; }
            send(6, pgn::DM1);
        } else {
            // Multi-packet DM1 via BAM
            uint8_t payload[14];
            payload[0] = lamps;
            payload[1] = 0xFF;
            for (int i = 0; i < n; ++i) for (int k = 0; k < 4; ++k) payload[2 + i * 4 + k] = dtc[i][k];
            const uint16_t size = static_cast<uint16_t>(2 + n * 4);
            const uint8_t packets = static_cast<uint8_t>((size + 6) / 7);
            f.data[0] = 32;
            wr_u16(f.data + 1, size);
            f.data[3] = packets;
            f.data[4] = 0xFF;
            f.data[5] = pgn::DM1 & 0xFF;
            f.data[6] = (pgn::DM1 >> 8) & 0xFF;
            f.data[7] = (pgn::DM1 >> 16) & 0xFF;
            f.id = encode_id(7, pgn::TP_CM, sa, 0xFF);
            sink(f, ctx);
            for (uint8_t p = 0; p < packets; ++p) {
                f.data[0] = static_cast<uint8_t>(p + 1);
                for (int k = 0; k < 7; ++k) {
                    int idx = p * 7 + k;
                    f.data[1 + k] = idx < size ? payload[idx] : 0xFF;
                }
                f.id = encode_id(7, pgn::TP_DT, sa, 0xFF);
                sink(f, ctx);
            }
            for (auto& b : f.data) b = 0xFF;
        }
    }
    if (slot % 50 == static_cast<uint32_t>(engine * 7)) {  // 5 s
        wr_u32(f.data, static_cast<uint32_t>(s.hours / 0.05f));
        send(6, pgn::HOURS);
    }
}

void EngineSimulator::emit_n2k(int engine, const SimState& s, uint32_t slot, Sink sink, void* ctx) {
    const uint8_t sa = static_cast<uint8_t>(0x10 + engine);  // gateway address
    CanFrame f;
    f.len = 8;

    // 127488 Engine Parameters, Rapid Update (100 ms)
    f.data[0] = static_cast<uint8_t>(engine);
    wr_u16(f.data + 1, clamp16(s.rpm / 0.25f));
    wr_u16(f.data + 3, clamp16(s.boost_kpa * 10.0f));
    f.data[5] = 0x7F;
    f.data[6] = 0xFF;
    f.data[7] = 0xFF;
    f.id = encode_id(2, pgn::N2K_ENGINE_RAPID, sa);
    sink(f, ctx);

    if (slot % 5 == static_cast<uint32_t>(engine)) {  // 127489 Engine Dynamic (500 ms), fast-packet
        uint8_t p[26];
        p[0] = static_cast<uint8_t>(engine);
        wr_u16(p + 1, clamp16(s.oil_kpa * 10.0f));
        wr_u16(p + 3, clamp16((s.oil_c + 273.15f) * 10.0f));
        wr_u16(p + 5, clamp16((s.coolant_c + 273.15f) * 100.0f));
        wr_u16(p + 7, static_cast<uint16_t>(static_cast<int16_t>(s.battery_v * 100.0f)));
        wr_u16(p + 9, static_cast<uint16_t>(static_cast<int16_t>(s.fuel_lph * 10.0f)));
        wr_u32(p + 11, static_cast<uint32_t>(s.hours * 3600.0f));
        wr_u16(p + 15, 0xFFFF);
        wr_u16(p + 17, 0xFFFF);
        p[19] = 0xFF;
        uint16_t st1 = 0;
        if (s.overheat_fault) st1 |= 1 << 1;
        if (s.water_in_fuel) st1 |= 1 << 8;
        wr_u16(p + 20, st1);
        wr_u16(p + 22, 0);
        p[24] = static_cast<uint8_t>(static_cast<int8_t>(s.load));
        p[25] = 0x7F;

        const uint8_t seq = static_cast<uint8_t>((fp_seq_++) & 7);
        f.id = encode_id(2, pgn::N2K_ENGINE_DYNAMIC, sa);
        int off = 0;
        for (uint8_t frame = 0; off < 26; ++frame) {
            f.data[0] = static_cast<uint8_t>(seq << 5 | frame);
            int start = 1;
            if (frame == 0) { f.data[1] = 26; start = 2; }
            for (int k = start; k < 8; ++k) f.data[k] = off < 26 ? p[off++] : 0xFF;
            sink(f, ctx);
        }
    }
    if (slot % 10 == static_cast<uint32_t>(engine * 2 + 3)) {  // 127493 Transmission (1 s)
        f.data[0] = static_cast<uint8_t>(engine);
        f.data[1] = s.rpm > 1000 ? 0 : 1;   // forward / neutral
        wr_u16(f.data + 2, clamp16(s.gearbox_kpa * 10.0f));
        wr_u16(f.data + 4, clamp16((s.gearbox_c + 273.15f) * 10.0f));
        f.data[6] = 0;
        f.data[7] = 0xFF;
        f.id = encode_id(3, pgn::N2K_TRANSMISSION, sa);
        sink(f, ctx);
        // 127505 Fluid level (fuel tank, same instance as engine)
        f.data[0] = static_cast<uint8_t>(engine & 0x0F);  // type 0 = fuel
        wr_u16(f.data + 1, static_cast<uint16_t>(s.fuel_level / 0.004f));
        wr_u32(f.data + 3, 8000);  // 800.0 L
        f.data[7] = 0xFF;
        f.id = encode_id(6, pgn::N2K_FLUID_LEVEL, sa);
        sink(f, ctx);
    }
}

}  // namespace edm
