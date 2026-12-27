#include <Arduino.h>
#include <SPI.h>
#include <GxEPD2_BW.h>
#include "pins.h"

#if MOSSGLEN_EPD_SSD1683
// CrowPanel 4.2" V1.0 (400x300, SSD1683 / GDEY042T81)
using DisplayType = GxEPD2_BW<GxEPD2_420_GDEY042T81, GxEPD2_420_GDEY042T81::HEIGHT>;
DisplayType display(GxEPD2_420_GDEY042T81(PIN_EPD_CS, PIN_EPD_DC, PIN_EPD_RST, PIN_EPD_BUSY));
constexpr const char* EPD_DRIVER_NAME = "GxEPD2_420_GDEY042T81 (SSD1683)";
#else
// CrowPanel 4.2" V1.2+ (400x300, UC8276C / SE0420NQ04)
using DisplayType = GxEPD2_BW<GxEPD2_420_SE0420NQ04, GxEPD2_420_SE0420NQ04::HEIGHT>;
DisplayType display(GxEPD2_420_SE0420NQ04(PIN_EPD_CS, PIN_EPD_DC, PIN_EPD_RST, PIN_EPD_BUSY));
constexpr const char* EPD_DRIVER_NAME = "GxEPD2_420_SE0420NQ04 (UC8276C)";
#endif

struct ButtonState {
    const char* name;
    int pin;
    bool lastPressed;
    unsigned long lastChangeMs;
};

ButtonState buttons[] = {
    {"UP",   PIN_BTN_UP,   false, 0},
    {"CONF", PIN_BTN_CONF, false, 0},
    {"DOWN", PIN_BTN_DOWN, false, 0},
    {"MENU", PIN_BTN_MENU, false, 0},
    {"EXIT", PIN_BTN_EXIT, false, 0},
};

String lastEvent = "Boot complete";
uint32_t updateCount = 0;

void drawSmokeTestScreen(const String& statusLine) {
    updateCount++;
    display.setFullWindow();
    display.firstPage();
    do {
        display.fillScreen(GxEPD_WHITE);

        // Outer frame
        display.drawRect(8, 8, 384, 284, GxEPD_BLACK);
        display.drawRect(10, 10, 380, 280, GxEPD_BLACK);

        // Header bar
        display.fillRect(10, 10, 380, 34, GxEPD_BLACK);
        display.setTextColor(GxEPD_WHITE);
        display.setTextSize(2);
        display.setCursor(22, 19);
        display.print("MOSSGLEN // BRING-UP");

        // Body text
        display.setTextColor(GxEPD_BLACK);
        display.setTextSize(2);
        display.setCursor(24, 66);
        display.print("CrowPanel 4.2\" ESP32-S3");

        display.setTextSize(1);
        display.setCursor(24, 96);
        display.printf("Canvas: 400x300 1-bit  |  Updates: %lu", (unsigned long)updateCount);

        display.setCursor(24, 114);
        display.printf("Driver: %s", EPD_DRIVER_NAME);

        display.setCursor(24, 132);
        display.printf("GPIO7 Power Rail: HIGH  |  PSRAM: %u KB", (unsigned)(ESP.getPsramSize() / 1024));

        // Divider
        display.drawFastHLine(24, 156, 352, GxEPD_BLACK);

        // Input & Serial status
        display.setTextSize(2);
        display.setCursor(24, 174);
        display.print("Last Event:");

        display.setTextSize(2);
        display.setCursor(24, 202);
        display.print(statusLine);

        display.setTextSize(1);
        display.setCursor(24, 250);
        display.print("Roll dial (IO4-6) or press MENU/EXIT (IO2/IO1).");
        display.setCursor(24, 266);
        display.print("USB Serial Console @ 115200: type 'help'");
    } while (display.nextPage());

    display.hibernate();
}

void printStatus() {
    Serial.println("=== MOSSGLEN DEVICE STATUS ===");
    Serial.printf("Chip: %s (Rev %d)\n", ESP.getChipModel(), ESP.getChipRevision());
    Serial.printf("Flash: %u MB | PSRAM: %u KB\n",
                  (unsigned)(ESP.getFlashChipSize() / (1024 * 1024)),
                  (unsigned)(ESP.getPsramSize() / 1024));
    Serial.printf("Driver: %s\n", EPD_DRIVER_NAME);
    Serial.printf("Updates: %lu | Last Event: %s\n", (unsigned long)updateCount, lastEvent.c_str());
    Serial.println("==============================");
}

void handleSerialCommand(String cmd) {
    cmd.trim();
    if (cmd.isEmpty()) return;

    if (cmd == "help") {
        Serial.println("Commands: help | ping | status | refresh | msg <text>");
    } else if (cmd == "ping") {
        Serial.println("pong");
    } else if (cmd == "status") {
        printStatus();
    } else if (cmd == "refresh") {
        lastEvent = "Serial refresh";
        Serial.println("[EPD] Full refresh...");
        drawSmokeTestScreen(lastEvent);
        Serial.println("[EPD] Done.");
    } else if (cmd.startsWith("msg ")) {
        lastEvent = cmd.substring(4);
        Serial.printf("[EPD] Drawing message: %s\n", lastEvent.c_str());
        drawSmokeTestScreen(lastEvent);
        Serial.println("[EPD] Done.");
    } else {
        Serial.printf("Unknown command: '%s' (type 'help')\n", cmd.c_str());
    }
}

void setup() {
    Serial.begin(115200);
    delay(400);
    Serial.println("\n[MOSSGLEN] Booting CrowPanel 4.2\" bring-up firmware...");

    // Configure physical inputs
    for (auto& btn : buttons) {
        pinMode(btn.pin, INPUT_PULLUP);
    }

    // CRITICAL: Power on the e-paper rail before SPI init
    pinMode(PIN_EPD_BUSY, INPUT);
    pinMode(PIN_EPD_RST, OUTPUT);
    pinMode(PIN_EPD_PWR, OUTPUT);
    digitalWrite(PIN_EPD_PWR, HIGH);
    delay(100);
    Serial.printf("[PROBE] After PWR=HIGH: BUSY=%d\n", digitalRead(PIN_EPD_BUSY));

    digitalWrite(PIN_EPD_RST, HIGH);
    delay(50);
    digitalWrite(PIN_EPD_RST, LOW);
    delay(20);
    Serial.printf("[PROBE] During RST=LOW: BUSY=%d\n", digitalRead(PIN_EPD_BUSY));
    digitalWrite(PIN_EPD_RST, HIGH);
    delay(10);
    Serial.printf("[PROBE] 10ms after RST=HIGH: BUSY=%d\n", digitalRead(PIN_EPD_BUSY));
    delay(200);
    Serial.printf("[PROBE] 210ms after RST=HIGH: BUSY=%d\n", digitalRead(PIN_EPD_BUSY));

    // Initialize custom SPI bus for CrowPanel 4.2"
    SPI.begin(PIN_EPD_CLK, -1, PIN_EPD_MOSI, PIN_EPD_CS);
    display.init(115200, true, 50, false);
    display.setRotation(0);

    Serial.println("[MOSSGLEN] Drawing initial 400x300 smoke-test frame...");
    drawSmokeTestScreen(lastEvent);
    printStatus();
    Serial.println("[MOSSGLEN] Ready. Type 'help' for USB serial commands.");
}

void loop() {
    // Poll buttons with simple debounce
    const unsigned long now = millis();
    for (auto& btn : buttons) {
        bool pressed = (digitalRead(btn.pin) == LOW);
        if (pressed != btn.lastPressed && (now - btn.lastChangeMs) > 40) {
            btn.lastChangeMs = now;
            btn.lastPressed = pressed;
            if (pressed) {
                lastEvent = String("Button: ") + btn.name + " (IO" + String(btn.pin) + ")";
                Serial.printf("[INPUT] %s\n", lastEvent.c_str());
                drawSmokeTestScreen(lastEvent);
            }
        }
    }

    // Handle USB serial console commands
    if (Serial.available()) {
        String line = Serial.readStringUntil('\n');
        handleSerialCommand(line);
    }
}
