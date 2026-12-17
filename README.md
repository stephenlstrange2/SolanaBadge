# Solana Badge — ESP-IDF workspace

PlatformIO + native **ESP-IDF** workspace for the **SkyRizz Solana Badge v1**
(DEF CON 34, ESP32-S3-WROOM-1-N16R8). Replaces the stock Lua "Solana OS"
with a plain C/C++ environment where every peripheral already has a driver.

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

## Repository layout

This is a hardware workspace with one folder per firmware project and shared
components at the root:

```
components/
  solana_badge/                  shared ESP-IDF component
    CMakeLists.txt
    include/solana_badge/
      board.h                    full verified pin map
      display.hpp                LovyanGFX ILI9341 + PWM backlight
      i2c_bus.h                  IDF5 i2c_master bus + register helpers
      buttons.h                  TCA9534, debounce, event queue
      rgb.h                      led_strip (RMT) wrapper + HSV helper
      mic.h                      I2S PDM RX stereo + level task
      battery.h                  ADC oneshot + calibration -> VSYS mV
      se050.h                    enable + probe stub
    src/                         driver implementations
  led_strip/                     Espressif led_strip v3.1.1 (vendored, Apache-2.0)

demo/                            standalone PlatformIO project
  platformio.ini                 env:demo, espressif32 6.9.0 / ESP-IDF 5.3
  partitions.csv                 project's own partition layout
  sdkconfig.defaults             QIO flash 80 MHz, OPI PSRAM 80 MHz, 1 kHz tick
  CMakeLists.txt                 adds ../components to EXTRA_COMPONENT_DIRS
  src/
    CMakeLists.txt
    main.cpp                     buttons, mic bars, battery, RGB gradient

datalogger/                      standalone PlatformIO project
  platformio.ini                 env:datalogger (Wi-Fi + BLE NimBLE)
  partitions.csv
  sdkconfig.defaults             adds Wi-Fi, NimBLE, radio coexistence
  CMakeLists.txt
  src/                           AP + BLE scanner, BLE NUS, HTTP uploader, UI
  tools/                         http_receiver.py, ble_receiver.py
  README.md                      protocol, commands, buttons, payload format
```

## Build / flash / monitor (demo)

```sh
cd demo
pio run                 # build
pio run -t upload       # flash
pio device monitor      # 115200
```

- Keep slide switch **S1 on the CH340C side** for flashing and serial
  monitor (the default console is UART0).
- If auto-reset fails: hold **BOOT1**, tap **RST1**, release BOOT1.
- Native USB (TinyUSB/DFU) works with S1 flipped to the ESP32 side;
  switch the console to USB-Serial-JTAG in `sdkconfig` if you want logs there.

## Adding another project

Create a new top-level folder (for example `wallet/`) with its own build
configuration and entry point. The only wiring needed to reuse the board
support is:

1. In `<project>/CMakeLists.txt`, append the shared components directory:

   ```cmake
   cmake_minimum_required(VERSION 3.16.0)
   list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../components")
   include($ENV{IDF_PATH}/tools/cmake/project.cmake)
   project(wallet)
   ```

2. Give it its own `platformio.ini`, `partitions.csv` and
   `sdkconfig.defaults` (copy `demo/` as a starting point; keep the
   espressif32/ESP-IDF settings and the LovyanGFX `build_flags` line if
   using the display).
3. Include shared drivers with the `solana_badge/` prefix, for example:

   ```cpp
   #include "solana_badge/board.h"
   #include "solana_badge/display.hpp"
   #include "solana_badge/buttons.h"
   ```

`demo/src/CMakeLists.txt` only registers `main.cpp`; the driver sources are
built once by `components/solana_badge`, so projects stay small.

## Demo controls

- **SELECT** cycles RGB mode (Solana gradient / solid green / off)
- **UP / DOWN** backlight brightness
- Screen shows live button state, stereo mic levels, VSYS voltage,
  SE050 + TCA9534 presence.

See [`datalogger/README.md`](datalogger/README.md) for the Wi-Fi AP + BLE
scanner demo, BLE NUS commands, HTTP receiver setup and payload format.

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
