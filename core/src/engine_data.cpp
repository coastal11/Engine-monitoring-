#include "edm/engine_data.h"

namespace edm {

static const ParamInfo kParams[kParamCount] = {
    {"Engine Speed", "RPM", Unit::Rpm, 0, 4000},
    {"Engine Load", "Load", Unit::Percent, 0, 100},
    {"Engine Torque", "Torque", Unit::Percent, 0, 100},
    {"Coolant Temperature", "Coolant", Unit::TempC, 0, 120},
    {"Coolant Pressure", "Cool Press", Unit::PressKPa, 0, 250},
    {"Coolant Level", "Cool Level", Unit::Percent, 0, 100},
    {"Oil Pressure", "Oil Press", Unit::PressKPa, 0, 700},
    {"Oil Temperature", "Oil Temp", Unit::TempC, 0, 150},
    {"Oil Level", "Oil Level", Unit::Percent, 0, 100},
    {"Fuel Pressure", "Fuel Press", Unit::PressKPa, 0, 1000},
    {"Fuel Temperature", "Fuel Temp", Unit::TempC, 0, 100},
    {"Fuel Rate", "Fuel Rate", Unit::LitresPerHour, 0, 200},
    {"Fuel Level", "Fuel Level", Unit::Percent, 0, 100},
    {"Boost Pressure", "Boost", Unit::PressKPa, 0, 300},
    {"Intake Manifold Temp", "Intake", Unit::TempC, 0, 100},
    {"Exhaust Gas Temp", "EGT", Unit::TempC, 0, 800},
    {"Battery Voltage", "Battery", Unit::Volts, 8, 32},
    {"Charging Voltage", "Alternator", Unit::Volts, 8, 32},
    {"Engine Hours", "Hours", Unit::Hours, 0, 100000},
    {"Gearbox Oil Pressure", "Gbx Press", Unit::PressKPa, 0, 3000},
    {"Gearbox Oil Temp", "Gbx Temp", Unit::TempC, 0, 120},
};

const ParamInfo& param_info(Param p) { return kParams[static_cast<int>(p)]; }

const char* engine_name(int index, int engine_count) {
    if (engine_count <= 1) return "Engine";
    if (engine_count == 2) return index == 0 ? "Port" : "Starboard";
    static const char* names[kMaxEngines] = {"Engine 1", "Engine 2", "Engine 3", "Engine 4"};
    return (index >= 0 && index < kMaxEngines) ? names[index] : "Engine";
}

}  // namespace edm
