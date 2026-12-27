#include "net_sync.h"
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <LittleFS.h>
#include <WiFi.h>
#include <string.h>

#if __has_include("secrets.h")
#include "secrets.h"
#endif

namespace mossglen {

constexpr const char* CONFIG_PATH = "/config.json";

const char* getLinkModeName(LinkMode m) {
    switch (m) {
        case LINK_USB_PI:     return "USB-PI";
        case LINK_WIFI_PI:    return "WIFI-PI";
        case LINK_WIFI_CLOUD: return "WIFI-CLOUD";
        case LINK_OFFLINE:
        default:              return "OFFLINE";
    }
}

static void setDefaults(SyncConfig& cfg) {
    memset(&cfg, 0, sizeof(cfg));
#ifdef MOSSGLEN_WIFI_SSID
    strncpy(cfg.wifiSsid, MOSSGLEN_WIFI_SSID, sizeof(cfg.wifiSsid) - 1);
#endif
#ifdef MOSSGLEN_WIFI_PASS
    strncpy(cfg.wifiPass, MOSSGLEN_WIFI_PASS, sizeof(cfg.wifiPass) - 1);
#endif
#ifdef MOSSGLEN_SERVER_URL
    strncpy(cfg.piUrl, MOSSGLEN_SERVER_URL, sizeof(cfg.piUrl) - 1);
#else
    strncpy(cfg.piUrl, "http://mossglen.local:8080", sizeof(cfg.piUrl) - 1);
#endif
#ifdef MOSSGLEN_CLOUD_URL
    strncpy(cfg.cloudUrl, MOSSGLEN_CLOUD_URL, sizeof(cfg.cloudUrl) - 1);
#endif
}

bool configLoad(SyncConfig& cfg) {
    setDefaults(cfg);
    if (!LittleFS.exists(CONFIG_PATH)) {
        return false;
    }
    File f = LittleFS.open(CONFIG_PATH, "r");
    if (!f) return false;

    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, f);
    f.close();
    if (err) return false;

    if (doc["wifi_ssid"].is<const char*>()) {
        strncpy(cfg.wifiSsid, doc["wifi_ssid"].as<const char*>(), sizeof(cfg.wifiSsid) - 1);
    }
    if (doc["wifi_pass"].is<const char*>()) {
        strncpy(cfg.wifiPass, doc["wifi_pass"].as<const char*>(), sizeof(cfg.wifiPass) - 1);
    }
    if (doc["pi_url"].is<const char*>()) {
        strncpy(cfg.piUrl, doc["pi_url"].as<const char*>(), sizeof(cfg.piUrl) - 1);
    }
    if (doc["cloud_url"].is<const char*>()) {
        strncpy(cfg.cloudUrl, doc["cloud_url"].as<const char*>(), sizeof(cfg.cloudUrl) - 1);
    }
    return true;
}

bool configSave(const SyncConfig& cfg) {
    JsonDocument doc;
    doc["wifi_ssid"] = cfg.wifiSsid;
    doc["wifi_pass"] = cfg.wifiPass;
    doc["pi_url"]    = cfg.piUrl;
    doc["cloud_url"] = cfg.cloudUrl;

    File f = LittleFS.open(CONFIG_PATH, "w");
    if (!f) return false;
    bool ok = (serializeJson(doc, f) > 0);
    f.close();
    return ok;
}

void configClear(SyncConfig& cfg) {
    memset(&cfg, 0, sizeof(cfg));
    strncpy(cfg.piUrl, "http://mossglen.local:8080", sizeof(cfg.piUrl) - 1);
    configSave(cfg);
}

void configPrint(const SyncConfig& cfg) {
    Serial.println("=== MOSSGLEN CONNECTION CONFIG ===");
    Serial.printf("Wi-Fi SSID : %s\n", cfg.wifiSsid[0] ? cfg.wifiSsid : "(not set - Offline/USB-only)");
    Serial.printf("Wi-Fi Pass : %s\n", cfg.wifiPass[0] ? "********" : "(empty)");
    Serial.printf("Pi LAN URL : %s\n", cfg.piUrl[0] ? cfg.piUrl : "(not set)");
    Serial.printf("Cloud URL  : %s\n", cfg.cloudUrl[0] ? cfg.cloudUrl : "(not set)");
    Serial.println("==================================");
}

static bool applySyncJson(VillageState& village, const String& payload) {
    JsonDocument doc;
    if (deserializeJson(doc, payload)) return false;

    JsonArray villagers = doc["villagers"].as<JsonArray>();
    if (villagers.isNull()) return false;

    for (JsonObject obj : villagers) {
        int id = obj["id"] | -1;
        if (id < 0 || id >= NUM_VILLAGERS) continue;

        const char* act = obj["activity"] | "resting";
        if (strcmp(act, "building") == 0) village.villagers[id].activity = ACT_BUILDING;
        else if (strcmp(act, "tea") == 0) village.villagers[id].activity = ACT_TEA;
        else if (strcmp(act, "sleeping") == 0) village.villagers[id].activity = ACT_SLEEPING;
        else village.villagers[id].activity = ACT_RESTING;

        const char* thought = obj["thought"] | "";
        if (thought[0] != '\0') {
            strncpy(village.villagers[id].thought, thought, THOUGHT_LEN - 1);
            village.villagers[id].thought[THOUGHT_LEN - 1] = '\0';
        }
    }

    const char* latestChron = doc["latest_chronicle"] | "";
    if (latestChron[0] != '\0') {
        const ChronicleEntry* prev = getChronicleFromNewest(village, 0);
        if (!prev || strcmp(prev->text, latestChron) != 0) {
            addChronicle(village, latestChron);
        }
    }
    return true;
}

static bool tryFetchUrl(VillageState& village, const char* baseUrl) {
    if (!baseUrl || baseUrl[0] == '\0') return false;
    String url = String(baseUrl);
    while (url.endsWith("/")) url.remove(url.length() - 1);
    url += "/api/sync";

    HTTPClient http;
    http.setTimeout(3500);
    Serial.printf("[SYNC] Trying HTTP GET %s ...\n", url.c_str());
    if (!http.begin(url)) return false;
    int code = http.GET();
    if (code == 200) {
        String body = http.getString();
        http.end();
        if (applySyncJson(village, body)) {
            Serial.printf("[SYNC] Success from %s!\n", url.c_str());
            return true;
        }
    } else {
        Serial.printf("[SYNC] Unreachable (%d) at %s\n", code, url.c_str());
        http.end();
    }
    return false;
}

LinkMode runAutoSync(VillageState& village, const SyncConfig& cfg) {
    // --- TIER 1: Direct USB-PI handshake (zero Wi-Fi) ---
    Serial.println("[SYNC_REQ]");
    Serial.flush();
    unsigned long start = millis();
    String line;
    while (millis() - start < 1500) {
        while (Serial.available()) {
            char c = Serial.read();
            if (c == '\n') {
                line.trim();
                if (line == "pi-ack") {
                    Serial.println("[SYNC] Tier 1 detected: USB-PI host active (Wi-Fi skipped).");
                    return LINK_USB_PI;
                }
                line = "";
            } else if (c != '\r') {
                line += c;
            }
        }
        delay(10);
    }

    // --- TIER 2: Wi-Fi (Local Pi LAN -> Remote Cloud Run) ---
    if (cfg.wifiSsid[0] != '\0') {
        Serial.printf("[SYNC] Tier 2: Connecting Wi-Fi '%s' (6s timeout)...\n", cfg.wifiSsid);
        WiFi.mode(WIFI_STA);
        WiFi.begin(cfg.wifiSsid, cfg.wifiPass);
        unsigned long wStart = millis();
        while (WiFi.status() != WL_CONNECTED && (millis() - wStart) < 6000) {
            delay(150);
        }

        if (WiFi.status() == WL_CONNECTED) {
            Serial.printf("[SYNC] Wi-Fi connected (%s)\n", WiFi.localIP().toString().c_str());
            LinkMode result = LINK_OFFLINE;
            if (tryFetchUrl(village, cfg.piUrl)) {
                result = LINK_WIFI_PI;
            } else if (tryFetchUrl(village, cfg.cloudUrl)) {
                result = LINK_WIFI_CLOUD;
            }
            WiFi.disconnect(true);
            WiFi.mode(WIFI_OFF);
            if (result != LINK_OFFLINE) {
                return result;
            }
        } else {
            Serial.println("[SYNC] Wi-Fi timeout — powering radio off cleanly.");
            WiFi.disconnect(true);
            WiFi.mode(WIFI_OFF);
        }
    }

    // --- TIER 3: Graceful Offline Standalone Fallback ---
    Serial.println("[SYNC] Tier 3: Running OFFLINE on device LittleFS memory.");
    return LINK_OFFLINE;
}

} // namespace mossglen
