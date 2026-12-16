idf_component_register(
    SRCS
        "src/battery.c"
        "src/buttons.c"
        "src/display.cpp"
        "src/i2c_bus.c"
        "src/mic.c"
        "src/rgb.c"
        "src/se050.c"
    INCLUDE_DIRS "include"
    REQUIRES
        driver
        esp_adc
        esp_mm
        esp_timer
        led_strip
)
