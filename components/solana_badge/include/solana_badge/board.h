/*
 * Solana Badge v1 (SkyRizz, DEF CON 34) — board pin map.
 *
 * Verified against the factory test kit and the netlist-derived pinout:
 *   https://github.com/spacemandev-git/solana-defcon-badge-26
 *     firmware/testkit/testkit.ino
 *     pinout/solana-badge-pinout.html
 *
 * Module: ESP32-S3-WROOM-1-N16R8 (16 MB flash, 8 MB OCTAL PSRAM).
 * GPIO35/36/37 are reserved for the internal PSRAM — never use them.
 * GPIO19/20 are native USB (S1 slide switch selects CH340C vs ESP32).
 * GPIO0/3/45/46 are strapping pins — leave alone at boot.
 */
#pragma once

#include "hal/spi_types.h"   /* SPI2_HOST */
#include "hal/i2c_types.h"   /* I2C_NUM_0 */
#include "hal/adc_types.h"   /* ADC_UNIT_1, ADC_CHANNEL_0 */

/* ---- LCD: 2.8" ILI9341 240x320, SPI2_HOST, write-only is fine ---- */
#define PIN_LCD_SCK   11
#define PIN_LCD_CS    12
#define PIN_LCD_DC    13
#define PIN_LCD_RST   14   /* active low */
#define PIN_LCD_MOSI  15
#define PIN_LCD_MISO  16   /* optional, panel is readable */
#define PIN_LCD_BL    7    /* HIGH = on, NPN sink, PWM-able */

#define LCD_SPI_HOST       SPI2_HOST
#define LCD_SPI_WRITE_HZ   40000000
#define LCD_SPI_READ_HZ    16000000
#define LCD_BL_PWM_HZ      44100
#define LCD_INVERT         false

/* ---- Shared I2C bus: TCA9534 buttons + SE050 secure element ---- */
#define PIN_I2C_SDA   10
#define PIN_I2C_SCL   9
#define I2C_BUS_HZ    100000   /* factory test kit runs 100 kHz */
#define I2C_PORT      I2C_NUM_0

#define TCA9534_ADDR  0x20     /* buttons, P0..P5, active low */
#define SE050_ADDR    0x48     /* NXP SE050C2, fixed address */
#define PIN_BUTTON_INT 4       /* TCA9534 INT, open-drain, active low */
#define PIN_SE050_EN   8       /* SE050 enable, active HIGH */

/* ---- Addressable RGB: 2x WS2812B-compatible, daisy-chained ---- */
#define PIN_RGB       2
#define RGB_LED_COUNT 2

/* ---- Battery: VSYS through 2k2:2k2 divider (x2) on ADC1_CH0 ---- */
#define PIN_BATTERY       1
#define BATTERY_ADC_UNIT  ADC_UNIT_1
#define BATTERY_ADC_CHAN  ADC_CHANNEL_0
#define BATTERY_DIVIDER   2.0f

/* ---- Stereo PDM mics: 2x SPH0641LM4H sharing one data line ----
 * MK1 SELECT = GND, MK2 SELECT = 3V3 -> one channel per clock edge.
 * Use I2S PDM RX in STEREO slot mode on a single DIN pin. */
#define PIN_MIC_CLK   47
#define PIN_MIC_DATA  48
#define MIC_SAMPLE_RATE 16000

/* ---- Touch: GT911 footprint on J6 is NOT POPULATED on v1 ----
 * GPIO5 (TSINT) and GPIO6 (TSRST) are free GPIO on this build. */
#define PIN_TOUCH_INT 5   /* free */
#define PIN_TOUCH_RST 6   /* free */

/* ---- Free GPIO on the J7 expansion header (2.54 mm, top edge) ----
 * J7: 17, 18, 21, 38, 39, 40, 41, 42, VSYS, GND
 * (39..42 are the JTAG pins — usable as GPIO when JTAG is not needed.) */