`esp_lcd_touch` and `esp_lcd_touch_gt911` are copied unchanged (apart from
removing their `idf_component.yml` and test apps) from Espressif's esp-bsp
repository, https://github.com/espressif/esp-bsp/tree/master/components/lcd_touch,
under the Apache-2.0 licence (see each `license.txt`). They are vendored so the
firmware builds without the ESP component registry.
