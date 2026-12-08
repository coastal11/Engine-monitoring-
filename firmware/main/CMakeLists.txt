set(EDM_ROOT ${CMAKE_CURRENT_LIST_DIR}/../..)

idf_component_register(
    SRCS
        "main.cpp"
        "board.c"
        "can_bus.cpp"
        "settings_store.cpp"
        "${EDM_ROOT}/core/src/engine_data.cpp"
        "${EDM_ROOT}/core/src/decoder.cpp"
        "${EDM_ROOT}/core/src/fault_text.cpp"
        "${EDM_ROOT}/core/src/alarms.cpp"
        "${EDM_ROOT}/core/src/simulator.cpp"
        "${EDM_ROOT}/ui/ui.cpp"
    INCLUDE_DIRS
        "."
        "${EDM_ROOT}/core/include"
        "${EDM_ROOT}/ui"
    REQUIRES
        lvgl esp_lcd esp_lcd_touch esp_lcd_touch_gt911 driver esp_timer nvs_flash)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-missing-field-initializers)
