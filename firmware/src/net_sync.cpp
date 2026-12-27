#include "net_sync.h"
#include <ArduinoJson.h>
#include <DNSServer.h>
#include <HTTPClient.h>
#include <LittleFS.h>
#include <WebServer.h>
#include <WiFi.h>
#include <mbedtls/base64.h>
#include <string.h>
#include <time.h>

#if __has_include("secrets.h")
#include "secrets.h"
#endif

namespace mossglen {

constexpr const char* CONFIG_PATH = "/config.json";
constexpr const char* CUSTOM_META_PATH = "/custom_meta.json";

CustomSpriteSlot customSprites[MAX_CUSTOM_SPRITES] = {};

static uint8_t parseBuffType(const char* s) {
    if (!s) return BUFF_MOOD_BOOST;
    if (strcmp(s, "build_speed") == 0) return BUFF_BUILD_SPEED;
    if (strcmp(s, "rain_shield") == 0) return BUFF_RAIN_SHIELD;
    if (strcmp(s, "energy_rest") == 0) return BUFF_ENERGY_REST;
    if (strcmp(s, "night_work") == 0) return BUFF_NIGHT_WORK;
    return BUFF_MOOD_BOOST;
}

static void saveCustomSpritesMeta() {
    JsonDocument doc;
    JsonArray arr = doc.to<JsonArray>();
    for (int i = 0; i < MAX_CUSTOM_SPRITES; i++) {
        if (!customSprites[i].active) continue;
        JsonObject o = arr.add<JsonObject>();
        o["slot"] = i;
        o["x"] = customSprites[i].x;
        o["y"] = customSprites[i].y;
        o["name"] = customSprites[i].name;
        o["by"] = customSprites[i].by;
        o["buff"] = customSprites[i].buff;
        o["buff_type"] = customSprites[i].buffType;
    }
    File f = LittleFS.open(CUSTOM_META_PATH, "w");
    if (f) {
        serializeJson(doc, f);
        f.close();
    }
}

void loadCustomSprites() {
    memset(customSprites, 0, sizeof(customSprites));
    if (!LittleFS.exists(CUSTOM_META_PATH)) return;
    File f = LittleFS.open(CUSTOM_META_PATH, "r");
    if (!f) return;
    JsonDocument doc;
    if (deserializeJson(doc, f)) { f.close(); return; }
    f.close();

    for (JsonObject o : doc.as<JsonArray>()) {
        int slot = o["slot"] | -1;
        if (slot < 0 || slot >= MAX_CUSTOM_SPRITES) continue;
        char path[24];
        snprintf(path, sizeof(path), "/custom_%d.bin", slot);
        if (!LittleFS.exists(path)) continue;
        File bf = LittleFS.open(path, "r");
        if (!bf || bf.size() != CUSTOM_SPRITE_BYTES) {
            if (bf) bf.close();
            continue;
        }
        bf.read(customSprites[slot].bitmap, CUSTOM_SPRITE_BYTES);
        bf.close();
        customSprites[slot].active = true;
        customSprites[slot].x = o["x"] | 44;
        customSprites[slot].y = o["y"] | 178;
        strncpy(customSprites[slot].name, o["name"] | "AI Build", sizeof(customSprites[slot].name) - 1);
        strncpy(customSprites[slot].by, o["by"] | "AI", sizeof(customSprites[slot].by) - 1);
        strncpy(customSprites[slot].buff, o["buff"] | "Cozy perk", sizeof(customSprites[slot].buff) - 1);
        customSprites[slot].buffType = o["buff_type"] | 0;
    }
}

void clearCustomSprites() {
    memset(customSprites, 0, sizeof(customSprites));
    if (LittleFS.exists(CUSTOM_META_PATH)) LittleFS.remove(CUSTOM_META_PATH);
    for (int i = 0; i < MAX_CUSTOM_SPRITES; i++) {
        char path[24];
        snprintf(path, sizeof(path), "/custom_%d.bin", i);
        if (LittleFS.exists(path)) LittleFS.remove(path);
    }
}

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
    strncpy(cfg.tzPosix, "CST6CDT,M3.2.0,M11.1.0", sizeof(cfg.tzPosix) - 1);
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
    if (doc["tz_posix"].is<const char*>()) {
        strncpy(cfg.tzPosix, doc["tz_posix"].as<const char*>(), sizeof(cfg.tzPosix) - 1);
    }
    return true;
}

bool configSave(const SyncConfig& cfg) {
    JsonDocument doc;
    doc["wifi_ssid"] = cfg.wifiSsid;
    doc["wifi_pass"] = cfg.wifiPass;
    doc["pi_url"]    = cfg.piUrl;
    doc["cloud_url"] = cfg.cloudUrl;
    doc["tz_posix"]  = cfg.tzPosix;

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

    // Sync exact local desk clock from server if provided (works even if UDP NTP is blocked)
    if (doc["local_hour"].is<int>()) {
        int h = doc["local_hour"].as<int>();
        int m = doc["local_minute"] | 0;
        if (h >= 0 && h <= 23 && m >= 0 && m <= 59) {
            uint32_t currentDay = village.totalHours / 24;
            village.totalHours = currentDay * 24 + static_cast<uint32_t>(h);
            village.syncedMinute = static_cast<uint8_t>(m);
            village.ntpSynced = true;
            Serial.printf("[CLOCK] Synced desk time from server: %02d:%02d\n", h, m);
        }
    }

    // Sync real local weather from server (Open-Meteo)
    const char* wStr = doc["weather"] | "";
    if (strcmp(wStr, "RAIN") == 0) setWeatherOverride(village, WEATHER_RAIN);
    else if (strcmp(wStr, "CLOUDY") == 0) setWeatherOverride(village, WEATHER_CLOUDY);
    else if (strcmp(wStr, "BREEZY") == 0) setWeatherOverride(village, WEATHER_BREEZY);
    else if (strcmp(wStr, "CLEAR") == 0) setWeatherOverride(village, WEATHER_CLEAR);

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

    // Cache any AI-generated 64x64 1-bit building sprites (512 bytes each) into LittleFS
    JsonArray sprites = doc["custom_sprites"].as<JsonArray>();
    if (!sprites.isNull()) {
        bool anySaved = false;
        for (JsonObject sp : sprites) {
            int slot = sp["slot"] | -1;
            const char* b64 = sp["b64"] | "";
            if (slot < 0 || slot >= MAX_CUSTOM_SPRITES || b64[0] == '\0') continue;

            uint8_t decoded[CUSTOM_SPRITE_BYTES];
            size_t outLen = 0;
            int rc = mbedtls_base64_decode(
                decoded, sizeof(decoded), &outLen,
                reinterpret_cast<const unsigned char*>(b64), strlen(b64));
            if (rc == 0 && outLen == CUSTOM_SPRITE_BYTES) {
                memcpy(customSprites[slot].bitmap, decoded, CUSTOM_SPRITE_BYTES);
                customSprites[slot].active = true;
                customSprites[slot].x = sp["x"] | 44;
                customSprites[slot].y = sp["y"] | 178;
                strncpy(customSprites[slot].name, sp["name"] | "AI Build", sizeof(customSprites[slot].name) - 1);
                customSprites[slot].name[sizeof(customSprites[slot].name) - 1] = '\0';
                strncpy(customSprites[slot].by, sp["by"] | "AI", sizeof(customSprites[slot].by) - 1);
                customSprites[slot].by[sizeof(customSprites[slot].by) - 1] = '\0';
                strncpy(customSprites[slot].buff, sp["buff"] | "Cozy perk", sizeof(customSprites[slot].buff) - 1);
                customSprites[slot].buff[sizeof(customSprites[slot].buff) - 1] = '\0';
                customSprites[slot].buffType = parseBuffType(sp["buff_type"] | "mood_boost");

                char path[24];
                snprintf(path, sizeof(path), "/custom_%d.bin", slot);
                File bf = LittleFS.open(path, "w");
                if (bf) {
                    bf.write(decoded, CUSTOM_SPRITE_BYTES);
                    bf.close();
                }
                Serial.printf("[SPRITE] Cached AI building '%s' (slot %d, 512B)\n",
                              customSprites[slot].name, slot);
                anySaved = true;
            }
        }
        if (anySaved) {
            saveCustomSpritesMeta();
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

            // Sync real wall-clock time via NTP so morning/night matches your desk clock
            const char* tz = cfg.tzPosix[0] ? cfg.tzPosix : "CST6CDT,M3.2.0,M11.1.0";
            configTzTime(tz, "pool.ntp.org", "time.nist.gov");
            struct tm timeinfo;
            if (getLocalTime(&timeinfo, 3000)) {
                uint32_t currentDay = village.totalHours / 24;
                village.totalHours = currentDay * 24 + timeinfo.tm_hour;
                village.syncedMinute = timeinfo.tm_min;
                village.ntpSynced = true;
                Serial.printf("[NTP] Wall-clock synced: %02d:%02d (%s)\n",
                              timeinfo.tm_hour, timeinfo.tm_min, tz);
            } else {
                Serial.println("[NTP] Time sync skipped (timeout).");
            }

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

// --- On-Device Wi-Fi Setup Captive Portal ("Mossglen-Setup" @ 192.168.4.1) ---
static WebServer* portalServer = nullptr;
static DNSServer* portalDns = nullptr;
static SyncConfig* portalCfg = nullptr;
static bool portalSaved = false;
static String scannedOptionsHtml;

static String htmlEscape(const String& s) {
    String out;
    out.reserve(s.length() + 8);
    for (size_t i = 0; i < s.length(); i++) {
        char c = s[i];
        if (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else if (c == '"') out += "&quot;";
        else out += c;
    }
    return out;
}

static void handlePortalRoot() {
    if (!portalServer || !portalCfg) return;
    String curSsid  = htmlEscape(String(portalCfg->wifiSsid));
    String curPi    = htmlEscape(String(portalCfg->piUrl));
    String curCloud = htmlEscape(String(portalCfg->cloudUrl));

    String html = F(
        "<!doctype html><html><head><meta charset='utf-8'>"
        "<meta name='viewport' content='width=device-width,initial-scale=1'>"
        "<title>Mossglen Wi-Fi Setup</title>"
        "<style>body{font-family:ui-monospace,Menlo,sans-serif;max-width:440px;margin:24px auto;padding:0 16px;background:#f6f6f2;color:#111}"
        "h2{border-bottom:2px solid #111;padding-bottom:8px}label{display:block;margin-top:12px;font-weight:bold;font-size:13px}"
        "input,select,button{width:100%;box-sizing:border-box;padding:10px;margin-top:4px;border:2px solid #111;font-family:inherit;font-size:15px;background:#fff}"
        "button{background:#111;color:#fff;margin-top:18px;font-weight:bold;cursor:pointer}.hint{font-size:12px;color:#555;margin-top:4px}</style>"
        "</head><body><h2>MOSSGLEN // WI-FI SETUP</h2>"
        "<form method='POST' action='/save'>"
        "<label>Pick 2.4 GHz Wi-Fi Network</label>"
        "<select onchange=\"if(this.value)document.getElementById('ssid').value=this.value\">"
        "<option value=''>-- Select scanned network --</option>"
    );
    html += scannedOptionsHtml;
    html += F("</select><label>Wi-Fi Name (SSID)</label><input id='ssid' name='ssid' required value='");
    html += curSsid;
    html += F("'><label>Wi-Fi Password</label><input name='pass' type='password' placeholder='Leave blank if open network'>"
              "<div class='hint'>ESP32-S3 connects to 2.4 GHz Wi-Fi networks.</div>"
              "<label>Cloud / GCP VM Server URL</label><input name='cloud' value='");
    html += curCloud;
    html += F("' placeholder='http://136.64.249.209:8080'>"
              "<label>Local Raspberry Pi LAN URL (optional)</label><input name='pi' value='");
    html += curPi;
    html += F("' placeholder='http://mossglen.local:8080'>"
              "<button type='submit'>Save &amp; Sync Mossglen</button></form></body></html>");

    portalServer->send(200, "text/html", html);
}

static void handlePortalSave() {
    if (!portalServer || !portalCfg) return;
    String ssid  = portalServer->arg("ssid");
    String pass  = portalServer->arg("pass");
    String cloud = portalServer->arg("cloud");
    String pi    = portalServer->arg("pi");
    ssid.trim();
    cloud.trim();
    pi.trim();

    strncpy(portalCfg->wifiSsid, ssid.c_str(), sizeof(portalCfg->wifiSsid) - 1);
    portalCfg->wifiSsid[sizeof(portalCfg->wifiSsid) - 1] = '\0';
    strncpy(portalCfg->wifiPass, pass.c_str(), sizeof(portalCfg->wifiPass) - 1);
    portalCfg->wifiPass[sizeof(portalCfg->wifiPass) - 1] = '\0';
    strncpy(portalCfg->cloudUrl, cloud.c_str(), sizeof(portalCfg->cloudUrl) - 1);
    portalCfg->cloudUrl[sizeof(portalCfg->cloudUrl) - 1] = '\0';
    strncpy(portalCfg->piUrl, pi.c_str(), sizeof(portalCfg->piUrl) - 1);
    portalCfg->piUrl[sizeof(portalCfg->piUrl) - 1] = '\0';

    configSave(*portalCfg);
    portalServer->send(200, "text/html",
        "<!doctype html><html><body style='font-family:monospace;padding:24px'>"
        "<h2>Saved!</h2><p>Mossglen is closing setup mode and syncing over Wi-Fi now. "
        "You can close this page.</p></body></html>");
    delay(300);
    portalSaved = true;
}

void startWifiPortal(SyncConfig& cfg) {
    stopWifiPortal();
    portalCfg = &cfg;
    portalSaved = false;

    // Scan nearby 2.4 GHz networks before starting SoftAP
    Serial.println("[PORTAL] Scanning nearby 2.4 GHz Wi-Fi networks...");
    WiFi.mode(WIFI_STA);
    WiFi.disconnect();
    delay(100);
    int n = WiFi.scanNetworks(false, false);
    scannedOptionsHtml = "";
    for (int i = 0; i < n && i < 16; i++) {
        String s = WiFi.SSID(i);
        if (s.isEmpty()) continue;
        String esc = htmlEscape(s);
        scannedOptionsHtml += "<option value='" + esc + "'>" + esc + " (" + String(WiFi.RSSI(i)) + " dBm)</option>";
    }
    WiFi.scanDelete();

    WiFi.mode(WIFI_AP);
    WiFi.softAP("Mossglen-Setup");
    delay(150);
    IPAddress apIP = WiFi.softAPIP();
    Serial.printf("[PORTAL] AP 'Mossglen-Setup' live at http://%s\n", apIP.toString().c_str());

    portalDns = new DNSServer();
    portalDns->start(53, "*", apIP);

    portalServer = new WebServer(80);
    portalServer->on("/", HTTP_GET, handlePortalRoot);
    portalServer->on("/save", HTTP_POST, handlePortalSave);
    portalServer->onNotFound(handlePortalRoot); // Captive portal redirect
    portalServer->begin();
}

bool pollWifiPortal(SyncConfig& cfg) {
    (void)cfg;
    if (portalDns) portalDns->processNextRequest();
    if (portalServer) portalServer->handleClient();
    return portalSaved;
}

void stopWifiPortal() {
    if (portalServer) {
        portalServer->stop();
        delete portalServer;
        portalServer = nullptr;
    }
    if (portalDns) {
        portalDns->stop();
        delete portalDns;
        portalDns = nullptr;
    }
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_OFF);
    portalSaved = false;
}

} // namespace mossglen
