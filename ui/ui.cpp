#include "ui.h"

#include <cstdio>
#include <cstring>

#include "edm/fault_text.h"

using namespace edm;

namespace ui {

namespace {

// ---------------------------------------------------------------- theme ----
const lv_color_t kBg = lv_color_hex(0x05080C);
const lv_color_t kPanel = lv_color_hex(0x121A23);
const lv_color_t kPanelHi = lv_color_hex(0x1C2733);
const lv_color_t kText = lv_color_hex(0xFFFFFF);
const lv_color_t kDim = lv_color_hex(0x8C9AA8);
const lv_color_t kAccent = lv_color_hex(0x22C3EE);
const lv_color_t kOk = lv_color_hex(0x2ED573);
const lv_color_t kWarn = lv_color_hex(0xFFB020);
const lv_color_t kAlarm = lv_color_hex(0xFF3B30);

enum class Level { None, Ok, Warn, Alarm };
lv_color_t level_color(Level l) {
    switch (l) {
        case Level::Ok: return kOk;
        case Level::Warn: return kWarn;
        case Level::Alarm: return kAlarm;
        default: return kAccent;
    }
}

// ---------------------------------------------------------------- state ----
struct Tile {
    lv_obj_t* box;
    lv_obj_t* value;
    lv_obj_t* unit;
    lv_obj_t* bar;
    Param param;
};

constexpr int kTwinRows = 7;
const Param kTwinParams[kTwinRows] = {Param::Rpm,          Param::CoolantTemp, Param::OilPress, Param::Boost,
                                      Param::BatteryVolts, Param::Load,        Param::FuelRate};

const Param kDataOrder[] = {
    Param::Rpm,        Param::Load,          Param::Torque,       Param::CoolantTemp, Param::CoolantPress,
    Param::CoolantLevel, Param::OilPress,    Param::OilTemp,      Param::OilLevel,    Param::FuelPress,
    Param::FuelTemp,   Param::FuelRate,      Param::FuelLevel,    Param::Boost,       Param::IntakeTemp,
    Param::ExhaustTemp, Param::BatteryVolts, Param::AltVolts,     Param::TransOilPress, Param::TransOilTemp,
    Param::Hours,
};
constexpr int kDataRows = sizeof(kDataOrder) / sizeof(kDataOrder[0]);

struct Ui {
    EngineBus* bus = nullptr;
    AlarmManager* alarms = nullptr;
    Settings* settings = nullptr;
    Callbacks cb;
    uint32_t now = 0;
    int selected = 0;   // engine index, -1 = both
    Page page = Page::Gauges;

    // top bar
    lv_obj_t* engine_sel = nullptr;
    lv_obj_t* title = nullptr;
    lv_obj_t* status_dot = nullptr;
    lv_obj_t* status = nullptr;
    // pages
    lv_obj_t* pages[4]{};
    lv_obj_t* nav_btn[4]{};
    lv_obj_t* fault_badge = nullptr;
    // gauges (single)
    lv_obj_t* single = nullptr;
    lv_obj_t* rpm_arc = nullptr;
    lv_obj_t* rpm_scale = nullptr;
    lv_obj_t* rpm_value = nullptr;
    lv_obj_t* rpm_sub = nullptr;
    lv_obj_t* foot_hours = nullptr;
    lv_obj_t* foot_fuel = nullptr;
    lv_obj_t* foot_lamps = nullptr;
    Tile tiles[4]{};
    // gauges (twin)
    lv_obj_t* twin = nullptr;
    lv_obj_t* twin_val[kTwinRows][2]{};
    lv_obj_t* twin_head[2]{};
    // data
    lv_obj_t* table = nullptr;
    // faults
    lv_obj_t* fault_list = nullptr;
    lv_obj_t* lamp_lbl[4]{};
    uint32_t fault_sig = 0xFFFFFFFF;
    // settings
    lv_obj_t* set_btnm[6]{};
    lv_obj_t* demo_sw = nullptr;
    lv_obj_t* thresh_lbl[3]{};
    lv_obj_t* about = nullptr;
    // alarm popup
    lv_obj_t* popup = nullptr;
    lv_obj_t* popup_title = nullptr;
    lv_obj_t* popup_detail = nullptr;
    lv_obj_t* popup_engine = nullptr;
    int engine_count_shown = -1;
};

Ui g;

// -------------------------------------------------------------- helpers ----
void style_panel(lv_obj_t* o, lv_color_t c = kPanel) {
    lv_obj_set_style_bg_color(o, c, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_radius(o, 10, 0);
    lv_obj_set_style_pad_all(o, 8, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
}

lv_obj_t* label(lv_obj_t* parent, const char* text, const lv_font_t* font, lv_color_t color) {
    lv_obj_t* l = lv_label_create(parent);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    return l;
}

lv_obj_t* plain(lv_obj_t* parent) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_set_style_radius(o, 0, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

const Engine* engine_at(int i) {
    if (i < 0 || i >= g.bus->engine_count()) return nullptr;
    const Engine& e = g.bus->engine(i);
    return e.present ? &e : nullptr;
}

// Formats a value in the user's units. Returns false (and "--") if missing.
bool format(const Engine* e, Param p, char* buf, size_t n, const char** unit) {
    const Settings& s = *g.settings;
    const ParamInfo& info = param_info(p);
    *unit = "";
    switch (info.unit) {
        case Unit::Rpm: *unit = "rpm"; break;
        case Unit::Percent: *unit = "%"; break;
        case Unit::TempC: *unit = temp_unit_text(s.temp_unit); break;
        case Unit::PressKPa: *unit = press_unit_text(s.press_unit); break;
        case Unit::Volts: *unit = "V"; break;
        case Unit::LitresPerHour: *unit = "L/h"; break;
        case Unit::Hours: *unit = "h"; break;
        default: break;
    }
    if (!e || !e->has(p, g.now)) {
        std::snprintf(buf, n, "--");
        return false;
    }
    float v = e->get(p);
    switch (info.unit) {
        case Unit::TempC: std::snprintf(buf, n, "%.0f", temp_to_display(v, s.temp_unit)); break;
        case Unit::PressKPa: {
            float d = press_to_display(v, s.press_unit);
            if (s.press_unit == PressUnit::Bar) std::snprintf(buf, n, "%.1f", d);
            else std::snprintf(buf, n, "%.0f", d);
            break;
        }
        case Unit::Volts:
        case Unit::LitresPerHour: std::snprintf(buf, n, "%.1f", v); break;
        case Unit::Hours: std::snprintf(buf, n, "%.1f", v); break;
        default: std::snprintf(buf, n, "%.0f", v); break;
    }
    return true;
}

Level param_level(const Engine* e, Param p) {
    if (!e || !e->has(p, g.now)) return Level::None;
    const Settings& s = *g.settings;
    float v = e->get(p);
    bool running = e->has(Param::Rpm, g.now) && e->get(Param::Rpm) > 400.0f;
    switch (p) {
        case Param::CoolantTemp:
            return v >= s.coolant_alarm_c ? Level::Alarm : v >= s.coolant_warn_c ? Level::Warn : Level::Ok;
        case Param::OilPress:
            if (!running) return Level::None;
            return v < s.oil_press_alarm_kpa ? Level::Alarm : Level::Ok;
        case Param::BatteryVolts: {
            float low = s.system_volts >= 24 ? (running ? 26.0f : 24.0f) : (running ? 13.0f : 12.0f);
            return v < low ? Level::Warn : Level::Ok;
        }
        case Param::ExhaustTemp: return v >= s.egt_warn_c ? Level::Warn : Level::Ok;
        case Param::TransOilTemp: return v >= s.gearbox_temp_warn_c ? Level::Warn : Level::Ok;
        default: return Level::None;
    }
}

float rpm_max() {
    float m = g.settings->rpm_max;
    return m > 0 ? m : param_info(Param::Rpm).max;
}

void notify_settings() {
    if (g.cb.settings_changed) g.cb.settings_changed(*g.settings, g.cb.ctx);
}

// --------------------------------------------------------------- top bar ---
const char* kPageTitles[4] = {"GAUGES", "ENGINE DATA", "FAULTS & ALARMS", "SETTINGS"};

void engine_sel_cb(lv_event_t* e) {
    lv_obj_t* m = static_cast<lv_obj_t*>(lv_event_get_target(e));
    uint32_t id = lv_buttonmatrix_get_selected_button(m);
    int n = g.bus->engine_count();
    if (n >= 2 && id == static_cast<uint32_t>(n)) select_engine(-1);
    else select_engine(static_cast<int>(id));
}

const char* g_sel_map[kMaxEngines + 2];
char g_sel_names[kMaxEngines][16];

void rebuild_engine_selector(int n) {
    if (n <= 1) {
        lv_obj_add_flag(g.engine_sel, LV_OBJ_FLAG_HIDDEN);
        if (g.selected != 0) select_engine(0);
        return;
    }
    int k = 0;
    for (int i = 0; i < n; ++i) {
        const char* nm = engine_name(i, n);
        if (n == 2) nm = i == 0 ? "PORT" : "STBD";
        std::snprintf(g_sel_names[i], sizeof g_sel_names[i], "%s", nm);
        g_sel_map[k++] = g_sel_names[i];
    }
    g_sel_map[k++] = "BOTH";
    g_sel_map[k] = "";
    lv_buttonmatrix_set_map(g.engine_sel, g_sel_map);
    lv_buttonmatrix_set_button_ctrl_all(g.engine_sel, LV_BUTTONMATRIX_CTRL_CHECKABLE);
    lv_buttonmatrix_set_one_checked(g.engine_sel, true);
    lv_obj_set_width(g.engine_sel, 86 * (n + 1));
    lv_obj_remove_flag(g.engine_sel, LV_OBJ_FLAG_HIDDEN);
    if (g.selected >= n) g.selected = 0;
    lv_buttonmatrix_set_button_ctrl(g.engine_sel, g.selected < 0 ? n : g.selected, LV_BUTTONMATRIX_CTRL_CHECKED);
}

void style_btnm(lv_obj_t* m) {
    lv_obj_set_style_bg_opa(m, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(m, 0, 0);
    lv_obj_set_style_pad_all(m, 2, 0);
    lv_obj_set_style_pad_gap(m, 4, 0);
    lv_obj_set_style_bg_color(m, kPanelHi, LV_PART_ITEMS);
    lv_obj_set_style_text_color(m, kDim, LV_PART_ITEMS);
    lv_obj_set_style_text_font(m, &lv_font_montserrat_16, LV_PART_ITEMS);
    lv_obj_set_style_radius(m, 8, LV_PART_ITEMS);
    lv_obj_set_style_shadow_width(m, 0, LV_PART_ITEMS);
    lv_obj_set_style_border_width(m, 0, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(m, kAccent, static_cast<lv_style_selector_t>(LV_PART_ITEMS) | LV_STATE_CHECKED);
    lv_obj_set_style_text_color(m, kBg, static_cast<lv_style_selector_t>(LV_PART_ITEMS) | LV_STATE_CHECKED);
}

void build_top_bar(lv_obj_t* scr) {
    lv_obj_t* bar = plain(scr);
    lv_obj_set_size(bar, LV_PCT(100), 50);
    lv_obj_set_style_bg_color(bar, kPanel, 0);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(bar, 10, 0);
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    g.title = label(bar, "GAUGES", &lv_font_montserrat_20, kText);
    lv_obj_set_width(g.title, 220);

    g.engine_sel = lv_buttonmatrix_create(bar);
    style_btnm(g.engine_sel);
    lv_obj_set_height(g.engine_sel, 42);
    lv_obj_add_event_cb(g.engine_sel, engine_sel_cb, LV_EVENT_VALUE_CHANGED, nullptr);
    lv_obj_add_flag(g.engine_sel, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t* st = plain(bar);
    lv_obj_set_size(st, 220, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(st, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(st, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_gap(st, 8, 0);
    g.status_dot = lv_obj_create(st);
    lv_obj_set_size(g.status_dot, 14, 14);
    lv_obj_set_style_radius(g.status_dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(g.status_dot, 0, 0);
    lv_obj_set_style_bg_color(g.status_dot, kDim, 0);
    g.status = label(st, "NO DATA", &lv_font_montserrat_16, kDim);
}

// ------------------------------------------------------------ bottom nav ---
void nav_cb(lv_event_t* e) { show_page(static_cast<Page>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)))); }

void build_nav(lv_obj_t* scr) {
    lv_obj_t* nav = plain(scr);
    lv_obj_set_size(nav, LV_PCT(100), 58);
    lv_obj_set_style_bg_color(nav, kPanel, 0);
    lv_obj_set_style_bg_opa(nav, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(nav, 6, 0);
    lv_obj_set_style_pad_gap(nav, 6, 0);
    lv_obj_set_flex_flow(nav, LV_FLEX_FLOW_ROW);
    const char* names[4] = {LV_SYMBOL_HOME "  GAUGES", LV_SYMBOL_LIST "  DATA", LV_SYMBOL_WARNING "  FAULTS",
                            LV_SYMBOL_SETTINGS "  SETTINGS"};
    for (int i = 0; i < 4; ++i) {
        lv_obj_t* b = lv_button_create(nav);
        lv_obj_set_flex_grow(b, 1);
        lv_obj_set_height(b, LV_PCT(100));
        lv_obj_set_style_bg_color(b, kPanelHi, 0);
        lv_obj_set_style_bg_color(b, kAccent, LV_STATE_CHECKED);
        lv_obj_set_style_shadow_width(b, 0, 0);
        lv_obj_set_style_radius(b, 8, 0);
        lv_obj_t* l = label(b, names[i], &lv_font_montserrat_16, kText);
        lv_obj_center(l);
        lv_obj_add_event_cb(b, nav_cb, LV_EVENT_CLICKED, reinterpret_cast<void*>(static_cast<intptr_t>(i)));
        g.nav_btn[i] = b;
        if (i == 2) {
            g.fault_badge = lv_label_create(b);
            lv_obj_set_style_bg_color(g.fault_badge, kAlarm, 0);
            lv_obj_set_style_bg_opa(g.fault_badge, LV_OPA_COVER, 0);
            lv_obj_set_style_radius(g.fault_badge, 10, 0);
            lv_obj_set_style_pad_hor(g.fault_badge, 7, 0);
            lv_obj_set_style_text_color(g.fault_badge, kText, 0);
            lv_obj_set_style_text_font(g.fault_badge, &lv_font_montserrat_14, 0);
            lv_obj_align(g.fault_badge, LV_ALIGN_TOP_RIGHT, 4, -6);
            lv_obj_add_flag(g.fault_badge, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

// ---------------------------------------------------------------- gauges ---
Tile make_tile(lv_obj_t* parent, Param p) {
    Tile t{};
    t.param = p;
    t.box = lv_obj_create(parent);
    style_panel(t.box);
    lv_obj_set_style_pad_all(t.box, 10, 0);
    label(t.box, param_info(p).name, &lv_font_montserrat_16, kDim);
    t.value = label(t.box, "--", &lv_font_montserrat_48, kText);
    lv_obj_align(t.value, LV_ALIGN_LEFT_MID, 0, 2);
    t.unit = label(t.box, "", &lv_font_montserrat_20, kDim);
    lv_obj_align_to(t.unit, t.value, LV_ALIGN_OUT_RIGHT_BOTTOM, 6, -6);
    t.bar = lv_bar_create(t.box);
    lv_obj_set_size(t.bar, LV_PCT(100), 8);
    lv_obj_align(t.bar, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_color(t.bar, kPanelHi, 0);
    lv_obj_set_style_bg_color(t.bar, kAccent, LV_PART_INDICATOR);
    lv_bar_set_range(t.bar, 0, 1000);
    return t;
}

void build_gauges(lv_obj_t* page) {
    // --- single engine view
    g.single = plain(page);
    lv_obj_set_size(g.single, LV_PCT(100), LV_PCT(100));
    lv_obj_set_flex_flow(g.single, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_gap(g.single, 8, 0);

    lv_obj_t* left = lv_obj_create(g.single);
    style_panel(left);
    lv_obj_set_height(left, LV_PCT(100));
    lv_obj_set_flex_grow(left, 40);

    g.rpm_scale = lv_scale_create(left);
    lv_obj_set_size(g.rpm_scale, 270, 270);
    lv_obj_align(g.rpm_scale, LV_ALIGN_TOP_MID, 0, 4);
    lv_scale_set_mode(g.rpm_scale, LV_SCALE_MODE_ROUND_INNER);
    lv_scale_set_angle_range(g.rpm_scale, 270);
    lv_scale_set_rotation(g.rpm_scale, 135);
    lv_scale_set_range(g.rpm_scale, 0, 40);
    lv_scale_set_total_tick_count(g.rpm_scale, 41);
    lv_scale_set_major_tick_every(g.rpm_scale, 5);
    lv_scale_set_label_show(g.rpm_scale, true);
    static const char* rpm_labels[] = {"0", "5", "10", "15", "20", "25", "30", "35", "40", nullptr};
    lv_scale_set_text_src(g.rpm_scale, rpm_labels);
    lv_obj_set_style_text_color(g.rpm_scale, kDim, 0);
    lv_obj_set_style_text_font(g.rpm_scale, &lv_font_montserrat_14, 0);
    lv_obj_set_style_line_color(g.rpm_scale, kDim, LV_PART_ITEMS);
    lv_obj_set_style_line_color(g.rpm_scale, kText, LV_PART_INDICATOR);
    lv_obj_set_style_length(g.rpm_scale, 6, LV_PART_ITEMS);
    lv_obj_set_style_length(g.rpm_scale, 12, LV_PART_INDICATOR);
    lv_obj_set_style_line_width(g.rpm_scale, 2, LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(g.rpm_scale, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(g.rpm_scale, 26, 0);

    g.rpm_arc = lv_arc_create(left);
    lv_obj_set_size(g.rpm_arc, 270, 270);
    lv_obj_align(g.rpm_arc, LV_ALIGN_TOP_MID, 0, 4);
    lv_arc_set_rotation(g.rpm_arc, 135);
    lv_arc_set_bg_angles(g.rpm_arc, 0, 270);
    lv_arc_set_range(g.rpm_arc, 0, 1000);
    lv_arc_set_value(g.rpm_arc, 0);
    lv_obj_remove_style(g.rpm_arc, nullptr, LV_PART_KNOB);
    lv_obj_remove_flag(g.rpm_arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(g.rpm_arc, 16, LV_PART_MAIN);
    lv_obj_set_style_arc_width(g.rpm_arc, 16, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(g.rpm_arc, kPanelHi, LV_PART_MAIN);
    lv_obj_set_style_arc_color(g.rpm_arc, kAccent, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(g.rpm_arc, false, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(g.rpm_arc, false, LV_PART_MAIN);

    g.rpm_value = label(left, "--", &lv_font_montserrat_48, kText);
    lv_obj_align(g.rpm_value, LV_ALIGN_TOP_MID, 0, 108);
    lv_obj_t* rl = label(left, "RPM", &lv_font_montserrat_16, kDim);
    lv_obj_align(rl, LV_ALIGN_TOP_MID, 0, 162);
    lv_obj_t* x100 = label(left, "x100", &lv_font_montserrat_14, kDim);
    lv_obj_align(x100, LV_ALIGN_TOP_MID, 0, 226);
    g.rpm_sub = label(left, "", &lv_font_montserrat_16, kDim);
    lv_obj_align(g.rpm_sub, LV_ALIGN_TOP_MID, 0, 200);

    lv_obj_t* foot = plain(left);
    lv_obj_set_size(foot, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_align(foot, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_flex_flow(foot, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(foot, LV_FLEX_ALIGN_SPACE_AROUND, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    g.foot_fuel = label(foot, "", &lv_font_montserrat_16, kText);
    g.foot_hours = label(foot, "", &lv_font_montserrat_16, kText);
    g.foot_lamps = label(left, "", &lv_font_montserrat_16, kAlarm);
    lv_obj_align(g.foot_lamps, LV_ALIGN_BOTTOM_MID, 0, -26);

    lv_obj_t* grid = plain(g.single);
    lv_obj_set_height(grid, LV_PCT(100));
    lv_obj_set_flex_grow(grid, 60);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_gap(grid, 8, 0);
    const Param tp[4] = {Param::CoolantTemp, Param::OilPress, Param::BatteryVolts, Param::Boost};
    for (int i = 0; i < 4; ++i) {
        g.tiles[i] = make_tile(grid, tp[i]);
        lv_obj_set_size(g.tiles[i].box, LV_PCT(49), LV_PCT(49));
    }

    // --- twin engine view
    g.twin = lv_obj_create(page);
    style_panel(g.twin);
    lv_obj_set_size(g.twin, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_pad_all(g.twin, 6, 0);
    lv_obj_set_flex_flow(g.twin, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_gap(g.twin, 0, 0);
    auto row = [](lv_obj_t* parent) {
        lv_obj_t* r = plain(parent);
        lv_obj_set_size(r, LV_PCT(100), LV_SIZE_CONTENT);
        lv_obj_set_flex_grow(r, 1);
        lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        return r;
    };
    lv_obj_t* h = row(g.twin);
    lv_obj_t* blank = label(h, "", &lv_font_montserrat_16, kDim);
    lv_obj_set_width(blank, LV_PCT(36));
    for (int c = 0; c < 2; ++c) {
        g.twin_head[c] = label(h, c == 0 ? "PORT" : "STBD", &lv_font_montserrat_20, kAccent);
        lv_obj_set_width(g.twin_head[c], LV_PCT(32));
        lv_obj_set_style_text_align(g.twin_head[c], LV_TEXT_ALIGN_CENTER, 0);
    }
    for (int r = 0; r < kTwinRows; ++r) {
        lv_obj_t* rr = row(g.twin);
        if (r % 2 == 0) {
            lv_obj_set_style_bg_color(rr, kPanelHi, 0);
            lv_obj_set_style_bg_opa(rr, LV_OPA_COVER, 0);
            lv_obj_set_style_radius(rr, 6, 0);
        }
        lv_obj_t* n = label(rr, param_info(kTwinParams[r]).name, &lv_font_montserrat_20, kDim);
        lv_obj_set_width(n, LV_PCT(36));
        lv_obj_set_style_pad_left(n, 10, 0);
        for (int c = 0; c < 2; ++c) {
            g.twin_val[r][c] = label(rr, "--", &lv_font_montserrat_28, kText);
            lv_obj_set_width(g.twin_val[r][c], LV_PCT(32));
            lv_obj_set_style_text_align(g.twin_val[r][c], LV_TEXT_ALIGN_CENTER, 0);
        }
    }
    lv_obj_add_flag(g.twin, LV_OBJ_FLAG_HIDDEN);
}

void refresh_tile(Tile& t, const Engine* e) {
    char buf[24];
    const char* unit;
    bool ok = format(e, t.param, buf, sizeof buf, &unit);
    lv_label_set_text(t.value, buf);
    lv_label_set_text(t.unit, unit);
    lv_obj_align_to(t.unit, t.value, LV_ALIGN_OUT_RIGHT_BOTTOM, 6, -8);
    Level lv = param_level(e, t.param);
    lv_obj_set_style_text_color(t.value, ok ? (lv == Level::Alarm || lv == Level::Warn ? level_color(lv) : kText) : kDim, 0);
    lv_obj_set_style_bg_color(t.box, lv == Level::Alarm ? lv_color_hex(0x3A1210) : kPanel, 0);
    const ParamInfo& info = param_info(t.param);
    float v = ok ? e->get(t.param) : info.min;
    if (t.param == Param::BatteryVolts && g.settings->system_volts < 24) v = (v - 8.0f) * 2.0f + 8.0f;  // 8-16 V scale
    int32_t pos = static_cast<int32_t>((v - info.min) * 1000.0f / (info.max - info.min));
    lv_bar_set_value(t.bar, pos < 0 ? 0 : pos > 1000 ? 1000 : pos, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(t.bar, level_color(lv == Level::None ? Level::None : lv), LV_PART_INDICATOR);
}

void refresh_gauges() {
    const bool twin = g.selected < 0;
    if (twin) {
        lv_obj_add_flag(g.single, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(g.twin, LV_OBJ_FLAG_HIDDEN);
        for (int c = 0; c < 2; ++c) {
            const Engine* e = engine_at(c);
            for (int r = 0; r < kTwinRows; ++r) {
                char buf[24], txt[40];
                const char* unit;
                bool ok = format(e, kTwinParams[r], buf, sizeof buf, &unit);
                if (ok) std::snprintf(txt, sizeof txt, "%s %s", buf, kTwinParams[r] == Param::Rpm ? "" : unit);
                else std::snprintf(txt, sizeof txt, "--");
                lv_label_set_text(g.twin_val[r][c], txt);
                Level lv = param_level(e, kTwinParams[r]);
                lv_obj_set_style_text_color(g.twin_val[r][c],
                                            !ok ? kDim : (lv == Level::Warn || lv == Level::Alarm) ? level_color(lv) : kText, 0);
            }
        }
        return;
    }
    lv_obj_remove_flag(g.single, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(g.twin, LV_OBJ_FLAG_HIDDEN);

    const Engine* e = engine_at(g.selected < 0 ? 0 : g.selected);
    const float maxr = rpm_max();
    if (e && e->has(Param::Rpm, g.now)) {
        float rpm = e->get(Param::Rpm);
        lv_label_set_text_fmt(g.rpm_value, "%d", static_cast<int>(rpm + 0.5f));
        int32_t pos = static_cast<int32_t>(rpm * 1000.0f / maxr);
        lv_arc_set_value(g.rpm_arc, pos > 1000 ? 1000 : pos);
        lv_obj_set_style_arc_color(g.rpm_arc, rpm > maxr * 0.9f ? kAlarm : kAccent, LV_PART_INDICATOR);
        lv_obj_set_style_text_color(g.rpm_value, kText, 0);
    } else {
        lv_label_set_text(g.rpm_value, "--");
        lv_arc_set_value(g.rpm_arc, 0);
        lv_obj_set_style_text_color(g.rpm_value, kDim, 0);
    }
    char buf[24];
    const char* unit;
    char line[48];
    if (format(e, Param::Load, buf, sizeof buf, &unit)) std::snprintf(line, sizeof line, "Load %s%%", buf);
    else line[0] = 0;
    lv_label_set_text(g.rpm_sub, line);
    format(e, Param::FuelRate, buf, sizeof buf, &unit);
    std::snprintf(line, sizeof line, LV_SYMBOL_CHARGE " %s L/h", buf);
    lv_label_set_text(g.foot_fuel, line);
    format(e, Param::Hours, buf, sizeof buf, &unit);
    std::snprintf(line, sizeof line, "%s h", buf);
    lv_label_set_text(g.foot_hours, line);

    if (e && e->dm1_seen && g.now - e->dm1_ms < 5000 && (e->lamps.red == 1 || e->lamps.amber == 1)) {
        lv_label_set_text(g.foot_lamps, e->lamps.red == 1 ? LV_SYMBOL_WARNING " STOP LAMP" : LV_SYMBOL_WARNING " WARNING LAMP");
        lv_obj_set_style_text_color(g.foot_lamps, e->lamps.red == 1 ? kAlarm : kWarn, 0);
    } else {
        lv_label_set_text(g.foot_lamps, "");
    }

    for (Tile& t : g.tiles) refresh_tile(t, e);
}

// ------------------------------------------------------------------ data ---
void build_data(lv_obj_t* page) {
    g.table = lv_table_create(page);
    lv_obj_set_size(g.table, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(g.table, kPanel, 0);
    lv_obj_set_style_border_width(g.table, 0, 0);
    lv_obj_set_style_radius(g.table, 10, 0);
    lv_obj_set_style_bg_color(g.table, kPanel, LV_PART_ITEMS);
    lv_obj_set_style_text_color(g.table, kText, LV_PART_ITEMS);
    lv_obj_set_style_text_font(g.table, &lv_font_montserrat_20, LV_PART_ITEMS);
    lv_obj_set_style_border_color(g.table, kPanelHi, LV_PART_ITEMS);
    lv_obj_set_style_border_width(g.table, 1, LV_PART_ITEMS);
    lv_obj_set_style_border_side(g.table, LV_BORDER_SIDE_BOTTOM, LV_PART_ITEMS);
    lv_obj_set_style_pad_ver(g.table, 9, LV_PART_ITEMS);
    lv_table_set_column_count(g.table, 3);
    lv_table_set_row_count(g.table, kDataRows + 1);
}

void refresh_data() {
    const bool twin = g.selected < 0;
    const int lw = lv_obj_get_content_width(lv_obj_get_parent(g.table));
    lv_table_set_column_width(g.table, 0, lw * 44 / 100);
    lv_table_set_column_width(g.table, 1, lw * 28 / 100);
    lv_table_set_column_width(g.table, 2, lw - lw * 44 / 100 - lw * 28 / 100 - 4);
    lv_table_set_cell_value(g.table, 0, 0, "Parameter");
    lv_table_set_cell_value(g.table, 0, 1, twin ? "Port" : "Value");
    lv_table_set_cell_value(g.table, 0, 2, twin ? "Starboard" : "Unit");
    for (int r = 0; r < kDataRows; ++r) {
        Param p = kDataOrder[r];
        lv_table_set_cell_value(g.table, r + 1, 0, param_info(p).name);
        char buf[24], txt[40];
        const char* unit;
        if (twin) {
            for (int c = 0; c < 2; ++c) {
                bool ok = format(engine_at(c), p, buf, sizeof buf, &unit);
                if (ok) std::snprintf(txt, sizeof txt, "%s %s", buf, unit);
                else std::snprintf(txt, sizeof txt, "--");
                lv_table_set_cell_value(g.table, r + 1, 1 + c, txt);
            }
        } else {
            format(engine_at(g.selected), p, buf, sizeof buf, &unit);
            lv_table_set_cell_value(g.table, r + 1, 1, buf);
            lv_table_set_cell_value(g.table, r + 1, 2, unit);
        }
    }
}

// ---------------------------------------------------------------- faults ---
void ack_cb(lv_event_t*) { acknowledge_alarms(); }

void build_faults(lv_obj_t* page) {
    lv_obj_set_flex_flow(page, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_gap(page, 8, 0);

    lv_obj_t* head = plain(page);
    lv_obj_set_size(head, LV_PCT(100), 44);
    lv_obj_set_flex_flow(head, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(head, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_gap(head, 8, 0);
    const char* names[4] = {"STOP", "WARN", "MIL", "PROTECT"};
    for (int i = 0; i < 4; ++i) {
        g.lamp_lbl[i] = label(head, names[i], &lv_font_montserrat_16, kDim);
        lv_obj_set_style_bg_color(g.lamp_lbl[i], kPanel, 0);
        lv_obj_set_style_bg_opa(g.lamp_lbl[i], LV_OPA_COVER, 0);
        lv_obj_set_style_radius(g.lamp_lbl[i], 8, 0);
        lv_obj_set_style_pad_hor(g.lamp_lbl[i], 12, 0);
        lv_obj_set_style_pad_ver(g.lamp_lbl[i], 10, 0);
    }
    lv_obj_t* sp = plain(head);
    lv_obj_set_flex_grow(sp, 1);
    lv_obj_t* ack = lv_button_create(head);
    lv_obj_set_height(ack, 42);
    lv_obj_set_style_bg_color(ack, kPanelHi, 0);
    lv_obj_set_style_shadow_width(ack, 0, 0);
    lv_obj_t* al = label(ack, LV_SYMBOL_OK "  ACKNOWLEDGE ALL", &lv_font_montserrat_16, kText);
    lv_obj_center(al);
    lv_obj_add_event_cb(ack, ack_cb, LV_EVENT_CLICKED, nullptr);

    g.fault_list = lv_obj_create(page);
    style_panel(g.fault_list);
    lv_obj_add_flag(g.fault_list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_width(g.fault_list, LV_PCT(100));
    lv_obj_set_flex_grow(g.fault_list, 1);
    lv_obj_set_flex_flow(g.fault_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_gap(g.fault_list, 6, 0);
}

void refresh_faults() {
    // Lamp indicators for the selected engine (or any engine in twin view).
    Lamps l{};
    for (int i = 0; i < g.bus->engine_count(); ++i) {
        if (g.selected >= 0 && i != g.selected) continue;
        const Engine* e = engine_at(i);
        if (!e || !e->dm1_seen || g.now - e->dm1_ms > 5000) continue;
        if (e->lamps.red == 1) l.red = 1;
        if (e->lamps.amber == 1) l.amber = 1;
        if (e->lamps.mil == 1) l.mil = 1;
        if (e->lamps.protect == 1) l.protect = 1;
    }
    const uint8_t on[4] = {l.red, l.amber, l.mil, l.protect};
    const lv_color_t col[4] = {kAlarm, kWarn, kWarn, kWarn};
    for (int i = 0; i < 4; ++i) {
        lv_obj_set_style_bg_color(g.lamp_lbl[i], on[i] == 1 ? col[i] : kPanel, 0);
        lv_obj_set_style_text_color(g.lamp_lbl[i], on[i] == 1 ? kBg : kDim, 0);
    }

    // Rebuild the list only when its contents change.
    uint32_t sig = 2166136261u;
    auto mix = [&](uint32_t v) { sig = (sig ^ v) * 16777619u; };
    int shown = 0;
    for (int i = 0; i < g.alarms->count(); ++i) {
        const AlarmItem& a = g.alarms->item(i);
        if (g.selected >= 0 && a.engine != g.selected) continue;
        mix(a.key); mix(a.acknowledged); mix(static_cast<uint32_t>(a.severity));
        for (const char* p = a.detail; *p; ++p) mix(static_cast<uint8_t>(*p));
        shown++;
    }
    mix(static_cast<uint32_t>(g.selected));
    if (sig == g.fault_sig) return;
    g.fault_sig = sig;

    lv_obj_clean(g.fault_list);
    if (shown == 0) {
        lv_obj_t* ok = label(g.fault_list, LV_SYMBOL_OK "  No active faults or alarms", &lv_font_montserrat_20, kOk);
        lv_obj_set_style_pad_all(ok, 12, 0);
        return;
    }
    const int n = g.bus->engine_count();
    for (int i = 0; i < g.alarms->count(); ++i) {
        const AlarmItem& a = g.alarms->item(i);
        if (g.selected >= 0 && a.engine != g.selected) continue;
        lv_obj_t* r = lv_obj_create(g.fault_list);
        style_panel(r, kPanelHi);
        lv_obj_set_size(r, LV_PCT(100), LV_SIZE_CONTENT);
        lv_obj_set_style_border_side(r, LV_BORDER_SIDE_LEFT, 0);
        lv_obj_set_style_border_width(r, 8, 0);
        lv_obj_set_style_border_color(r, a.severity == Severity::Alarm ? kAlarm : kWarn, 0);
        lv_obj_set_style_pad_left(r, 14, 0);
        lv_obj_set_flex_flow(r, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_gap(r, 2, 0);
        char t[96];
        std::snprintf(t, sizeof t, "%s%s%s", n > 1 ? engine_name(a.engine, n) : "", n > 1 ? " - " : "", a.text);
        label(r, t, &lv_font_montserrat_20, a.severity == Severity::Alarm ? kAlarm : kWarn);
        std::snprintf(t, sizeof t, "%s%s", a.detail, a.acknowledged ? "   (acknowledged)" : "");
        label(r, t, &lv_font_montserrat_16, kDim);
    }
}

// -------------------------------------------------------------- settings ---
enum SetId { kSetTemp, kSetPress, kSetVolts, kSetCanMode, kSetBitrate, kSetCount };

void settings_cb(lv_event_t* e) {
    lv_obj_t* m = static_cast<lv_obj_t*>(lv_event_get_target(e));
    int which = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    uint32_t sel = lv_buttonmatrix_get_selected_button(m);
    Settings& s = *g.settings;
    switch (which) {
        case kSetTemp: s.temp_unit = sel == 1 ? TempUnit::F : TempUnit::C; break;
        case kSetPress: s.press_unit = static_cast<PressUnit>(sel > 2 ? 0 : sel); break;
        case kSetVolts: s.system_volts = sel == 1 ? 24 : 12; break;
        case kSetCanMode: s.can_mode = sel == 1 ? CanMode::Normal : CanMode::ListenOnly; break;
        case kSetBitrate: s.can_bitrate = static_cast<CanBitrate>(sel > 2 ? 0 : sel); break;
        default: break;
    }
    g.fault_sig = 0xFFFFFFFF;
    notify_settings();
}

void demo_cb(lv_event_t* e) {
    lv_obj_t* sw = static_cast<lv_obj_t*>(lv_event_get_target(e));
    g.settings->demo_mode = lv_obj_has_state(sw, LV_STATE_CHECKED);
    notify_settings();
}

void update_threshold_labels() {
    const Settings& s = *g.settings;
    const char* tu = temp_unit_text(s.temp_unit);
    lv_label_set_text_fmt(g.thresh_lbl[0], "%.0f%s", temp_to_display(s.coolant_warn_c, s.temp_unit), tu);
    lv_label_set_text_fmt(g.thresh_lbl[1], "%.0f%s", temp_to_display(s.coolant_alarm_c, s.temp_unit), tu);
    float p = press_to_display(s.oil_press_alarm_kpa, s.press_unit);
    if (s.press_unit == PressUnit::Bar) lv_label_set_text_fmt(g.thresh_lbl[2], "%.1f %s", p, press_unit_text(s.press_unit));
    else lv_label_set_text_fmt(g.thresh_lbl[2], "%.0f %s", p, press_unit_text(s.press_unit));
}

void thresh_cb(lv_event_t* e) {
    intptr_t code = reinterpret_cast<intptr_t>(lv_event_get_user_data(e));
    int which = static_cast<int>(code >> 1);
    float dir = (code & 1) ? 1.0f : -1.0f;
    Settings& s = *g.settings;
    switch (which) {
        case 0: s.coolant_warn_c += dir; break;
        case 1: s.coolant_alarm_c += dir; break;
        case 2: s.oil_press_alarm_kpa += dir * 10.0f; if (s.oil_press_alarm_kpa < 0) s.oil_press_alarm_kpa = 0; break;
    }
    update_threshold_labels();
    notify_settings();
}

lv_obj_t* setting_row(lv_obj_t* parent, const char* name) {
    lv_obj_t* r = lv_obj_create(parent);
    style_panel(r);
    lv_obj_set_size(r, LV_PCT(100), 62);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t* l = label(r, name, &lv_font_montserrat_20, kText);
    lv_obj_set_style_pad_left(l, 6, 0);
    return r;
}

void build_settings(lv_obj_t* page, const char* version) {
    lv_obj_add_flag(page, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(page, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_gap(page, 6, 0);
    lv_obj_set_scroll_dir(page, LV_DIR_VER);

    static const char* m_temp[] = {"°C", "°F", ""};
    static const char* m_press[] = {"kPa", "bar", "psi", ""};
    static const char* m_volts[] = {"12 V", "24 V", ""};
    static const char* m_mode[] = {"Listen only", "Normal", ""};
    static const char* m_rate[] = {"Auto", "250k", "500k", ""};
    const char** maps[kSetCount] = {m_temp, m_press, m_volts, m_mode, m_rate};
    const char* names[kSetCount] = {"Temperature", "Pressure", "Electrical system", "CAN mode", "CAN speed"};
    const int widths[kSetCount] = {180, 270, 180, 300, 270};
    for (int i = 0; i < kSetCount; ++i) {
        lv_obj_t* r = setting_row(page, names[i]);
        lv_obj_t* m = lv_buttonmatrix_create(r);
        style_btnm(m);
        lv_buttonmatrix_set_map(m, maps[i]);
        lv_buttonmatrix_set_button_ctrl_all(m, LV_BUTTONMATRIX_CTRL_CHECKABLE);
        lv_buttonmatrix_set_one_checked(m, true);
        lv_obj_set_size(m, widths[i], 50);
        lv_obj_add_event_cb(m, settings_cb, LV_EVENT_VALUE_CHANGED, reinterpret_cast<void*>(static_cast<intptr_t>(i)));
        g.set_btnm[i] = m;
    }
    const Settings& s = *g.settings;
    lv_buttonmatrix_set_button_ctrl(g.set_btnm[kSetTemp], s.temp_unit == TempUnit::F ? 1 : 0, LV_BUTTONMATRIX_CTRL_CHECKED);
    lv_buttonmatrix_set_button_ctrl(g.set_btnm[kSetPress], static_cast<uint32_t>(s.press_unit), LV_BUTTONMATRIX_CTRL_CHECKED);
    lv_buttonmatrix_set_button_ctrl(g.set_btnm[kSetVolts], s.system_volts >= 24 ? 1 : 0, LV_BUTTONMATRIX_CTRL_CHECKED);
    lv_buttonmatrix_set_button_ctrl(g.set_btnm[kSetCanMode], s.can_mode == CanMode::Normal ? 1 : 0, LV_BUTTONMATRIX_CTRL_CHECKED);
    lv_buttonmatrix_set_button_ctrl(g.set_btnm[kSetBitrate], static_cast<uint32_t>(s.can_bitrate), LV_BUTTONMATRIX_CTRL_CHECKED);

    lv_obj_t* r = setting_row(page, "Demo mode (simulated engines)");
    g.demo_sw = lv_switch_create(r);
    lv_obj_set_size(g.demo_sw, 80, 40);
    lv_obj_set_style_bg_color(g.demo_sw, kAccent, static_cast<lv_style_selector_t>(LV_PART_INDICATOR) | LV_STATE_CHECKED);
    if (s.demo_mode) lv_obj_add_state(g.demo_sw, LV_STATE_CHECKED);
    lv_obj_add_event_cb(g.demo_sw, demo_cb, LV_EVENT_VALUE_CHANGED, nullptr);

    const char* tnames[3] = {"Coolant warning", "Coolant alarm", "Low oil pressure alarm"};
    for (int i = 0; i < 3; ++i) {
        lv_obj_t* row = setting_row(page, tnames[i]);
        lv_obj_t* box = plain(row);
        lv_obj_set_size(box, 260, 50);
        lv_obj_set_flex_flow(box, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(box, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_gap(box, 8, 0);
        for (int k = 0; k < 2; ++k) {
            if (k == 1) {
                g.thresh_lbl[i] = label(box, "", &lv_font_montserrat_20, kText);
                lv_obj_set_width(g.thresh_lbl[i], 100);
                lv_obj_set_style_text_align(g.thresh_lbl[i], LV_TEXT_ALIGN_CENTER, 0);
            }
            lv_obj_t* b = lv_button_create(box);
            lv_obj_set_size(b, 60, 46);
            lv_obj_set_style_bg_color(b, kPanelHi, 0);
            lv_obj_set_style_shadow_width(b, 0, 0);
            lv_obj_t* bl = label(b, k == 0 ? LV_SYMBOL_MINUS : LV_SYMBOL_PLUS, &lv_font_montserrat_20, kText);
            lv_obj_center(bl);
            lv_obj_add_event_cb(b, thresh_cb, LV_EVENT_CLICKED, reinterpret_cast<void*>(static_cast<intptr_t>(i << 1 | k)));
        }
    }
    update_threshold_labels();

    g.about = label(page, "", &lv_font_montserrat_14, kDim);
    lv_obj_set_style_pad_all(g.about, 8, 0);
    lv_label_set_text_fmt(g.about,
                          "Engine Data Monitor %s\nReads SAE J1939 and NMEA 2000 engine data. Listen-only mode never "
                          "transmits on the engine network.",
                          version);
}

// ----------------------------------------------------------- alarm popup ---
void build_popup() {
    g.popup = lv_obj_create(lv_layer_top());
    lv_obj_set_size(g.popup, LV_PCT(92), 230);
    lv_obj_center(g.popup);
    lv_obj_set_style_bg_color(g.popup, kAlarm, 0);
    lv_obj_set_style_border_color(g.popup, kText, 0);
    lv_obj_set_style_border_width(g.popup, 3, 0);
    lv_obj_set_style_radius(g.popup, 14, 0);
    lv_obj_set_style_shadow_width(g.popup, 40, 0);
    lv_obj_set_style_shadow_color(g.popup, lv_color_hex(0x000000), 0);
    lv_obj_set_style_shadow_opa(g.popup, LV_OPA_80, 0);
    lv_obj_remove_flag(g.popup, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(g.popup, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(g.popup, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_gap(g.popup, 6, 0);

    g.popup_engine = label(g.popup, "", &lv_font_montserrat_20, kText);
    g.popup_title = label(g.popup, "", &lv_font_montserrat_28, kText);
    g.popup_detail = label(g.popup, "", &lv_font_montserrat_20, kText);
    lv_obj_t* b = lv_button_create(g.popup);
    lv_obj_set_size(b, 300, 56);
    lv_obj_set_style_bg_color(b, kText, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_t* bl = label(b, "ACKNOWLEDGE", &lv_font_montserrat_20, kBg);
    lv_obj_center(bl);
    lv_obj_add_event_cb(b, ack_cb, LV_EVENT_CLICKED, nullptr);
    lv_obj_add_flag(g.popup, LV_OBJ_FLAG_HIDDEN);
}

void refresh_popup() {
    const AlarmItem* a = g.alarms->top_unacknowledged();
    if (!a) {
        lv_obj_add_flag(g.popup, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(lv_layer_top(), LV_OBJ_FLAG_CLICKABLE);
        return;
    }
    lv_obj_remove_flag(g.popup, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(lv_layer_top(), LV_OBJ_FLAG_CLICKABLE);  // block touches behind the popup
    const bool alarm = a->severity == Severity::Alarm;
    const bool flash = alarm && ((g.now / 500) % 2);
    lv_color_t bg = alarm ? kAlarm : kWarn;
    lv_obj_set_style_bg_color(g.popup, flash ? lv_color_hex(0x7A0E08) : bg, 0);
    lv_color_t fg = alarm ? kText : kBg;
    lv_obj_set_style_text_color(g.popup_title, fg, 0);
    lv_obj_set_style_text_color(g.popup_detail, fg, 0);
    lv_obj_set_style_text_color(g.popup_engine, fg, 0);
    int n = g.bus->engine_count();
    char t[64];
    int unacked = g.alarms->unacknowledged();
    std::snprintf(t, sizeof t, "%s %s%s", LV_SYMBOL_WARNING, n > 1 ? engine_name(a->engine, n) : (alarm ? "ALARM" : "WARNING"),
                  unacked > 1 ? "" : "");
    if (unacked > 1) std::snprintf(t + std::strlen(t), sizeof t - std::strlen(t), "   (+%d more)", unacked - 1);
    lv_label_set_text(g.popup_engine, t);
    lv_label_set_text(g.popup_title, a->text);
    lv_label_set_text(g.popup_detail, a->detail);
}

// ----------------------------------------------------------- status bar ---
void refresh_status(const LinkStatus& link) {
    char t[48];
    lv_color_t c;
    const uint32_t kbit = link.bitrate / 1000;
    if (link.bus_error) {
        std::snprintf(t, sizeof t, "CAN ERROR");
        c = kAlarm;
    } else if (!g.bus->bus_online(g.now)) {
        std::snprintf(t, sizeof t, "NO DATA");
        c = kDim;
    } else {
        const BusStats& s = g.bus->stats();
        const char* proto = s.n2k_frames > s.j1939_frames ? "NMEA 2000" : "J1939";
        std::snprintf(t, sizeof t, "%s%s %luk", link.demo ? "DEMO " : "", proto, static_cast<unsigned long>(kbit));
        c = link.demo ? kWarn : kOk;
    }
    lv_label_set_text(g.status, t);
    lv_obj_set_style_text_color(g.status, c, 0);
    lv_obj_set_style_bg_color(g.status_dot, c, 0);

    int n = g.alarms->count();
    if (n > 0) {
        lv_label_set_text_fmt(g.fault_badge, "%d", n);
        lv_obj_set_style_bg_color(g.fault_badge, g.alarms->any_alarm_active() ? kAlarm : kWarn, 0);
        lv_obj_remove_flag(g.fault_badge, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(g.fault_badge, LV_OBJ_FLAG_HIDDEN);
    }
}

}  // namespace

// ------------------------------------------------------------------ API ----
void create(EngineBus* bus, AlarmManager* alarms, Settings* settings, const Callbacks& cb, const char* version) {
    g.bus = bus;
    g.alarms = alarms;
    g.settings = settings;
    g.cb = cb;

    lv_obj_t* scr = lv_screen_active();
    lv_obj_clean(scr);
    lv_obj_set_style_bg_color(scr, kBg, 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(scr, kText, 0);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(scr, 0, 0);
    lv_obj_set_style_pad_gap(scr, 0, 0);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    build_top_bar(scr);
    lv_obj_t* content = plain(scr);
    lv_obj_set_width(content, LV_PCT(100));
    lv_obj_set_flex_grow(content, 1);
    for (int i = 0; i < 4; ++i) {
        g.pages[i] = plain(content);
        lv_obj_set_size(g.pages[i], LV_PCT(100), LV_PCT(100));
        lv_obj_set_style_pad_all(g.pages[i], 8, 0);
    }
    build_gauges(g.pages[0]);
    build_data(g.pages[1]);
    build_faults(g.pages[2]);
    build_settings(g.pages[3], version);
    build_nav(scr);
    build_popup();
    show_page(Page::Gauges);
}

void show_page(Page p) {
    g.page = p;
    for (int i = 0; i < 4; ++i) {
        if (i == static_cast<int>(p)) {
            lv_obj_remove_flag(g.pages[i], LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_state(g.nav_btn[i], LV_STATE_CHECKED);
        } else {
            lv_obj_add_flag(g.pages[i], LV_OBJ_FLAG_HIDDEN);
            lv_obj_remove_state(g.nav_btn[i], LV_STATE_CHECKED);
        }
    }
    lv_label_set_text(g.title, kPageTitles[static_cast<int>(p)]);
    lv_obj_set_style_text_color(g.title, kText, 0);
    // The engine selector is meaningless on the settings page.
    if (p == Page::Settings) lv_obj_add_flag(g.engine_sel, LV_OBJ_FLAG_HIDDEN);
    else g.engine_count_shown = -1;  // re-evaluated in refresh()
    g.fault_sig = 0xFFFFFFFF;
}

void select_engine(int index) {
    int n = g.bus ? g.bus->engine_count() : 0;
    if (index >= 0 && n > 0 && index >= n) index = 0;
    if (index < 0 && n < 2) index = 0;
    g.selected = index;
    g.fault_sig = 0xFFFFFFFF;
    if (n >= 2 && g.engine_sel) {
        lv_buttonmatrix_clear_button_ctrl_all(g.engine_sel, LV_BUTTONMATRIX_CTRL_CHECKED);
        lv_buttonmatrix_set_button_ctrl(g.engine_sel, index < 0 ? n : index, LV_BUTTONMATRIX_CTRL_CHECKED);
    }
}

void acknowledge_alarms() {
    g.alarms->acknowledge_all();
    g.fault_sig = 0xFFFFFFFF;
    refresh_popup();
}

void refresh(uint32_t now_ms, const LinkStatus& link) {
    g.now = now_ms;
    int n = g.bus->engine_count();
    if (n != g.engine_count_shown) {
        g.engine_count_shown = n;
        if (g.page == Page::Settings) lv_obj_add_flag(g.engine_sel, LV_OBJ_FLAG_HIDDEN);
        else rebuild_engine_selector(n);
        if (n == 2) {
            lv_label_set_text(g.twin_head[0], "PORT");
            lv_label_set_text(g.twin_head[1], "STBD");
        }
    }
    refresh_status(link);
    switch (g.page) {
        case Page::Gauges: refresh_gauges(); break;
        case Page::Data: refresh_data(); break;
        case Page::Faults: refresh_faults(); break;
        case Page::Settings: break;
    }
    refresh_popup();
}

}  // namespace ui
