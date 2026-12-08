#include "edm/decoder.h"

#include <cstring>

namespace edm {

namespace {

// J1939 "not available" / "error" ranges (SAE J1939-71 section 5.1.4).
inline bool ok8(uint8_t v) { return v < 0xFB; }
inline bool ok16(uint16_t v) { return v < 0xFB00; }
inline bool ok32(uint32_t v) { return v < 0xFB000000u; }

// NMEA 2000 "not available" / "out of range" / reserved values.
inline bool n2k_u16(uint16_t v) { return v < 0xFFFD; }
inline bool n2k_i16(int16_t v) { return v < 0x7FFD; }
inline bool n2k_u32(uint32_t v) { return v < 0xFFFFFFFDu; }
inline bool n2k_i8(int8_t v) { return v < 0x7D; }

constexpr float kKelvin = 273.15f;

}  // namespace

EngineBus::EngineBus() { reset(); }

void EngineBus::reset() {
    engines_ = {};
    stats_ = {};
    bam_ = {};
    fp_ = {};
}

int EngineBus::engine_count() const {
    int n = 0;
    for (int i = 0; i < kMaxEngines; ++i)
        if (engines_[i].present) n = i + 1;
    return n;
}

Engine* EngineBus::engine_for_j1939_source(uint8_t sa, uint32_t now_ms) {
    // J1939-81 preferred addresses: 0 = Engine #1, 1 = Engine #2.
    // Marine gateways and some ECUs use other addresses; map those onto the
    // first free slot so they still show up.
    int idx;
    if (sa < kMaxEngines) {
        idx = sa;
    } else {
        idx = -1;
        for (int i = 0; i < kMaxEngines; ++i) {
            if (engines_[i].present && engines_[i].source_address == sa) { idx = i; break; }
        }
        if (idx < 0) {
            for (int i = 0; i < kMaxEngines; ++i) {
                if (!engines_[i].present) { idx = i; break; }
            }
        }
        if (idx < 0) return nullptr;
    }
    Engine& e = engines_[idx];
    e.present = true;
    e.source_address = sa;
    e.protocol = Protocol::J1939;
    e.last_rx_ms = now_ms;
    return &e;
}

Engine* EngineBus::engine_for_instance(uint8_t instance, uint8_t sa, uint32_t now_ms) {
    if (instance >= kMaxEngines) return nullptr;
    Engine& e = engines_[instance];
    e.present = true;
    e.source_address = sa;
    e.protocol = Protocol::Nmea2000;
    e.last_rx_ms = now_ms;
    return &e;
}

void EngineBus::on_frame(const CanFrame& f, uint32_t now_ms) {
    if (!f.extended || f.len == 0 || f.len > 8) return;
    stats_.frames++;
    stats_.last_rx_ms = now_ms;
    J1939Id id = decode_id(f.id);

    if (id.pgn >= 126208) {  // NMEA 2000 range (fast-packet and single-frame)
        stats_.n2k_frames++;
        if (id.pgn == pgn::N2K_ENGINE_DYNAMIC) {
            const uint8_t* payload;
            uint16_t plen;
            if (fast_packet(id, f.data, f.len, &payload, &plen)) decode_n2k(id, payload, plen, now_ms);
        } else {
            decode_n2k(id, f.data, f.len, now_ms);
        }
        return;
    }
    stats_.j1939_frames++;
    decode_j1939(id, f.data, f.len, now_ms);
}

void EngineBus::decode_j1939(const J1939Id& id, const uint8_t* d, uint8_t len, uint32_t now_ms) {
    if (id.pgn == pgn::TP_CM || id.pgn == pgn::TP_DT) {
        decode_tp(id, d, len, now_ms);
        return;
    }
    if (len < 8) return;

    switch (id.pgn) {
        case pgn::EEC1: {
            Engine* e = engine_for_j1939_source(id.source, now_ms);
            if (!e) return;
            uint16_t rpm = rd_u16(d + 3);
            if (ok16(rpm)) e->set(Param::Rpm, rpm * 0.125f, now_ms);
            if (ok8(d[2])) e->set(Param::Torque, static_cast<float>(d[2]) - 125.0f, now_ms);
            break;
        }
        case pgn::EEC2: {
            Engine* e = engine_for_j1939_source(id.source, now_ms);
            if (!e) return;
            if (ok8(d[2])) e->set(Param::Load, static_cast<float>(d[2]), now_ms);
            break;
        }
        case pgn::ET1: {
            Engine* e = engine_for_j1939_source(id.source, now_ms);
            if (!e) return;
            if (ok8(d[0])) e->set(Param::CoolantTemp, d[0] - 40.0f, now_ms);
            if (ok8(d[1])) e->set(Param::FuelTemp, d[1] - 40.0f, now_ms);
            uint16_t oil = rd_u16(d + 2);
            if (ok16(oil)) e->set(Param::OilTemp, oil * 0.03125f - 273.0f, now_ms);
            break;
        }
        case pgn::EFLP1: {
            Engine* e = engine_for_j1939_source(id.source, now_ms);
            if (!e) return;
            if (ok8(d[0])) e->set(Param::FuelPress, d[0] * 4.0f, now_ms);
            if (ok8(d[2])) e->set(Param::OilLevel, d[2] * 0.4f, now_ms);
            if (ok8(d[3])) e->set(Param::OilPress, d[3] * 4.0f, now_ms);
            if (ok8(d[6])) e->set(Param::CoolantPress, d[6] * 2.0f, now_ms);
            if (ok8(d[7])) e->set(Param::CoolantLevel, d[7] * 0.4f, now_ms);
            break;
        }
        case pgn::LFE1: {
            Engine* e = engine_for_j1939_source(id.source, now_ms);
            if (!e) return;
            uint16_t rate = rd_u16(d);
            if (ok16(rate)) e->set(Param::FuelRate, rate * 0.05f, now_ms);
            break;
        }
        case pgn::IC1: {
            Engine* e = engine_for_j1939_source(id.source, now_ms);
            if (!e) return;
            if (ok8(d[1])) e->set(Param::Boost, d[1] * 2.0f, now_ms);
            if (ok8(d[2])) e->set(Param::IntakeTemp, d[2] - 40.0f, now_ms);
            uint16_t egt = rd_u16(d + 5);
            if (ok16(egt)) e->set(Param::ExhaustTemp, egt * 0.03125f - 273.0f, now_ms);
            break;
        }
        case pgn::VEP1: {
            Engine* e = engine_for_j1939_source(id.source, now_ms);
            if (!e) return;
            uint16_t chg = rd_u16(d + 2);
            uint16_t bat = rd_u16(d + 4);
            if (ok16(chg)) e->set(Param::AltVolts, chg * 0.05f, now_ms);
            if (ok16(bat)) e->set(Param::BatteryVolts, bat * 0.05f, now_ms);
            break;
        }
        case pgn::HOURS: {
            Engine* e = engine_for_j1939_source(id.source, now_ms);
            if (!e) return;
            uint32_t h = rd_u32(d);
            if (ok32(h)) e->set(Param::Hours, h * 0.05f, now_ms);
            break;
        }
        case pgn::TRF1: {
            // Gearbox ECUs use their own source address (3 = transmission #1).
            // Attach to engine 0 for SA 3, engine 1 for SA 4.
            int idx = (id.source == 3) ? 0 : (id.source == 4) ? 1 : -1;
            Engine* e = (idx >= 0) ? &engines_[idx] : engine_for_j1939_source(id.source, now_ms);
            if (!e) return;
            if (ok8(d[3])) e->set(Param::TransOilPress, d[3] * 16.0f, now_ms);
            uint16_t t = rd_u16(d + 4);
            if (ok16(t)) e->set(Param::TransOilTemp, t * 0.03125f - 273.0f, now_ms);
            break;
        }
        case pgn::DD1: {
            Engine* e = engine_for_j1939_source(id.source, now_ms);
            if (!e) return;
            if (ok8(d[1])) e->set(Param::FuelLevel, d[1] * 0.4f, now_ms);
            break;
        }
        case pgn::DM1:
            decode_dm1(id.source, d, len, now_ms);
            break;
        default:
            break;
    }
}

void EngineBus::decode_dm1(uint8_t sa, const uint8_t* d, uint16_t len, uint32_t now_ms) {
    if (len < 6) return;
    Engine* e = engine_for_j1939_source(sa, now_ms);
    if (!e) return;
    e->lamps.mil = (d[0] >> 6) & 3;
    e->lamps.red = (d[0] >> 4) & 3;
    e->lamps.amber = (d[0] >> 2) & 3;
    e->lamps.protect = d[0] & 3;
    e->fault_count = 0;
    for (uint16_t off = 2; off + 4 <= len && e->fault_count < kMaxFaults; off += 4) {
        const uint8_t* p = d + off;
        uint32_t spn = p[0] | (p[1] << 8) | ((static_cast<uint32_t>(p[2]) >> 5) << 16);
        uint8_t fmi = p[2] & 0x1F;
        uint8_t oc = p[3] & 0x7F;
        // "No active faults" is sent as SPN 0 / FMI 0, and padding is 0xFF.
        if (spn == 0 || spn == 0x7FFFF) continue;
        Fault& f = e->faults[e->fault_count++];
        f.spn = spn;
        f.fmi = fmi;
        f.occurrences = (oc == 0x7F) ? 0 : oc;
    }
    e->dm1_ms = now_ms;
    e->dm1_seen = true;
}

void EngineBus::decode_tp(const J1939Id& id, const uint8_t* d, uint8_t len, uint32_t now_ms) {
    if (len < 8) return;
    if (id.pgn == pgn::TP_CM) {
        if (d[0] != 32) return;  // only BAM (broadcast); RTS/CTS is point-to-point
        uint32_t target = d[5] | (d[6] << 8) | (static_cast<uint32_t>(d[7]) << 16);
        uint16_t size = rd_u16(d + 1);
        if (size < 9 || size > 256) return;
        Bam* slot = nullptr;
        for (auto& b : bam_) if (b.active && b.source == id.source) { slot = &b; break; }
        if (!slot) for (auto& b : bam_) if (!b.active) { slot = &b; break; }
        if (!slot) {  // evict oldest
            slot = &bam_[0];
            for (auto& b : bam_) if (b.started_ms < slot->started_ms) slot = &b;
        }
        slot->active = true;
        slot->source = id.source;
        slot->pgn = target;
        slot->size = size;
        slot->packets = d[3];
        slot->next_seq = 1;
        slot->started_ms = now_ms;
        return;
    }
    // TP.DT
    for (auto& b : bam_) {
        if (!b.active || b.source != id.source) continue;
        if (d[0] != b.next_seq || now_ms - b.started_ms > 2000) { b.active = false; return; }
        std::memcpy(b.buf + (b.next_seq - 1) * 7, d + 1, 7);
        if (b.next_seq == b.packets) {
            b.active = false;
            if (b.pgn == pgn::DM1) decode_dm1(b.source, b.buf, b.size, now_ms);
        } else {
            b.next_seq++;
        }
        return;
    }
}

bool EngineBus::fast_packet(const J1939Id& id, const uint8_t* d, uint8_t len, const uint8_t** out,
                            uint16_t* out_len) {
    if (len < 2) return false;
    uint8_t seq = d[0] >> 5;
    uint8_t frame = d[0] & 0x1F;
    FastPacket* slot = nullptr;
    for (auto& s : fp_) if (s.active && s.source == id.source && s.pgn == id.pgn) { slot = &s; break; }

    if (frame == 0) {
        if (!slot) for (auto& s : fp_) if (!s.active) { slot = &s; break; }
        if (!slot) slot = &fp_[0];
        slot->active = true;
        slot->source = id.source;
        slot->pgn = id.pgn;
        slot->seq = seq;
        slot->size = d[1] > sizeof(slot->buf) ? sizeof(slot->buf) : d[1];
        slot->got = 0;
        slot->next_frame = 1;
        uint16_t n = static_cast<uint16_t>(len - 2);
        if (n > slot->size) n = slot->size;
        std::memcpy(slot->buf, d + 2, n);
        slot->got = n;
    } else {
        if (!slot || slot->seq != seq || slot->next_frame != frame) {
            if (slot) slot->active = false;
            return false;
        }
        uint16_t n = static_cast<uint16_t>(len - 1);
        if (slot->got + n > slot->size) n = static_cast<uint16_t>(slot->size - slot->got);
        std::memcpy(slot->buf + slot->got, d + 1, n);
        slot->got = static_cast<uint16_t>(slot->got + n);
        slot->next_frame++;
    }
    if (slot->got >= slot->size) {
        slot->active = false;
        *out = slot->buf;
        *out_len = slot->size;
        return true;
    }
    return false;
}

void EngineBus::decode_n2k(const J1939Id& id, const uint8_t* d, uint16_t len, uint32_t now_ms) {
    switch (id.pgn) {
        case pgn::N2K_ENGINE_RAPID: {
            if (len < 8) return;
            Engine* e = engine_for_instance(d[0], id.source, now_ms);
            if (!e) return;
            uint16_t rpm = rd_u16(d + 1);
            uint16_t boost = rd_u16(d + 3);
            if (n2k_u16(rpm)) e->set(Param::Rpm, rpm * 0.25f, now_ms);
            if (n2k_u16(boost)) e->set(Param::Boost, boost * 0.1f, now_ms);  // 100 Pa -> kPa
            break;
        }
        case pgn::N2K_ENGINE_DYNAMIC: {
            if (len < 26) return;
            Engine* e = engine_for_instance(d[0], id.source, now_ms);
            if (!e) return;
            uint16_t oilp = rd_u16(d + 1);
            uint16_t oilt = rd_u16(d + 3);
            uint16_t cool = rd_u16(d + 5);
            int16_t alt = static_cast<int16_t>(rd_u16(d + 7));
            int16_t fuel = static_cast<int16_t>(rd_u16(d + 9));
            uint32_t hours = rd_u32(d + 11);
            uint16_t coolp = rd_u16(d + 15);
            uint16_t fuelp = rd_u16(d + 17);
            int8_t load = static_cast<int8_t>(d[24]);
            int8_t torque = static_cast<int8_t>(d[25]);
            if (n2k_u16(oilp)) e->set(Param::OilPress, oilp * 0.1f, now_ms);
            if (n2k_u16(oilt)) e->set(Param::OilTemp, oilt * 0.1f - kKelvin, now_ms);
            if (n2k_u16(cool)) e->set(Param::CoolantTemp, cool * 0.01f - kKelvin, now_ms);
            if (n2k_i16(alt)) {
                // NMEA 2000 engines report only "alternator potential"; it is
                // what marine gauges show as the engine's battery voltage.
                e->set(Param::AltVolts, alt * 0.01f, now_ms);
                e->set(Param::BatteryVolts, alt * 0.01f, now_ms);
            }
            if (n2k_i16(fuel)) e->set(Param::FuelRate, fuel * 0.1f, now_ms);
            if (n2k_u32(hours)) e->set(Param::Hours, hours / 3600.0f, now_ms);
            if (n2k_u16(coolp)) e->set(Param::CoolantPress, coolp * 0.1f, now_ms);
            if (n2k_u16(fuelp)) e->set(Param::FuelPress, fuelp * 1.0f, now_ms);  // 1000 Pa -> kPa
            if (n2k_i8(load)) e->set(Param::Load, load, now_ms);
            if (n2k_i8(torque)) e->set(Param::Torque, torque, now_ms);
            e->n2k_status1 = rd_u16(d + 20);
            e->n2k_status2 = rd_u16(d + 22);
            if (e->n2k_status1 == 0xFFFF) e->n2k_status1 = 0;
            if (e->n2k_status2 == 0xFFFF) e->n2k_status2 = 0;
            e->n2k_status_ms = now_ms;
            break;
        }
        case pgn::N2K_TRANSMISSION: {
            if (len < 7) return;
            if (d[0] >= kMaxEngines) return;
            Engine& e = engines_[d[0]];
            if (!e.present) return;  // only attach gearbox data to a known engine
            uint16_t p = rd_u16(d + 2);
            uint16_t t = rd_u16(d + 4);
            if (n2k_u16(p)) e.set(Param::TransOilPress, p * 0.1f, now_ms);
            if (n2k_u16(t)) e.set(Param::TransOilTemp, t * 0.1f - kKelvin, now_ms);
            break;
        }
        case pgn::N2K_FLUID_LEVEL: {
            if (len < 3) return;
            uint8_t instance = d[0] & 0x0F;
            uint8_t type = d[0] >> 4;
            if (type != 0 || instance >= kMaxEngines) return;  // 0 = fuel
            Engine& e = engines_[instance];
            if (!e.present) return;
            int16_t lvl = static_cast<int16_t>(rd_u16(d + 1));
            if (n2k_i16(lvl)) e.set(Param::FuelLevel, lvl * 0.004f, now_ms);
            break;
        }
        default:
            break;
    }
}

}  // namespace edm
