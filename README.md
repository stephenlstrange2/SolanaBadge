# Solana Badge — ESP-IDF boilerplate

PlatformIO + native **ESP-IDF** firmware for the **SkyRizz Solana Badge v1**
(DEF CON 34, ESP32-S3-WROOM-1-N16R8). Replaces the stock Lua "Solana OS"
with a plain C/C++ starting point where every peripheral already has a
driver.

## Hardware (verified against factory sources)

Sources: [solana-defcon-badge-26](https://github.com/spacemandev-git/solana-defcon-badge-26)
(test kit + netlist-derived pinout), [SkyRizz-ESPSOL](https://github.com/SkyRizzAI/SkyRizz-ESPSOL)
(KiCad), [solanadefcon.com](https://solanadefcon.com).

| Peripheral | Part | Pins / bus |
| --- | --- | --- |
| MCU | ESP32-S3-WROOM-1-**N16R8** | 16 MB flash (QIO), 8 MB **octal** PSRAM (GPIO35–37 reserved) |
| LCD | 2.8" ILI9341 240×320 SPI | SCK 11, MOSI 15, MISO 16, CS 12, DC 13, RST 14, BL 7 (PWM, high = on) |
| Buttons ×6 | TCA9534 I²C expander @ `0x20` | SDA 10 / SCL 9, INT 4. UP=P0 LEFT=P1 RIGHT=P2 DOWN=P3 SELECT=P4 CANCEL=P5, active-low |
| Mics ×2 | SPH0641LM4H stereo PDM | CLK 47, DATA 48 (shared line, one channel per clock edge) |
| RGB ×2 | WS2812B-compatible | GPIO2 (RMT) |
| Battery sense | VSYS ÷2 (2k2:2k2) | GPIO1 = ADC1_CH0 |
| Secure element | NXP SE050C2 @ `0x48` | enable GPIO8 (active-high), T=1 over I²C |
| Touch | GT911 footprint **not populated** on v1 | GPIO5/6 are free |
| USB | CH340C on UART0 (43/44); native USB 19/20 via slide switch **S1** | |
| Free GPIO | J7 header: 17, 18, 21, 38, 39, 40, 41, 42 + VSYS/GND; also 5, 6 | |

## Layout

```
platformio.ini          env: espressif32 6.9.0 / ESP-IDF 5.2, 16 MB flash
sdkconfig.defaults      QIO flash 80 MHz, OPI PSRAM 80 MHz, 1 kHz tick
partitions.csv          4 MB app + ~12 MB SPIFFS
src/board.h             the whole pin map, one place
src/main.cpp            demo: buttons, mic bars, battery, RGB gradient
src/drivers/
  display.cpp/.hpp      LovyanGFX ILI9341 + PWM backlight
  i2c_bus.c/.h          IDF5 i2c_master bus + register helpers
  buttons.c/.h          TCA9534, debounce, event queue
  rgb.c/.h              led_strip (RMT) wrapper + HSV helper
  mic.c/.h              I2S PDM RX stereo + level task
  battery.c/.h          ADC oneshot + calibration -> VSYS mV
  se050.c/.h            enable + probe stub (add NXP Plug & Trust for crypto)
components/led_strip    Espressif led_strip v3.1.1 (vendored, Apache-2.0)
```

## Build / flash / monitor

```sh
pio run                 # build
pio run -t upload       # flash
pio device monitor      # 115200
```

- Keep slide switch **S1 on the CH340C side** for flashing and serial
  monitor (the default console is UART0).
- If auto-reset fails: hold **BOOT1**, tap **RST1**, release BOOT1.
- Native USB (TinyUSB/DFU) works with S1 flipped to the ESP32 side;
  switch the console to USB-Serial-JTAG in `sdkconfig` if you want logs there.

## Demo controls

- **SELECT** cycles RGB mode (Solana gradient / solid green / off)
- **UP / DOWN** backlight brightness
- Screen shows live button state, stereo mic levels, VSYS voltage,
  SE050 + TCA9534 presence.

## Notes / next steps

- The SE050 driver only enables and probes the chip. For key storage and
  signing, integrate NXP's **Plug & Trust** SE05x middleware on top of
  `i2c_bus`, or port the factory test kit's T=1 soft-reset/ATR check.
- Mic driver publishes 0–100 levels; raw 16 kHz stereo frames are one
  `i2s_channel_read` away in `mic_task()` for recording/FFT work.
- 8 MB PSRAM is enabled and malloc-able — use it for framebuffers, audio
  buffers, TLS, etc. (`heap_caps_malloc(size, MALLOC_CAP_SPIRAM)`).
- Wi-Fi/BLE are untouched IDF components; WPA2-Enterprise works too
  (the stock OS used it for the DEF CON network).
- Restoring stock firmware later: flash the merged test kit image or
  Solana OS from [solanadefcon.com/flash](https://solanadefcon.com/flash/).