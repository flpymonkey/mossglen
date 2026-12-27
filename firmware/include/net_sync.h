#pragma once

#include <Arduino.h>
#include "sim.h"

namespace mossglen {

enum LinkMode : uint8_t {
    LINK_OFFLINE    = 0,
    LINK_USB_PI     = 1,
    LINK_WIFI_PI    = 2,
    LINK_WIFI_CLOUD = 3,
};

struct SyncConfig {
    char wifiSsid[64];
    char wifiPass[64];
    char piUrl[96];    // e.g. "http://mossglen.local:8080" or "http://192.168.1.164:8080"
    char cloudUrl[96]; // e.g. "https://mossglen-xyz.a.run.app"
    char tzPosix[48];  // POSIX TZ string (default US Central: "CST6CDT,M3.2.0,M11.1.0")
};

constexpr int MAX_CUSTOM_SPRITES   = 4;
constexpr int CUSTOM_SPRITE_W      = 64;
constexpr int CUSTOM_SPRITE_H      = 64;
constexpr int CUSTOM_SPRITE_BYTES  = (CUSTOM_SPRITE_W * CUSTOM_SPRITE_H) / 8; // 512 bytes

enum CustomBuffType : uint8_t {
    BUFF_MOOD_BOOST  = 0,
    BUFF_BUILD_SPEED = 1,
    BUFF_RAIN_SHIELD = 2,
    BUFF_ENERGY_REST = 3,
    BUFF_NIGHT_WORK  = 4,
};

struct CustomSpriteSlot {
    bool active;
    int16_t x;
    int16_t y;
    char name[28];
    char by[12];
    char buff[36];
    uint8_t buffType;
    uint8_t bitmap[CUSTOM_SPRITE_BYTES];
};

extern CustomSpriteSlot customSprites[MAX_CUSTOM_SPRITES];

const char* getLinkModeName(LinkMode m);
bool configLoad(SyncConfig& cfg);
bool configSave(const SyncConfig& cfg);
void configClear(SyncConfig& cfg);
void configPrint(const SyncConfig& cfg);
void loadCustomSprites();
void clearCustomSprites();

// Runs the 3-tier auto-detection cascade:
//   1. USB-PI (1.5s serial [SYNC_REQ] handshake -> zero Wi-Fi)
//   2. WIFI-PI -> WIFI-CLOUD (6s Wi-Fi timeout, tries local Pi URL then remote Cloud URL, powers Wi-Fi OFF)
//   3. OFFLINE (device LittleFS memory only, zero error banners)
LinkMode runAutoSync(VillageState& village, const SyncConfig& cfg);

// On-device Wi-Fi Setup Captive Portal ("Mossglen-Setup" AP @ 192.168.4.1)
void startWifiPortal(SyncConfig& cfg);
bool pollWifiPortal(SyncConfig& cfg); // returns true once user taps Save
void stopWifiPortal();

} // namespace mossglen
