// Engine Data Monitor - plain-English text for J1939 SPN / FMI codes and
// NMEA 2000 engine discrete status warnings.
#pragma once

#include <cstdint>

namespace edm {

// Standard SAE J1939 SPN name, or a generic description for unknown /
// manufacturer-specific SPNs. Never returns null.
const char* spn_name(uint32_t spn);

// Short plain-English failure mode, e.g. "Too low - severe".
const char* fmi_text(uint8_t fmi);

// True if the SPN is in the manufacturer-proprietary range.
bool spn_is_proprietary(uint32_t spn);

// NMEA 2000 PGN 127489 discrete status bit text. Returns null for unused bits.
const char* n2k_status1_text(int bit);
const char* n2k_status2_text(int bit);

}  // namespace edm
