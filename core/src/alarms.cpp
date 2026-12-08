#include "edm/alarms.h"

#include <cstdio>
#include <cstring>

#include "edm/fault_text.h"

namespace edm {

float temp_to_display(float c, TempUnit u) { return u == TempUnit::F ? c * 9.0f / 5.0f + 32.0f : c; }

float press_to_display(float kpa, PressUnit u) {
    switch (u) {
        case PressUnit::Bar: return kpa / 100.0f;
        case PressUnit::Psi: return kpa * 0.1450377f;
        default: return kpa;
    }
}

const char* temp_unit_text(TempUnit u) { return u == TempUnit::F ? "°F" : "°C"; }

const char* press_unit_text(PressUnit u) {
    switch (u) {
        case PressUnit::Bar: return "bar";
        case PressUnit::Psi: return "psi";
        default: return "kPa";
    }
}

namespace {
enum Kind : uint32_t {
    kCoolantHigh = 1,
    kCoolantWarn,
    kOilPressLow,
    kBatteryLow,
    kEgtHigh,
    kGearboxHot,
    kNoData,
    kRedLamp,
    kAmberLamp,
    kDtc,
    kN2k1,
    kN2k2,
};
uint32_t make_key(uint32_t kind, uint8_t engine, uint32_t extra = 0) {
    return (kind << 26) ^ (static_cast<uint32_t>(engine) << 24) ^ (extra & 0xFFFFFF);
}
}  // namespace

void AlarmManager::add(uint32_t key, uint8_t engine, Severity sev, const char* text, const char* detail) {
    if (count_ >= kMaxAlarms) return;
    AlarmItem& a = items_[count_++];
    a.key = key;
    a.engine = engine;
    a.severity = sev;
    a.acknowledged = false;
    for (int i = 0; i < acked_count_; ++i)
        if (acked_[i] == key) a.acknowledged = true;
    std::snprintf(a.text, sizeof(a.text), "%s", text);
    std::snprintf(a.detail, sizeof(a.detail), "%s", detail ? detail : "");
}

void AlarmManager::update(const EngineBus& bus, const Settings& s, uint32_t now_ms) {
    count_ = 0;
    const int n = bus.engine_count();
    char buf[64];
    char det[64];
    const char* tu = temp_unit_text(s.temp_unit);

    for (int i = 0; i < n; ++i) {
        const Engine& e = bus.engine(i);
        if (!e.present) continue;
        const uint8_t ei = static_cast<uint8_t>(i);

        if (!e.online(now_ms)) {
            add(make_key(kNoData, ei), ei, Severity::Alarm, "No engine data", "Check CAN cable / ignition");
            continue;
        }

        const bool running = e.has(Param::Rpm, now_ms) && e.get(Param::Rpm) > 400.0f;

        if (e.has(Param::CoolantTemp, now_ms)) {
            float t = e.get(Param::CoolantTemp);
            std::snprintf(det, sizeof(det), "%.0f%s", temp_to_display(t, s.temp_unit), tu);
            if (t >= s.coolant_alarm_c)
                add(make_key(kCoolantHigh, ei), ei, Severity::Alarm, "Coolant temperature HIGH", det);
            else if (t >= s.coolant_warn_c)
                add(make_key(kCoolantWarn, ei), ei, Severity::Warning, "Coolant temperature high", det);
        }
        if (running && e.has(Param::OilPress, now_ms)) {
            float p = e.get(Param::OilPress);
            if (p < s.oil_press_alarm_kpa) {
                std::snprintf(det, sizeof(det), "%.1f %s", press_to_display(p, s.press_unit),
                              press_unit_text(s.press_unit));
                add(make_key(kOilPressLow, ei), ei, Severity::Alarm, "Oil pressure LOW", det);
            }
        }
        if (e.has(Param::BatteryVolts, now_ms)) {
            float v = e.get(Param::BatteryVolts);
            float low = s.system_volts >= 24 ? 24.0f : 12.0f;
            if (running) low = s.system_volts >= 24 ? 26.0f : 13.0f;  // should be charging
            if (v < low) {
                std::snprintf(det, sizeof(det), "%.1f V", v);
                add(make_key(kBatteryLow, ei), ei, Severity::Warning,
                    running ? "Not charging / low voltage" : "Battery voltage low", det);
            }
        }
        if (e.has(Param::ExhaustTemp, now_ms) && e.get(Param::ExhaustTemp) >= s.egt_warn_c) {
            std::snprintf(det, sizeof(det), "%.0f%s", temp_to_display(e.get(Param::ExhaustTemp), s.temp_unit), tu);
            add(make_key(kEgtHigh, ei), ei, Severity::Warning, "Exhaust temperature high", det);
        }
        if (e.has(Param::TransOilTemp, now_ms) && e.get(Param::TransOilTemp) >= s.gearbox_temp_warn_c) {
            std::snprintf(det, sizeof(det), "%.0f%s", temp_to_display(e.get(Param::TransOilTemp), s.temp_unit), tu);
            add(make_key(kGearboxHot, ei), ei, Severity::Warning, "Gearbox oil temperature high", det);
        }

        // J1939 DM1 active codes (valid while DM1 keeps arriving, ~1 s rate).
        if (e.dm1_seen && now_ms - e.dm1_ms < 5000) {
            if (e.lamps.red == 1)
                add(make_key(kRedLamp, ei), ei, Severity::Alarm, "Engine STOP lamp on", "Reported by the engine ECU");
            for (int f = 0; f < e.fault_count; ++f) {
                const Fault& fault = e.faults[f];
                std::snprintf(buf, sizeof(buf), "%s", spn_name(fault.spn));
                std::snprintf(det, sizeof(det), "SPN %lu FMI %u - %s", static_cast<unsigned long>(fault.spn),
                              fault.fmi, fmi_text(fault.fmi));
                Severity sev = (e.lamps.red == 1 || fault.fmi == 0 || fault.fmi == 1) ? Severity::Alarm
                                                                                       : Severity::Warning;
                add(make_key(kDtc, ei, (fault.spn << 5) | fault.fmi), ei, sev, buf, det);
            }
        }

        // NMEA 2000 discrete engine warnings.
        if (now_ms - e.n2k_status_ms < 5000) {
            for (int b = 0; b < 16; ++b) {
                if ((e.n2k_status1 >> b) & 1) {
                    const char* t = n2k_status1_text(b);
                    if (t) add(make_key(kN2k1, ei, b), ei, (b == 1 || b == 2 || b == 15) ? Severity::Alarm : Severity::Warning, t, "NMEA 2000 engine status");
                }
                if ((e.n2k_status2 >> b) & 1) {
                    const char* t = n2k_status2_text(b);
                    if (t) add(make_key(kN2k2, ei, b), ei, (b == 1 || b == 7) ? Severity::Alarm : Severity::Warning, t, "NMEA 2000 engine status");
                }
            }
        }
    }

    // Forget acknowledgements for conditions that have cleared, so the alarm
    // pops up again if it comes back.
    int w = 0;
    for (int i = 0; i < acked_count_; ++i) {
        bool still = false;
        for (int j = 0; j < count_; ++j) if (items_[j].key == acked_[i]) { still = true; break; }
        if (still) acked_[w++] = acked_[i];
    }
    acked_count_ = w;
}

int AlarmManager::unacknowledged() const {
    int n = 0;
    for (int i = 0; i < count_; ++i) if (!items_[i].acknowledged) n++;
    return n;
}

bool AlarmManager::any_alarm_active() const {
    for (int i = 0; i < count_; ++i) if (items_[i].severity == Severity::Alarm) return true;
    return false;
}

const AlarmItem* AlarmManager::top_unacknowledged() const {
    const AlarmItem* best = nullptr;
    for (int i = 0; i < count_; ++i) {
        const AlarmItem& a = items_[i];
        if (a.acknowledged) continue;
        if (!best || (a.severity == Severity::Alarm && best->severity != Severity::Alarm)) best = &a;
    }
    return best;
}

void AlarmManager::acknowledge_all() {
    for (int i = 0; i < count_; ++i) {
        AlarmItem& a = items_[i];
        if (a.acknowledged) continue;
        a.acknowledged = true;
        if (acked_count_ < kMaxAlarms) acked_[acked_count_++] = a.key;
    }
}

}  // namespace edm
