/*
 * ILI9341 2.8" 240x320 panel via LovyanGFX — same configuration as the
 * factory test kit (SPI2_HOST, 40 MHz write, PWM backlight on GPIO7).
 */
#pragma once

#include <LovyanGFX.hpp>

class BadgeDisplay : public lgfx::LGFX_Device {
    lgfx::Panel_ILI9341 _panel;
    lgfx::Bus_SPI _bus;
    lgfx::Light_PWM _light;

public:
    BadgeDisplay();
};

/* Global panel instance (landscape 320x240 after display_init). */
extern BadgeDisplay tft;

/* Init panel + backlight. Call after power is stable. */
void display_init();