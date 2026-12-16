#include "solana_badge/display.hpp"
#include "solana_badge/board.h"

BadgeDisplay tft;

BadgeDisplay::BadgeDisplay()
{
    {   // SPI bus
        auto cfg = _bus.config();
        cfg.spi_host = LCD_SPI_HOST;
        cfg.spi_mode = 0;
        cfg.freq_write = LCD_SPI_WRITE_HZ;
        cfg.freq_read = LCD_SPI_READ_HZ;
        cfg.spi_3wire = false;
        cfg.use_lock = true;
        cfg.dma_channel = SPI_DMA_CH_AUTO;
        cfg.pin_sclk = PIN_LCD_SCK;
        cfg.pin_mosi = PIN_LCD_MOSI;
        cfg.pin_miso = PIN_LCD_MISO;
        cfg.pin_dc = PIN_LCD_DC;
        _bus.config(cfg);
        _panel.setBus(&_bus);
    }
    {   // Panel
        auto cfg = _panel.config();
        cfg.pin_cs = PIN_LCD_CS;
        cfg.pin_rst = PIN_LCD_RST;
        cfg.pin_busy = -1;
        cfg.panel_width = 240;
        cfg.panel_height = 320;
        cfg.offset_x = 0;
        cfg.offset_y = 0;
        cfg.offset_rotation = 0;
        cfg.dummy_read_pixel = 8;
        cfg.dummy_read_bits = 1;
        cfg.readable = true;
        cfg.invert = LCD_INVERT;
        cfg.rgb_order = false;
        cfg.dlen_16bit = false;
        cfg.bus_shared = false;
        _panel.config(cfg);
    }
    {   // Backlight: HIGH = on, PWM for dimming
        auto cfg = _light.config();
        cfg.pin_bl = PIN_LCD_BL;
        cfg.invert = false;
        cfg.freq = LCD_BL_PWM_HZ;
        cfg.pwm_channel = 0;
        _light.config(cfg);
        _panel.setLight(&_light);
    }
    setPanel(&_panel);
}

void display_init()
{
    tft.init();
    tft.setRotation(1);          /* 320x240 landscape */
    tft.setBrightness(200);
    tft.fillScreen(TFT_BLACK);
}