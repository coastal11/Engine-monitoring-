// Unit tests for the Engine Data Monitor core (host build).
#include <cmath>
#include <cstdio>
#include <cstring>

#include "edm/alarms.h"
#include "edm/decoder.h"
#include "edm/fault_text.h"
#include "edm/simulator.h"

using namespace edm;

static int g_fail = 0, g_pass = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (cond) { g_pass++; }                                                  \
        else { g_fail++; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } \
    } while (0)
#define NEAR(a, b, tol) CHECK(std::fabs((a) - (b)) <= (tol))

static CanFrame frame(uint32_t id, std::initializer_list<uint8_t> bytes) {
    CanFrame f;
    f.id = id;
    f.len = 0;
    for (uint8_t b : bytes) f.data[f.len++] = b;
    return f;
}

static void test_ids() {
    // EEC1 from engine #1: 0x0CF00400
    J1939Id id = decode_id(0x0CF00400);
    CHECK(id.priority == 3);
    CHECK(id.pgn == 61444);
    CHECK(id.source == 0);
    CHECK(id.dest == 0xFF);
    CHECK(encode_id(3, 61444, 0) == 0x0CF00400u);
    // TP.CM (PDU1) to global: 0x1CECFF00
    id = decode_id(0x1CECFF00);
    CHECK(id.pgn == 60416);
    CHECK(id.dest == 0xFF);
    CHECK(encode_id(7, 60416, 0, 0xFF) == 0x1CECFF00u);
    // NMEA 2000 127488 from SA 0x10, priority 2
    id = decode_id(encode_id(2, 127488, 0x10));
    CHECK(id.pgn == 127488);
    CHECK(id.source == 0x10);
}

static void test_j1939_params() {
    EngineBus bus;
    // EEC1: rpm 1500 -> 12000 = 0x2EE0, torque byte 3 = 125+40
    bus.on_frame(frame(0x0CF00400, {0xF0, 0x7D, 165, 0xE0, 0x2E, 0xFF, 0xFF, 0xFF}), 100);
    // ET1: coolant 85C -> 125, fuel 40C -> 80, oil 95C -> (95+273)/0.03125 = 11776 = 0x2E00
    bus.on_frame(frame(0x18FEEE00, {125, 80, 0x00, 0x2E, 0xFF, 0xFF, 0xFF, 0xFF}), 100);
    // EFL/P1: oil pressure 400 kPa -> 100, coolant level 100% -> 250
    bus.on_frame(frame(0x18FEEF00, {0xFF, 0xFF, 0xFF, 100, 0xFF, 0xFF, 0xFF, 250}), 100);
    // VEP1: battery 13.8 V -> 276 = 0x0114
    bus.on_frame(frame(0x18FEF700, {0xFF, 0xFF, 0xFF, 0xFF, 0x14, 0x01, 0xFF, 0xFF}), 100);
    // HOURS: 1234.5 h -> 24690 = 0x6072
    bus.on_frame(frame(0x18FEE500, {0x72, 0x60, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF}), 100);
    // IC1: boost 150 kPa -> 75, intake 45C -> 85
    bus.on_frame(frame(0x18FEF600, {0xFF, 75, 85, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}), 100);

    CHECK(bus.engine_count() == 1);
    const Engine& e = bus.engine(0);
    NEAR(e.get(Param::Rpm), 1500.0f, 0.01f);
    NEAR(e.get(Param::Torque), 40.0f, 0.01f);
    NEAR(e.get(Param::CoolantTemp), 85.0f, 0.01f);
    NEAR(e.get(Param::FuelTemp), 40.0f, 0.01f);
    NEAR(e.get(Param::OilTemp), 95.0f, 0.01f);
    NEAR(e.get(Param::OilPress), 400.0f, 0.01f);
    NEAR(e.get(Param::CoolantLevel), 100.0f, 0.01f);
    NEAR(e.get(Param::BatteryVolts), 13.8f, 0.01f);
    NEAR(e.get(Param::Hours), 1234.5f, 0.01f);
    NEAR(e.get(Param::Boost), 150.0f, 0.01f);
    NEAR(e.get(Param::IntakeTemp), 45.0f, 0.01f);
    CHECK(e.has(Param::Rpm, 2000));
    CHECK(!e.has(Param::Rpm, 100 + kStaleMs + 1));   // goes stale
    CHECK(!e.has(Param::ExhaustTemp, 100));          // never received (0xFFFF)

    // Second engine (SA 1) shows up as engine index 1.
    bus.on_frame(frame(0x0CF00401, {0xF0, 0x7D, 125, 0x00, 0x19, 0xFF, 0xFF, 0xFF}), 200);
    CHECK(bus.engine_count() == 2);
    NEAR(bus.engine(1).get(Param::Rpm), 800.0f, 0.01f);
}

static void test_dm1_single_and_bam() {
    EngineBus bus;
    // Single DTC: SPN 100 FMI 1, OC 2, amber + red lamp (0x14)
    bus.on_frame(frame(0x18FECA00, {0x14, 0xFF, 100, 0x00, 0x01, 0x02, 0xFF, 0xFF}), 10);
    const Engine& e = bus.engine(0);
    CHECK(e.fault_count == 1);
    CHECK(e.faults[0].spn == 100);
    CHECK(e.faults[0].fmi == 1);
    CHECK(e.faults[0].occurrences == 2);
    CHECK(e.lamps.red == 1);
    CHECK(e.lamps.amber == 1);

    // No faults: SPN 0 FMI 0
    bus.on_frame(frame(0x18FECA00, {0x00, 0xFF, 0, 0, 0, 0, 0xFF, 0xFF}), 20);
    CHECK(bus.engine(0).fault_count == 0);

    // Multi-packet via BAM: 3 DTCs incl. a proprietary SPN 520200 (needs 3 high bits).
    uint8_t payload[14] = {0x04, 0xFF};
    auto put = [&](int i, uint32_t spn, uint8_t fmi, uint8_t oc) {
        uint8_t* p = payload + 2 + i * 4;
        p[0] = spn & 0xFF; p[1] = (spn >> 8) & 0xFF;
        p[2] = static_cast<uint8_t>(((spn >> 16) & 7) << 5 | fmi); p[3] = oc;
    };
    put(0, 110, 16, 1);
    put(1, 97, 15, 4);
    put(2, 520200, 31, 1);
    bus.on_frame(frame(0x1CECFF00, {32, 14, 0, 2, 0xFF, 0xCA, 0xFE, 0x00}), 30);
    bus.on_frame(frame(0x1CEBFF00, {1, payload[0], payload[1], payload[2], payload[3], payload[4], payload[5], payload[6]}), 31);
    bus.on_frame(frame(0x1CEBFF00, {2, payload[7], payload[8], payload[9], payload[10], payload[11], payload[12], payload[13]}), 32);
    CHECK(bus.engine(0).fault_count == 3);
    CHECK(bus.engine(0).faults[0].spn == 110);
    CHECK(bus.engine(0).faults[1].spn == 97);
    CHECK(bus.engine(0).faults[2].spn == 520200);
    CHECK(bus.engine(0).faults[2].fmi == 31);
    CHECK(spn_is_proprietary(520200));

    // Out-of-sequence packet aborts reassembly (faults unchanged).
    bus.on_frame(frame(0x1CECFF00, {32, 10, 0, 2, 0xFF, 0xCA, 0xFE, 0x00}), 40);
    bus.on_frame(frame(0x1CEBFF00, {2, 0, 0, 0, 0, 0, 0, 0}), 41);
    CHECK(bus.engine(0).fault_count == 3);
}

static void test_n2k_fast_packet() {
    EngineBus bus;
    uint8_t p[26];
    std::memset(p, 0xFF, sizeof p);
    p[0] = 1;                                    // instance 1 (starboard)
    wr_u16(p + 1, 3500);                         // oil 350 kPa
    wr_u16(p + 3, static_cast<uint16_t>((90 + 273.15f) * 10));   // oil temp 90C
    wr_u16(p + 5, static_cast<uint16_t>((82 + 273.15f) * 100));  // coolant 82C
    wr_u16(p + 7, 1410);                         // 14.10 V
    wr_u16(p + 9, 255);                          // 25.5 L/h
    wr_u32(p + 11, 3600 * 500);                  // 500 h
    wr_u16(p + 20, 1 << 2);                      // low oil pressure
    wr_u16(p + 22, 0);
    p[24] = 55;

    uint32_t id = encode_id(2, 127489, 0x22);
    int off = 0;
    for (uint8_t fr = 0; off < 26; ++fr) {
        CanFrame f;
        f.id = id;
        f.len = 8;
        f.data[0] = static_cast<uint8_t>(3 << 5 | fr);
        int start = 1;
        if (fr == 0) { f.data[1] = 26; start = 2; }
        for (int k = start; k < 8; ++k) f.data[k] = off < 26 ? p[off++] : 0xFF;
        bus.on_frame(f, 50);
    }
    CHECK(bus.engine_count() == 2);
    const Engine& e = bus.engine(1);
    CHECK(e.protocol == Protocol::Nmea2000);
    NEAR(e.get(Param::OilPress), 350.0f, 0.01f);
    NEAR(e.get(Param::OilTemp), 90.0f, 0.05f);
    NEAR(e.get(Param::CoolantTemp), 82.0f, 0.02f);
    NEAR(e.get(Param::AltVolts), 14.1f, 0.01f);
    NEAR(e.get(Param::FuelRate), 25.5f, 0.01f);
    NEAR(e.get(Param::Hours), 500.0f, 0.01f);
    NEAR(e.get(Param::Load), 55.0f, 0.01f);
    CHECK(e.n2k_status1 == (1 << 2));
    CHECK(!e.has(Param::CoolantPress, 50));   // 0xFFFF = n/a

    // Rapid update: 1800 rpm
    CanFrame r;
    r.id = encode_id(2, 127488, 0x22);
    r.len = 8;
    r.data[0] = 1;
    wr_u16(r.data + 1, 7200);
    wr_u16(r.data + 3, 1200);  // 120 kPa
    bus.on_frame(r, 60);
    NEAR(bus.engine(1).get(Param::Rpm), 1800.0f, 0.01f);
    NEAR(bus.engine(1).get(Param::Boost), 120.0f, 0.01f);
}

struct SimCtx { EngineBus* bus; uint32_t now; int frames; };
static void sink(const CanFrame& f, void* ctx) {
    auto* c = static_cast<SimCtx*>(ctx);
    c->bus->on_frame(f, c->now);
    c->frames++;
}

static void run_sim(SimProtocol proto, EngineBus& bus, uint32_t until_ms) {
    EngineSimulator sim(proto, 2);
    SimCtx ctx{&bus, 0, 0};
    for (uint32_t t = 1; t <= until_ms; t += 20) {
        ctx.now = t;
        sim.poll(t, sink, &ctx);
    }
    CHECK(ctx.frames > 100);
}

static void test_simulator_roundtrip() {
    for (SimProtocol proto : {SimProtocol::J1939, SimProtocol::Nmea2000}) {
        EngineBus bus;
        const uint32_t t = 80000;  // during the overheat
        run_sim(proto, bus, t);
        CHECK(bus.engine_count() == 2);
        SimState s0 = EngineSimulator::state_at(0, t);
        const Engine& e0 = bus.engine(0);
        NEAR(e0.get(Param::Rpm), s0.rpm, 40.0f);
        NEAR(e0.get(Param::CoolantTemp), s0.coolant_c, 2.0f);
        NEAR(e0.get(Param::OilPress), s0.oil_kpa, 6.0f);
        NEAR(e0.get(Param::Hours), s0.hours, 0.1f);
        CHECK(e0.has(Param::TransOilTemp, t));
        CHECK(e0.has(Param::FuelLevel, t));

        Settings st;
        AlarmManager am;
        am.update(bus, st, t);
        CHECK(am.count() >= 2);
        CHECK(am.any_alarm_active());
        CHECK(am.unacknowledged() == am.count());
        am.acknowledge_all();
        CHECK(am.unacknowledged() == 0);
        am.update(bus, st, t);
        CHECK(am.unacknowledged() == 0);  // acks survive re-evaluation

        if (proto == SimProtocol::J1939) {
            CHECK(e0.fault_count == 2);   // overheat + water in fuel via BAM
            CHECK(e0.lamps.red == 1);
            CHECK(bus.engine(1).fault_count == 0);
        } else {
            CHECK(e0.n2k_status1 & (1 << 1));
        }
    }
}

static void test_alarm_reappears_after_clearing() {
    EngineBus bus;
    Settings st;
    AlarmManager am;
    auto coolant = [&](uint8_t raw, uint32_t now) {
        bus.on_frame(frame(0x0CF00400, {0xF0, 0x7D, 125, 0x00, 0x30, 0xFF, 0xFF, 0xFF}), now);
        bus.on_frame(frame(0x18FEEE00, {raw, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}), now);
        bus.on_frame(frame(0x18FEEF00, {0xFF, 0xFF, 0xFF, 100, 0xFF, 0xFF, 0xFF, 0xFF}), now);
    };
    coolant(150, 10);  // 110C
    am.update(bus, st, 10);
    CHECK(am.count() == 1);
    CHECK(am.top_unacknowledged() != nullptr);
    am.acknowledge_all();
    coolant(120, 20);  // 80C - clears
    am.update(bus, st, 20);
    CHECK(am.count() == 0);
    coolant(150, 30);  // back
    am.update(bus, st, 30);
    CHECK(am.unacknowledged() == 1);

    // Data loss raises "No engine data"
    am.update(bus, st, 30 + kStaleMs + 10);
    CHECK(am.count() == 1);
    CHECK(std::strstr(am.item(0).text, "No engine data") != nullptr);
}

static void test_text() {
    CHECK(std::strcmp(spn_name(110), "Coolant Temperature") == 0);
    CHECK(std::strcmp(spn_name(51), "Throttle Valve Position") == 0);
    CHECK(std::strcmp(spn_name(5246), "SCR Inducement (Derate)") == 0);
    CHECK(std::strcmp(spn_name(521000), "Manufacturer-specific code") == 0);
    CHECK(std::strcmp(fmi_text(4), "Voltage low / short to ground") == 0);
    CHECK(std::strcmp(n2k_status1_text(8), "Water In Fuel") == 0);
    NEAR(press_to_display(100.0f, PressUnit::Psi), 14.5f, 0.01f);
    NEAR(temp_to_display(100.0f, TempUnit::F), 212.0f, 0.01f);
}

int main() {
    test_ids();
    test_j1939_params();
    test_dm1_single_and_bam();
    test_n2k_fast_packet();
    test_simulator_roundtrip();
    test_alarm_reappears_after_clearing();
    test_text();
    std::printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
