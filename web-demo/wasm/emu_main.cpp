#include <emscripten.h>
#include <Arduino.h>
#include <SPI.h>
#include "pins.h"
#include "sim.h"
#include "storage.h"
#include "net_sync.h"
#include "renderer.h"

SerialPort Serial;
EspInfo ESP;
SpiBus SPI;

// JS bridge callbacks invoked from C++ hardware shims
EM_JS(void, js_serial_log, (const char* msg), {
    if (window.__mossglenHost && window.__mossglenHost.onSerialLog) {
        window.__mossglenHost.onSerialLog(UTF8ToString(msg));
    }
});

EM_JS(void, js_play_tone, (int freq, int durMs), {
    if (window.__mossglenHost && window.__mossglenHost.onTone) {
        window.__mossglenHost.onTone(freq, durMs);
    }
});

EM_JS(void, js_on_frame_ready, (int isFullRefresh), {
    if (window.__mossglenHost && window.__mossglenHost.onFrameReady) {
        window.__mossglenHost.onFrameReady(Boolean(isFullRefresh));
    }
});

EM_JS(void, js_storage_save, (const uint8_t* ptr, int len), {
    if (window.__mossglenHost && window.__mossglenHost.onStorageSave) {
        var bytes = HEAPU8.slice(ptr, ptr + len);
        window.__mossglenHost.onStorageSave(bytes);
    }
});

EM_JS(void, js_storage_reset, (), {
    if (window.__mossglenHost && window.__mossglenHost.onStorageReset) {
        window.__mossglenHost.onStorageReset();
    }
});

EM_JS(uint32_t, js_millis, (), {
    return (typeof performance !== 'undefined' ? Math.floor(performance.now()) : Date.now()) >>> 0;
});

EM_JS(int, js_get_local_minute, (), {
    return new Date().getMinutes();
});

extern "C" {
    void em_serial_log(const char* msg) { js_serial_log(msg); }
    void em_play_tone(uint16_t freq, uint16_t durMs) { js_play_tone(freq, durMs); }
    void em_on_frame_ready(int isFullRefresh) { js_on_frame_ready(isFullRefresh); }
    uint32_t em_millis() { return js_millis(); }
}

namespace mossglen {

CustomSpriteSlot customSprites[MAX_CUSTOM_SPRITES];

const char* getLinkModeName(LinkMode m) {
    switch (m) {
        case LINK_OFFLINE:    return "OFFLINE";
        case LINK_USB_PI:     return "USB-EMU";
        case LINK_WIFI_PI:    return "WIFI-PI";
        case LINK_WIFI_CLOUD: return "WEB-SIM";
    }
    return "OFFLINE";
}

bool configLoad(SyncConfig& cfg) {
    memset(&cfg, 0, sizeof(cfg));
    strncpy(cfg.tzPosix, "PST8PDT,M3.2.0,M11.1.0", sizeof(cfg.tzPosix) - 1);
    return true;
}

bool configSave(const SyncConfig&) { return true; }

void configClear(SyncConfig& cfg) {
    memset(&cfg, 0, sizeof(cfg));
}

void configPrint(const SyncConfig& cfg) {
    Serial.printf("[CONFIG] Wi-Fi SSID: %s | Pi: %s | Cloud: %s\n",
                  cfg.wifiSsid[0] ? cfg.wifiSsid : "(none)",
                  cfg.piUrl[0] ? cfg.piUrl : "(none)",
                  cfg.cloudUrl[0] ? cfg.cloudUrl : "(none)");
}

void loadCustomSprites() {
    memset(customSprites, 0, sizeof(customSprites));
}

void clearCustomSprites() {
    memset(customSprites, 0, sizeof(customSprites));
}

LinkMode runAutoSync(VillageState& village, const SyncConfig&) {
    village.syncedMinute = static_cast<uint8_t>(js_get_local_minute());
    village.ntpSynced = true;
    Serial.println("[SYNC] Web Emulator synced browser clock (WEB-SIM).");
    return LINK_WIFI_CLOUD;
}

static bool portalActive = false;
void startWifiPortal(SyncConfig&) {
    portalActive = true;
    Serial.println("[WIFI] Captive portal preview active (press EXIT to return).");
}
bool pollWifiPortal(SyncConfig&) { return false; }
void stopWifiPortal() { portalActive = false; }

// LittleFS emulation backed by browser localStorage via JS host
bool storageInit() { return true; }
bool storageLoad(VillageState&) { return false; } // Loaded explicitly via emu_load_save()
bool storageSave(const VillageState& state) {
    js_storage_save(reinterpret_cast<const uint8_t*>(&state), static_cast<int>(sizeof(VillageState)));
    return true;
}
bool storageReset() {
    js_storage_reset();
    return true;
}

} // namespace mossglen

using namespace mossglen;

static DisplayType display(GxEPD2_420_SE0420NQ04(PIN_EPD_CS, PIN_EPD_DC, PIN_EPD_RST, PIN_EPD_BUSY));
static constexpr const char* EPD_DRIVER_NAME = "GxEPD2_420_SE0420NQ04 (UC8276C WebEmu)";

static VillageState village;
static SyncConfig syncCfg;
static UiState ui = {VIEW_DIORAMA, 0, 0, 0, 0, 0, "", 8, LINK_OFFLINE};

static constexpr unsigned long REAL_HOUR_MS = 3600000UL;
static constexpr unsigned long ANIM_STEP_MS = 8000UL;
static unsigned long lastSimTickMs  = 0;
static unsigned long lastAnimTickMs = 0;
static unsigned long lastMinTickMs  = 0;
static char stateJsonBuf[1024];

static void playChimeTone(uint16_t freq, uint16_t durMs) {
    if (!village.buzzerEnabled) return;
    tone(PIN_BUZZER, freq, durMs);
}

static void setToast(const char* msg) {
    strncpy(ui.toast, msg, sizeof(ui.toast) - 1);
    ui.toast[sizeof(ui.toast) - 1] = '\0';
}

static void redraw(bool forceFull = false) {
    renderScreen(display, village, ui, forceFull);
    ui.toast[0] = '\0';
}

static void triggerAutoSync(bool redrawAfter) {
    ui.linkMode = runAutoSync(village, syncCfg);
    storageSave(village);
    char msg[48];
    snprintf(msg, sizeof(msg), "Link: %s", getLinkModeName(ui.linkMode));
    setToast(msg);
    if (redrawAfter) {
        ui.view = VIEW_DIORAMA;
        redraw(true);
    }
}

static void handleInputAction(int btnIdx, bool isLongPress) {
    if (btnIdx == 4 && isLongPress) {
        ui.view = VIEW_DIORAMA;
        setToast("Full e-paper refresh complete.");
        playChimeTone(660, 40);
        redraw(true);
        return;
    }

    switch (ui.view) {
        case VIEW_DIORAMA:
            if (btnIdx == 0) { // UP
                ui.focusedVillager = (ui.focusedVillager + NUM_VILLAGERS - 1) % NUM_VILLAGERS;
                playChimeTone(520, 20);
                redraw(false);
            } else if (btnIdx == 2) { // DOWN
                ui.focusedVillager = (ui.focusedVillager + 1) % NUM_VILLAGERS;
                playChimeTone(480, 20);
                redraw(false);
            } else if (btnIdx == 1) { // CONF
                ui.view = VIEW_VILLAGER_CARD;
                ui.cardSelection = 0;
                playChimeTone(740, 25);
                redraw(false);
            } else if (btnIdx == 3) { // MENU
                ui.view = VIEW_MENU;
                ui.menuSelection = 0;
                playChimeTone(620, 25);
                redraw(false);
            } else if (btnIdx == 4) { // EXIT
                redraw(false);
            }
            break;

        case VIEW_VILLAGER_CARD:
            if (btnIdx == 0 || btnIdx == 2) {
                ui.cardSelection = (ui.cardSelection == 0) ? 1 : 0;
                playChimeTone(500, 15);
                redraw(false);
            } else if (btnIdx == 1) {
                bool ok = (ui.cardSelection == 0)
                              ? patronOfferTea(village, ui.focusedVillager)
                              : patronOfferPraise(village, ui.focusedVillager);
                if (ok) {
                    storageSave(village);
                    playChimeTone(880, 50);
                    ui.view = VIEW_DIORAMA;
                    setToast(ui.cardSelection == 0 ? "Shared warm tea!" : "Shared quiet praise!");
                } else {
                    playChimeTone(260, 40);
                }
                redraw(false);
            } else if (btnIdx == 4 || btnIdx == 3) {
                ui.view = VIEW_DIORAMA;
                playChimeTone(440, 18);
                redraw(false);
            }
            break;

        case VIEW_MENU:
            if (btnIdx == 0) {
                ui.menuSelection = (ui.menuSelection + 7) % 8;
                playChimeTone(520, 15);
                redraw(false);
            } else if (btnIdx == 2) {
                ui.menuSelection = (ui.menuSelection + 1) % 8;
                playChimeTone(480, 15);
                redraw(false);
            } else if (btnIdx == 1) {
                if (ui.menuSelection == 0) {
                    ui.view = VIEW_PROJECTS;
                    ui.voteSelection = 0;
                    playChimeTone(740, 22);
                    redraw(false);
                } else if (ui.menuSelection == 1) {
                    ui.view = VIEW_CHRONICLE;
                    ui.chronicleScroll = 0;
                    playChimeTone(740, 22);
                    redraw(false);
                } else if (ui.menuSelection == 2) {
                    ui.view = VIEW_ROSTER;
                    playChimeTone(740, 22);
                    redraw(false);
                } else if (ui.menuSelection == 3) {
                    if (patronRingChime(village)) {
                        storageSave(village);
                        playChimeTone(988, 60);
                        ui.view = VIEW_DIORAMA;
                        setToast("Wind-chime echoed across Mossglen!");
                    } else {
                        playChimeTone(260, 40);
                    }
                    redraw(false);
                } else if (ui.menuSelection == 4) {
                    village.motionEnabled = !village.motionEnabled;
                    storageSave(village);
                    playChimeTone(640, 20);
                    redraw(false);
                } else if (ui.menuSelection == 5) {
                    playChimeTone(780, 30);
                    triggerAutoSync(true);
                } else if (ui.menuSelection == 6) {
                    ui.view = VIEW_WIFI_SETUP;
                    playChimeTone(660, 25);
                    redraw(true);
                    startWifiPortal(syncCfg);
                } else if (ui.menuSelection == 7) {
                    ui.view = VIEW_CONFIRM_RESET;
                    ui.voteSelection = 0;
                    playChimeTone(580, 22);
                    redraw(false);
                }
            } else if (btnIdx == 4 || btnIdx == 3) {
                ui.view = VIEW_DIORAMA;
                playChimeTone(440, 18);
                redraw(false);
            }
            break;

        case VIEW_CONFIRM_RESET:
            if (btnIdx == 0 || btnIdx == 2) {
                ui.voteSelection = (ui.voteSelection == 0) ? 1 : 0;
                playChimeTone(500, 15);
                redraw(false);
            } else if (btnIdx == 1) {
                if (ui.voteSelection == 1) {
                    storageReset();
                    clearCustomSprites();
                    initVillage(village);
                    storageSave(village);
                    ui.view = VIEW_DIORAMA;
                    setToast("Fresh Mossglen village started!");
                    playChimeTone(660, 50);
                    redraw(true);
                } else {
                    ui.view = VIEW_MENU;
                    redraw(false);
                }
            } else if (btnIdx == 4 || btnIdx == 3) {
                ui.view = VIEW_MENU;
                redraw(false);
            }
            break;

        case VIEW_WIFI_SETUP:
            if (btnIdx == 4) {
                stopWifiPortal();
                ui.view = VIEW_DIORAMA;
                setToast("Wi-Fi setup cancelled.");
                redraw(false);
            }
            break;

        case VIEW_PROJECTS:
            if (village.debate.active) {
                if (btnIdx == 0 || btnIdx == 2) {
                    ui.voteSelection = (ui.voteSelection == 0) ? 1 : 0;
                    playChimeTone(500, 15);
                    redraw(false);
                } else if (btnIdx == 1) {
                    if (castPatronVote(village, ui.voteSelection)) {
                        storageSave(village);
                        playChimeTone(880, 60);
                        ui.view = VIEW_DIORAMA;
                        setToast("Patron vote cast! Stakes placed.");
                        redraw(true);
                    }
                } else if (btnIdx == 4) {
                    ui.view = VIEW_MENU;
                    redraw(false);
                }
            } else if (btnIdx == 0 || btnIdx == 2) {
                ui.voteSelection = (ui.voteSelection == 0) ? 1 : 0;
                playChimeTone(500, 15);
                redraw(false);
            } else if (btnIdx == 4 || btnIdx == 1) {
                ui.view = VIEW_MENU;
                redraw(false);
            }
            break;

        case VIEW_CHRONICLE:
            if (btnIdx == 0 && ui.chronicleScroll > 0) {
                ui.chronicleScroll--;
                playChimeTone(520, 12);
                redraw(false);
            } else if (btnIdx == 2 && ui.chronicleScroll + 8 < village.chronicleCount) {
                ui.chronicleScroll++;
                playChimeTone(480, 12);
                redraw(false);
            } else if (btnIdx == 4) {
                ui.view = VIEW_MENU;
                redraw(false);
            }
            break;

        case VIEW_ROSTER:
            if (btnIdx == 0) {
                ui.focusedVillager = (ui.focusedVillager + NUM_VILLAGERS - 1) % NUM_VILLAGERS;
                playChimeTone(520, 15);
                redraw(false);
            } else if (btnIdx == 2) {
                ui.focusedVillager = (ui.focusedVillager + 1) % NUM_VILLAGERS;
                playChimeTone(480, 15);
                redraw(false);
            } else if (btnIdx == 1) {
                ui.view = VIEW_VILLAGER_CARD;
                ui.cardSelection = 0;
                playChimeTone(740, 22);
                redraw(false);
            } else if (btnIdx == 4) {
                ui.view = VIEW_MENU;
                redraw(false);
            }
            break;
    }
}

static void handleSerialCommand(String cmd) {
    cmd.trim();
    if (cmd.isEmpty()) return;

    if (cmd == "help") {
        Serial.println("Mossglen USB Console Commands:");
        Serial.println("  status | state                 - print hardware & village status");
        Serial.println("  jump <N>h | jump <N>d          - advance simulation (e.g. 'jump 12h', 'jump 3d')");
        Serial.println("  vote 1 | vote 2                - cast Patron vote on active debate");
        Serial.println("  weather clear|cloudy|rain|breezy");
        Serial.println("  tea | praise | chime           - trigger Patron actions");
        Serial.println("  view diorama|menu|projects|chronicle|roster");
        Serial.println("  agent <id> <act> <thought>     - inject villager state (0..4)");
        Serial.println("  chronicle <text>               - append Chronicle entry");
        Serial.println("  step | motion on|off           - step or toggle live villager movement");
        Serial.println("  refresh                        - force full e-paper refresh");
        Serial.println("  reset                          - reset village back to Week 1 Day 1");
    } else if (cmd == "ping") {
        Serial.println("pong");
    } else if (cmd == "status" || cmd == "state") {
        Serial.printf("Driver: %s | Link: %s | Flash: %uMB | PSRAM: %uKB\n",
                      EPD_DRIVER_NAME,
                      getLinkModeName(ui.linkMode),
                      (unsigned)(ESP.getFlashChipSize() / (1024 * 1024)),
                      (unsigned)(ESP.getPsramSize() / 1024));
        printStateSummary(village);
    } else if (cmd.startsWith("jump ")) {
        String arg = cmd.substring(5);
        arg.trim();
        uint32_t hours = 0;
        if (arg.endsWith("d") || arg.endsWith("D")) {
            hours = arg.substring(0, arg.length() - 1).toInt() * 24;
        } else if (arg.endsWith("h") || arg.endsWith("H")) {
            hours = arg.substring(0, arg.length() - 1).toInt();
        } else {
            hours = arg.toInt();
        }
        if (hours > 0 && hours <= 2000) {
            Serial.printf("[SIM] Jumping forward +%lu hours...\n", (unsigned long)hours);
            advanceHours(village, hours);
            storageSave(village);
            ui.view = VIEW_DIORAMA;
            redraw(true);
            printStateSummary(village);
        } else {
            Serial.println("Usage: jump 12h  or  jump 3d (max 2000h)");
        }
    } else if (cmd == "vote 1" || cmd == "vote 2") {
        uint8_t idx = (cmd == "vote 1") ? 0 : 1;
        if (castPatronVote(village, idx)) {
            storageSave(village);
            ui.view = VIEW_DIORAMA;
            setToast("Patron vote cast via USB!");
            playChimeTone(880, 60);
            redraw(true);
            printStateSummary(village);
        } else {
            Serial.println("No active proposal debate right now.");
        }
    } else if (cmd.startsWith("weather ")) {
        String w = cmd.substring(8);
        w.trim();
        w.toLowerCase();
        if (w == "clear") setWeatherOverride(village, WEATHER_CLEAR);
        else if (w == "cloudy") setWeatherOverride(village, WEATHER_CLOUDY);
        else if (w == "rain") setWeatherOverride(village, WEATHER_RAIN);
        else if (w == "breezy") setWeatherOverride(village, WEATHER_BREEZY);
        else { Serial.println("Unknown weather. Use clear|cloudy|rain|breezy."); return; }
        storageSave(village);
        redraw(false);
        Serial.printf("[SIM] Weather set to %s.\n", getWeatherName(static_cast<Weather>(village.weather)));
    } else if (cmd == "tea") {
        if (patronOfferTea(village, ui.focusedVillager)) {
            storageSave(village);
            playChimeTone(880, 50);
            setToast("Shared warm tea!");
            redraw(false);
            Serial.println("[PATRON] Tea shared.");
        } else {
            Serial.println("[PATRON] Tea is on cooldown.");
        }
    } else if (cmd == "praise") {
        if (patronOfferPraise(village, ui.focusedVillager)) {
            storageSave(village);
            playChimeTone(880, 50);
            setToast("Shared quiet praise!");
            redraw(false);
            Serial.println("[PATRON] Praise shared.");
        } else {
            Serial.println("[PATRON] Praise is on cooldown.");
        }
    } else if (cmd == "chime") {
        if (patronRingChime(village)) {
            storageSave(village);
            playChimeTone(988, 60);
            setToast("Wind-chime echoed across Mossglen!");
            redraw(false);
            Serial.println("[PATRON] Wind-chime rung.");
        } else {
            Serial.println("[PATRON] Wind-chime is on cooldown.");
        }
    } else if (cmd.startsWith("view ")) {
        String v = cmd.substring(5);
        v.trim();
        v.toLowerCase();
        if (v == "diorama") ui.view = VIEW_DIORAMA;
        else if (v == "menu") ui.view = VIEW_MENU;
        else if (v == "projects") ui.view = VIEW_PROJECTS;
        else if (v == "chronicle") ui.view = VIEW_CHRONICLE;
        else if (v == "roster") ui.view = VIEW_ROSTER;
        else { Serial.println("Views: diorama|menu|projects|chronicle|roster"); return; }
        redraw(false);
    } else if (cmd.startsWith("agent ")) {
        int sp1 = cmd.indexOf(' ', 6);
        int sp2 = (sp1 > 0) ? cmd.indexOf(' ', sp1 + 1) : -1;
        if (sp1 > 0 && sp2 > sp1) {
            int id = cmd.substring(6, sp1).toInt();
            String actStr = cmd.substring(sp1 + 1, sp2);
            String thought = cmd.substring(sp2 + 1);
            actStr.toLowerCase();
            thought.trim();
            if (id >= 0 && id < NUM_VILLAGERS) {
                if (actStr == "building") village.villagers[id].activity = ACT_BUILDING;
                else if (actStr == "tea") village.villagers[id].activity = ACT_TEA;
                else if (actStr == "sleeping") village.villagers[id].activity = ACT_SLEEPING;
                else village.villagers[id].activity = ACT_RESTING;
                strncpy(village.villagers[id].thought, thought.c_str(), THOUGHT_LEN - 1);
                village.villagers[id].thought[THOUGHT_LEN - 1] = '\0';
                redraw(false);
                Serial.printf("[AGENT] Updated %s (%s): %s\n",
                              VILLAGER_DEFS[id].name, actStr.c_str(), village.villagers[id].thought);
            }
        }
    } else if (cmd.startsWith("chronicle ")) {
        String text = cmd.substring(10);
        text.trim();
        if (!text.isEmpty()) {
            addChronicle(village, text.c_str());
            storageSave(village);
            redraw(false);
            Serial.printf("[AGENT] Chronicle: %s\n", text.c_str());
        }
    } else if (cmd == "sync") {
        triggerAutoSync(true);
    } else if (cmd == "step") {
        stepVillagerMotion(village);
        redraw(false);
        Serial.println("[ANIM] Stepped villager motion.");
    } else if (cmd == "motion on" || cmd == "motion off") {
        village.motionEnabled = (cmd == "motion on");
        storageSave(village);
        redraw(false);
        Serial.printf("[ANIM] Live motion %s.\n", village.motionEnabled ? "ON" : "PAUSED");
    } else if (cmd == "refresh") {
        redraw(true);
        Serial.println("[EPD] Full refresh complete.");
    } else if (cmd == "reset") {
        storageReset();
        clearCustomSprites();
        initVillage(village);
        storageSave(village);
        ui.view = VIEW_DIORAMA;
        setToast("Fresh Mossglen village started!");
        redraw(true);
        printStateSummary(village);
    } else {
        Serial.printf("Unknown command '%s' (type 'help')\n", cmd.c_str());
    }
}

extern "C" {

EMSCRIPTEN_KEEPALIVE
int emu_get_save_size() {
    return static_cast<int>(sizeof(VillageState));
}

EMSCRIPTEN_KEEPALIVE
void emu_init(const uint8_t* savedBytes, int savedLen) {
    Serial.println("[MOSSGLEN] Booting CrowPanel 4.2\" ESP32-S3 WebAssembly Emulator...");
    display.init(115200, true, 50, false);
    display.setRotation(0);
    configLoad(syncCfg);
    loadCustomSprites();

    bool loaded = false;
    if (savedBytes && savedLen == static_cast<int>(sizeof(VillageState))) {
        VillageState tmp;
        memcpy(&tmp, savedBytes, sizeof(VillageState));
        if (tmp.magic == 0x4D4F5353 && tmp.version == 3) {
            village = tmp;
            loaded = true;
            Serial.println("[STORAGE] Restored saved Mossglen village from browser LittleFS.");
        }
    }
    if (!loaded) {
        Serial.println("[STORAGE] Starting fresh Mossglen village (Week 1, Day 1).");
        initVillage(village);
        storageSave(village);
    }

    ui.linkMode = LINK_WIFI_CLOUD;
    village.syncedMinute = static_cast<uint8_t>(js_get_local_minute());
    village.ntpSynced = true;

    lastSimTickMs = millis();
    lastAnimTickMs = lastSimTickMs;
    lastMinTickMs = lastSimTickMs;

    redraw(true);
    printStateSummary(village);
    Serial.println("[MOSSGLEN] Ready! Use the hardware controls or type 'help' below.");
}

EMSCRIPTEN_KEEPALIVE
void emu_button(int btnIdx, int isLongPress) {
    if (btnIdx < 0 || btnIdx > 4) return;
    static const char* names[5] = {"UP", "CONF", "DOWN", "MENU", "EXIT"};
    Serial.printf("[INPUT] %s%s\n", names[btnIdx], isLongPress ? " (LONG)" : "");
    handleInputAction(btnIdx, isLongPress != 0);
}

EMSCRIPTEN_KEEPALIVE
void emu_serial_cmd(const char* cmd) {
    if (!cmd) return;
    handleSerialCommand(String(cmd));
}

EMSCRIPTEN_KEEPALIVE
void emu_tick() {
    unsigned long now = millis();
    if (village.ntpSynced && (now - lastMinTickMs >= 60000UL)) {
        lastMinTickMs = now;
        village.syncedMinute = static_cast<uint8_t>(js_get_local_minute());
    }
    if (now - lastSimTickMs >= REAL_HOUR_MS) {
        lastSimTickMs = now;
        advanceHours(village, 1);
        storageSave(village);
        if (ui.view == VIEW_DIORAMA) redraw(false);
    }
    if (village.motionEnabled && ui.view == VIEW_DIORAMA && (now - lastAnimTickMs >= ANIM_STEP_MS)) {
        lastAnimTickMs = now;
        stepVillagerMotion(village);
        redraw(false);
    }
}

EMSCRIPTEN_KEEPALIVE
const uint8_t* emu_get_fb() {
    return display.fb;
}

EMSCRIPTEN_KEEPALIVE
void emu_set_buzzer(int enabled) {
    village.buzzerEnabled = (enabled != 0);
    storageSave(village);
}

EMSCRIPTEN_KEEPALIVE
const char* emu_get_state_json() {
    snprintf(
        stateJsonBuf, sizeof(stateJsonBuf),
        "{\"view\":%u,\"week\":%u,\"day\":%u,\"hour\":%u,\"minute\":%u,"
        "\"season\":\"%s\",\"weather\":\"%s\",\"landmarks\":%d,\"debate\":%s,"
        "\"motion\":%s,\"buzzer\":%s,\"partialCount\":%u,\"focused\":%u}",
        ui.view,
        getWeek(village),
        getDayOfWeek(village),
        getHourOfDay(village),
        village.ntpSynced ? village.syncedMinute : 0,
        getSeasonName(getSeason(village)),
        getWeatherName(static_cast<Weather>(village.weather)),
        countCompletedLandmarks(village),
        village.debate.active ? "true" : "false",
        village.motionEnabled ? "true" : "false",
        village.buzzerEnabled ? "true" : "false",
        ui.partialRefreshCount,
        ui.focusedVillager
    );
    return stateJsonBuf;
}

} // extern "C"
