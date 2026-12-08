#include "edm/fault_text.h"

namespace edm {

namespace {

struct SpnEntry {
    uint32_t spn;
    const char* name;
};

// Common SAE J1939-71 SPNs seen on marine and industrial diesels
// (Cummins, Cat, John Deere, Volvo Penta, Scania, MAN, FPT, Yanmar, etc.).
// Sorted by SPN for binary search.
const SpnEntry kSpns[] = {
    {51, "Throttle Valve Position"},
    {52, "Intercooler Temperature"},
    {84, "Vehicle / Shaft Speed"},
    {91, "Throttle / Accelerator Position"},
    {92, "Engine Load"},
    {94, "Fuel Delivery Pressure"},
    {96, "Fuel Level"},
    {97, "Water In Fuel"},
    {98, "Engine Oil Level"},
    {100, "Engine Oil Pressure"},
    {101, "Crankcase Pressure"},
    {102, "Boost Pressure (Intake Manifold)"},
    {103, "Turbocharger Speed"},
    {104, "Turbo Oil Pressure"},
    {105, "Intake Manifold Temperature"},
    {106, "Air Inlet Pressure"},
    {107, "Air Filter Restriction"},
    {108, "Barometric Pressure"},
    {109, "Coolant Pressure"},
    {110, "Coolant Temperature"},
    {111, "Coolant Level"},
    {127, "Gearbox Oil Pressure"},
    {157, "Fuel Rail Pressure"},
    {158, "Key Switch Battery Voltage"},
    {167, "Charging System Voltage"},
    {168, "Battery Voltage"},
    {171, "Ambient Air Temperature"},
    {172, "Air Inlet Temperature"},
    {173, "Exhaust Gas Temperature"},
    {174, "Fuel Temperature"},
    {175, "Engine Oil Temperature"},
    {177, "Gearbox Oil Temperature"},
    {183, "Fuel Rate"},
    {190, "Engine Speed"},
    {247, "Engine Hours"},
    {412, "EGR Temperature"},
    {513, "Engine Torque"},
    {620, "Sensor Supply Voltage (5V)"},
    {627, "ECU Power Supply"},
    {628, "ECU Program Memory"},
    {629, "Engine Controller (ECU)"},
    {630, "ECU Calibration Memory"},
    {636, "Camshaft Position Sensor"},
    {637, "Crankshaft Position Sensor"},
    {639, "J1939 Network #1 (CAN)"},
    {641, "VGT Turbo Actuator"},
    {651, "Injector Cylinder 1"},
    {652, "Injector Cylinder 2"},
    {653, "Injector Cylinder 3"},
    {654, "Injector Cylinder 4"},
    {655, "Injector Cylinder 5"},
    {656, "Injector Cylinder 6"},
    {657, "Injector Cylinder 7"},
    {658, "Injector Cylinder 8"},
    {659, "Injector Cylinder 9"},
    {660, "Injector Cylinder 10"},
    {661, "Injector Cylinder 11"},
    {662, "Injector Cylinder 12"},
    {677, "Starter Motor Relay"},
    {723, "Engine Speed Sensor 2"},
    {729, "Intake Air Heater"},
    {975, "Fan Speed"},
    {1081, "Wait To Start Lamp"},
    {1127, "Turbo Boost Pressure"},
    {1136, "ECU Temperature"},
    {1172, "Turbo Compressor Inlet Temp"},
    {1176, "Turbo Compressor Inlet Pressure"},
    {1180, "Turbo Turbine Inlet Temperature"},
    {1209, "Exhaust Gas Pressure"},
    {1231, "J1939 Network #2 (CAN)"},
    {1235, "J1939 Network #3 (CAN)"},
    {1239, "Fuel Leakage"},
    {1347, "High Pressure Fuel Pump"},
    {1569, "Engine Protection Derate"},
    {1761, "DEF / AdBlue Tank Level"},
    {2659, "EGR Mass Flow"},
    {2791, "EGR Valve Control"},
    {3031, "DEF / AdBlue Tank Temperature"},
    {3216, "NOx Sensor (Inlet)"},
    {3226, "NOx Sensor (Outlet)"},
    {3242, "DPF Inlet Temperature"},
    {3246, "DPF Outlet Temperature"},
    {3251, "DPF Differential Pressure"},
    {3361, "DEF / AdBlue Dosing Unit"},
    {3364, "DEF / AdBlue Quality"},
    {3516, "DEF / AdBlue Concentration"},
    {3563, "Intake Manifold Absolute Pressure"},
    {3719, "DPF Soot Load"},
    {4364, "SCR Conversion Efficiency"},
    {5246, "SCR Inducement (Derate)"},
};

const char* const kFmi[32] = {
    "Too high - severe",                        // 0
    "Too low - severe",                         // 1
    "Erratic / intermittent signal",            // 2
    "Voltage high / short to power",            // 3
    "Voltage low / short to ground",            // 4
    "Open circuit / low current",               // 5
    "Short to ground / high current",           // 6
    "Mechanical fault - not responding",        // 7
    "Abnormal frequency / pulse",               // 8
    "Abnormal update rate (data lost)",         // 9
    "Abnormal rate of change",                  // 10
    "Fault - cause unknown",                    // 11
    "Faulty device or component",               // 12
    "Out of calibration",                       // 13
    "Special instructions - see maker",         // 14
    "High - least severe",                      // 15
    "High - moderately severe",                 // 16
    "Low - least severe",                       // 17
    "Low - moderately severe",                  // 18
    "Network data error",                       // 19
    "Data drifted high",                        // 20
    "Data drifted low",                         // 21
    "Reserved", "Reserved", "Reserved", "Reserved", "Reserved",
    "Reserved", "Reserved", "Reserved", "Reserved",
    "Condition exists",                         // 31
};

const char* const kStatus1[16] = {
    "Check Engine",          "Over Temperature",     "Low Oil Pressure",   "Low Oil Level",
    "Low Fuel Pressure",     "Low System Voltage",   "Low Coolant Level",  "Water Flow",
    "Water In Fuel",         "Charge Indicator",     "Preheat Indicator",  "High Boost Pressure",
    "Rev Limit Exceeded",    "EGR System",           "Throttle Sensor",    "Emergency Stop",
};

const char* const kStatus2[16] = {
    "Warning Level 1",       "Warning Level 2",      "Power Reduction",    "Maintenance Needed",
    "Engine Comm Error",     "Secondary Throttle",   "Neutral Start Protect", "Engine Shutting Down",
    nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
};

}  // namespace

bool spn_is_proprietary(uint32_t spn) { return spn >= 520192 && spn <= 524287; }

const char* spn_name(uint32_t spn) {
    int lo = 0, hi = static_cast<int>(sizeof(kSpns) / sizeof(kSpns[0])) - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (kSpns[mid].spn == spn) return kSpns[mid].name;
        if (kSpns[mid].spn < spn) lo = mid + 1; else hi = mid - 1;
    }
    if (spn_is_proprietary(spn)) return "Manufacturer-specific code";
    return "Unlisted code - see engine manual";
}

const char* fmi_text(uint8_t fmi) { return fmi < 32 ? kFmi[fmi] : "Unknown"; }

const char* n2k_status1_text(int bit) { return (bit >= 0 && bit < 16) ? kStatus1[bit] : nullptr; }
const char* n2k_status2_text(int bit) { return (bit >= 0 && bit < 16) ? kStatus2[bit] : nullptr; }

}  // namespace edm
