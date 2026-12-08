// Engine Data Monitor - alarm evaluation and acknowledgement.
#pragma once

#include <cstdint>

#include "edm/decoder.h"
#include "edm/settings.h"

namespace edm {

enum class Severity : uint8_t { Warning, Alarm };

struct AlarmItem {
    uint32_t key = 0;          // stable identity used for acknowledgement
    uint8_t engine = 0;
    Severity severity = Severity::Warning;
    bool acknowledged = false;
    char text[64]{};
    char detail[64]{};
};

constexpr int kMaxAlarms = 32;

class AlarmManager {
public:
    // Re-evaluate all alarm conditions. Call ~2-5 times per second.
    void update(const EngineBus& bus, const Settings& s, uint32_t now_ms);

    int count() const { return count_; }
    const AlarmItem& item(int i) const { return items_[i]; }
    int unacknowledged() const;
    bool any_alarm_active() const;      // any red alarm (acked or not)
    const AlarmItem* top_unacknowledged() const;
    void acknowledge_all();

private:
    void add(uint32_t key, uint8_t engine, Severity sev, const char* text, const char* detail);

    AlarmItem items_[kMaxAlarms];
    int count_ = 0;
    // Keys that have been acknowledged and are still active.
    uint32_t acked_[kMaxAlarms]{};
    int acked_count_ = 0;
};

}  // namespace edm
