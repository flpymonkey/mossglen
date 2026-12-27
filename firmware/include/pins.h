#pragma once

// Elecrow CrowPanel 4.2" ESP32-S3 E-Paper HMI (400x300) Verified Pinout

// E-Paper Power Rail (Active HIGH - must be enabled before SPI init)
constexpr int PIN_EPD_PWR  = 7;

// E-Paper SPI Bus
constexpr int PIN_EPD_CLK  = 12;
constexpr int PIN_EPD_MOSI = 11;
constexpr int PIN_EPD_CS   = 45;
constexpr int PIN_EPD_DC   = 46;
constexpr int PIN_EPD_RST  = 47;
constexpr int PIN_EPD_BUSY = 48;

// 3-Way Side Rotary Switch (Active-LOW with INPUT_PULLUP)
constexpr int PIN_BTN_UP    = 6;
constexpr int PIN_BTN_CONF  = 5;
constexpr int PIN_BTN_DOWN  = 4;

// MENU & EXIT Tactile Buttons (Active-LOW with INPUT_PULLUP)
constexpr int PIN_BTN_MENU  = 2;
constexpr int PIN_BTN_EXIT  = 1;

// microSD SPI (reserved)
constexpr int PIN_SD_CS   = 10;
constexpr int PIN_SD_MOSI = 40;
constexpr int PIN_SD_MISO = 13;
constexpr int PIN_SD_CLK  = 39;

// Optional Piezo Buzzer on 2x10 expansion header (muteable in menu)
constexpr int PIN_BUZZER  = 14;
