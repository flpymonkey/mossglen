#include <Arduino.h>
#include <SPI.h>
#include "pins.h"
#include "sim.h"
#include "storage.h"
#include "net_sync.h"
#include "renderer.h"

using namespace mossglen;

#if MOSSGLEN_EPD_SSD1683
DisplayType display(GxEPD2_420_GDEY042T81(PIN_EPD_CS, PIN_EPD_DC, PIN_EPD_RST, PIN_EPD_BUSY));
constexpr const char* EPD_DRIVER_NAME = "GxEPD2_420_GDEY042T81 (SSD1683)";
#else
DisplayType display(GxEPD2_420_SE0420NQ04(PIN_EPD_CS, PIN_EPD_DC, PIN_EPD_RST, PIN_EPD_BUSY));
constexpr const char* EPD_DRIVER_NAME = "GxEPD2_420_SE0420NQ04 (UC8276C)";
#endif

VillageState village;
SyncConfig syncCfg;
UiState ui = {VIEW_DIORAMA, 0, 0, 0, 0, 0, "", 8, LINK_OFFLINE}; // force full refresh on boot

struct ButtonInput {
    const char* name;
    int pin;
    bool pressed;
    unsigned long changedMs;
    bool longHandled;
};

ButtonInput inputs[5] = {
    {"UP",   PIN_BTN_UP,   false, 0, false},
    {"CONF", PIN_BTN_CONF, false, 0, false},
    {"DOWN", PIN_BTN_DOWN, false, 0, false},
    {"MENU", PIN_BTN_MENU, false, 0, false},
    {"EXIT", PIN_BTN_EXIT, false, 0, false},
};

constexpr unsigned long REAL_HOUR_MS          = 3600000UL;
constexpr unsigned long AUTO_SYNC_INTERVAL_MS = 3UL * 3600000UL; // Auto Wi-Fi + NTP sync every 3 hours
constexpr unsigned long ANIM_STEP_MS          = 8000UL;          // Villager walk/work step every 8s on diorama
unsigned long lastSimTickMs = 0;
unsigned long lastAutoSyncMs = 0;
unsigned long lastAnimTickMs = 0;
unsigned long lastMinTickMs = 0;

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
    lastAutoSyncMs = millis();
    ui.linkMode = runAutoSync(village, syncCfg);
    if (ui.linkMode == LINK_WIFI_PI || ui.linkMode == LINK_WIFI_CLOUD || village.ntpSynced) {
        storageSave(village);
    }
    char msg[48];
    snprintf(msg, sizeof(msg), "Link: %s", getLinkModeName(ui.linkMode));
    setToast(msg);
    if (redrawAfter) {
        ui.view = VIEW_DIORAMA;
        redraw(true);
    }
}

static void handleInputAction(int btnIdx, bool isLongPress) {
    // Long-press EXIT always forces a crisp full refresh back to diorama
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
                redraw(false);
            }
            break;

        case VIEW_MENU:
            if (btnIdx == 0) {
                ui.menuSelection = (ui.menuSelection + 7) % 8;
                redraw(false);
            } else if (btnIdx == 2) {
                ui.menuSelection = (ui.menuSelection + 1) % 8;
                redraw(false);
            } else if (btnIdx == 1) {
                if (ui.menuSelection == 0) {
                    ui.view = VIEW_PROJECTS;
                    ui.voteSelection = 0;
                    redraw(false);
                } else if (ui.menuSelection == 1) {
                    ui.view = VIEW_CHRONICLE;
                    ui.chronicleScroll = 0;
                    redraw(false);
                } else if (ui.menuSelection == 2) {
                    ui.view = VIEW_ROSTER;
                    redraw(false);
                } else if (ui.menuSelection == 3) {
                    if (patronRingChime(village)) {
                        storageSave(village);
                        playChimeTone(988, 60);
                        ui.view = VIEW_DIORAMA;
                        setToast("Wind-chime echoed across Mossglen!");
                    }
                    redraw(false);
                } else if (ui.menuSelection == 4) {
                    village.motionEnabled = !village.motionEnabled;
                    storageSave(village);
                    redraw(false);
                } else if (ui.menuSelection == 5) {
                    triggerAutoSync(true);
                } else if (ui.menuSelection == 6) {
                    ui.view = VIEW_WIFI_SETUP;
                    redraw(true);
                    startWifiPortal(syncCfg);
                } else if (ui.menuSelection == 7) {
                    ui.view = VIEW_CONFIRM_RESET;
                    ui.voteSelection = 0; // default to Cancel
                    redraw(false);
                }
            } else if (btnIdx == 4 || btnIdx == 3) {
                ui.view = VIEW_DIORAMA;
                redraw(false);
            }
            break;

        case VIEW_CONFIRM_RESET:
            if (btnIdx == 0 || btnIdx == 2) {
                ui.voteSelection = (ui.voteSelection == 0) ? 1 : 0;
                redraw(false);
            } else if (btnIdx == 1) {
                if (ui.voteSelection == 1) {
                    storageReset();
                    clearCustomSprites();
                    initVillage(village);
                    storageSave(village);
                    ui.view = VIEW_DIORAMA;
                    setToast("Fresh Mossglen village started!");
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
            if (btnIdx == 4) { // EXIT cancels Wi-Fi setup portal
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
                redraw(false);
            } else if (btnIdx == 4 || btnIdx == 1) {
                ui.view = VIEW_MENU;
                redraw(false);
            }
            break;

        case VIEW_CHRONICLE:
            if (btnIdx == 0 && ui.chronicleScroll > 0) {
                ui.chronicleScroll--;
                redraw(false);
            } else if (btnIdx == 2 && ui.chronicleScroll + 8 < village.chronicleCount) {
                ui.chronicleScroll++;
                redraw(false);
            } else if (btnIdx == 4) {
                ui.view = VIEW_MENU;
                redraw(false);
            }
            break;

        case VIEW_ROSTER:
            if (btnIdx == 0) {
                ui.focusedVillager = (ui.focusedVillager + NUM_VILLAGERS - 1) % NUM_VILLAGERS;
                redraw(false);
            } else if (btnIdx == 2) {
                ui.focusedVillager = (ui.focusedVillager + 1) % NUM_VILLAGERS;
                redraw(false);
            } else if (btnIdx == 1) {
                ui.view = VIEW_VILLAGER_CARD;
                ui.cardSelection = 0;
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
        Serial.println("  agent <id> <act> <thought>     - inject Gemini agent state (0..4)");
        Serial.println("  chronicle <text>               - append Chronicle entry");
        Serial.println("  apply                          - save & redraw after agent sync");
        Serial.println("  sync                           - run 3-tier auto-detect sync (USB-PI -> Wi-Fi -> Offline)");
        Serial.println("  config                         - view / edit Wi-Fi & server URLs in LittleFS");
        Serial.println("  config wifi <ssid> <pass>      - save Wi-Fi credentials");
        Serial.println("  config pi <url>                - save local Raspberry Pi / Mac server URL");
        Serial.println("  config cloud <url>             - save remote Cloud Run server URL");
        Serial.println("  config clear                   - clear Wi-Fi & server URLs (Offline/USB only)");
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
            setToast("Shared warm tea!");
            redraw(false);
            Serial.println("[PATRON] Tea shared.");
        } else {
            Serial.println("[PATRON] Tea is on cooldown.");
        }
    } else if (cmd == "praise") {
        if (patronOfferPraise(village, ui.focusedVillager)) {
            storageSave(village);
            setToast("Shared quiet praise!");
            redraw(false);
            Serial.println("[PATRON] Praise shared.");
        } else {
            Serial.println("[PATRON] Praise is on cooldown.");
        }
    } else if (cmd == "chime") {
        if (patronRingChime(village)) {
            storageSave(village);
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
        // Format: agent <id 0..4> <building|resting|tea|sleeping> <thought...>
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
                Serial.printf("[AGENT] Updated %s (%s): %s\n",
                              VILLAGER_DEFS[id].name, actStr.c_str(), village.villagers[id].thought);
            }
        }
    } else if (cmd.startsWith("chronicle ")) {
        String text = cmd.substring(10);
        text.trim();
        if (!text.isEmpty()) {
            addChronicle(village, text.c_str());
            Serial.printf("[AGENT] Chronicle: %s\n", text.c_str());
        }
    } else if (cmd == "sync") {
        triggerAutoSync(true);
    } else if (cmd == "pi-ack") {
        ui.linkMode = LINK_USB_PI;
        Serial.println("[SYNC] USB-PI host acknowledged.");
    } else if (cmd == "config") {
        configPrint(syncCfg);
    } else if (cmd == "config clear") {
        configClear(syncCfg);
        ui.linkMode = LINK_OFFLINE;
        configPrint(syncCfg);
    } else if (cmd.startsWith("config wifi ")) {
        String rest = cmd.substring(12);
        rest.trim();
        int sp = rest.indexOf(' ');
        if (sp > 0) {
            String ssid = rest.substring(0, sp);
            String pass = rest.substring(sp + 1);
            ssid.trim();
            pass.trim();
            strncpy(syncCfg.wifiSsid, ssid.c_str(), sizeof(syncCfg.wifiSsid) - 1);
            syncCfg.wifiSsid[sizeof(syncCfg.wifiSsid) - 1] = '\0';
            strncpy(syncCfg.wifiPass, pass.c_str(), sizeof(syncCfg.wifiPass) - 1);
            syncCfg.wifiPass[sizeof(syncCfg.wifiPass) - 1] = '\0';
            configSave(syncCfg);
            configPrint(syncCfg);
        } else {
            Serial.println("Usage: config wifi <ssid> <password>");
        }
    } else if (cmd.startsWith("config pi ")) {
        String url = cmd.substring(10);
        url.trim();
        strncpy(syncCfg.piUrl, url.c_str(), sizeof(syncCfg.piUrl) - 1);
        syncCfg.piUrl[sizeof(syncCfg.piUrl) - 1] = '\0';
        configSave(syncCfg);
        configPrint(syncCfg);
    } else if (cmd.startsWith("config cloud ")) {
        String url = cmd.substring(13);
        url.trim();
        strncpy(syncCfg.cloudUrl, url.c_str(), sizeof(syncCfg.cloudUrl) - 1);
        syncCfg.cloudUrl[sizeof(syncCfg.cloudUrl) - 1] = '\0';
        configSave(syncCfg);
        configPrint(syncCfg);
    } else if (cmd == "apply") {
        storageSave(village);
        ui.linkMode = LINK_USB_PI;
        ui.view = VIEW_DIORAMA;
        setToast("Synced via USB-PI!");
        redraw(true);
        Serial.println("[AGENT] Applied & refreshed display.");
    } else if (cmd == "step") {
        stepVillagerMotion(village);
        redraw(false);
        Serial.println("[ANIM] Stepped villager motion.");
    } else if (cmd == "motion on" || cmd == "motion off") {
        village.motionEnabled = (cmd == "motion on");
        storageSave(village);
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

void setup() {
    Serial.begin(115200);
    delay(350);
    Serial.println("\n[MOSSGLEN] Booting Phase 2 firmware...");

    for (auto& btn : inputs) {
        pinMode(btn.pin, INPUT_PULLUP);
    }

    // Power on e-paper rail before SPI init
    pinMode(PIN_EPD_PWR, OUTPUT);
    digitalWrite(PIN_EPD_PWR, HIGH);
    delay(60);

    SPI.begin(PIN_EPD_CLK, -1, PIN_EPD_MOSI, PIN_EPD_CS);
    display.init(115200, true, 50, false);
    display.setRotation(0);

    storageInit();
    configLoad(syncCfg);
    loadCustomSprites();
    if (!storageLoad(village)) {
        Serial.println("[STORAGE] Starting new Mossglen village (Week 1, Day 1).");
        initVillage(village);
        storageSave(village);
    } else {
        Serial.println("[STORAGE] Loaded saved Mossglen village from LittleFS.");
    }

    triggerAutoSync(false);
    lastSimTickMs = millis();
    lastAutoSyncMs = lastSimTickMs;
    lastAnimTickMs = lastSimTickMs;
    lastMinTickMs = lastSimTickMs;
    redraw(true);
    printStateSummary(village);
    Serial.println("[MOSSGLEN] Ready! Type 'help' for USB serial commands.");
}

void loop() {
    const unsigned long now = millis();

    // Handle active on-device Wi-Fi Setup Captive Portal
    if (ui.view == VIEW_WIFI_SETUP) {
        if (pollWifiPortal(syncCfg)) {
            stopWifiPortal();
            triggerAutoSync(true);
        }
    }

    // Keep wall-clock minute ticking smoothly between NTP syncs
    if (village.ntpSynced && (now - lastMinTickMs >= 60000UL)) {
        lastMinTickMs += 60000UL;
        village.syncedMinute = (village.syncedMinute + 1) % 60;
    }

    // Real-time slow-burn progression (1 real hour = 1 sim hour)
    if (now - lastSimTickMs >= REAL_HOUR_MS) {
        lastSimTickMs += REAL_HOUR_MS;
        advanceHours(village, 1);
        storageSave(village);
        if (ui.view == VIEW_DIORAMA) {
            redraw(false);
        }
    }

    // Automatic Wi-Fi + NTP sync every 3 hours (outside Wi-Fi setup portal)
    if (ui.view != VIEW_WIFI_SETUP && (now - lastAutoSyncMs >= AUTO_SYNC_INTERVAL_MS)) {
        Serial.println("[SYNC] Scheduled 3-hour auto-sync triggered.");
        triggerAutoSync(ui.view == VIEW_DIORAMA);
    }

    // Live villager walk/work animation on diorama (~0.6s partial refresh every 8s)
    if (village.motionEnabled && ui.view == VIEW_DIORAMA && (now - lastAnimTickMs >= ANIM_STEP_MS)) {
        lastAnimTickMs = now;
        stepVillagerMotion(village);
        redraw(false);
    }

    // Debounced button & rotary dial handling (+ long-press EXIT)
    for (int i = 0; i < 5; i++) {
        bool isDown = (digitalRead(inputs[i].pin) == LOW);
        if (isDown != inputs[i].pressed && (now - inputs[i].changedMs) > 40) {
            inputs[i].changedMs = now;
            inputs[i].pressed = isDown;
            if (isDown) {
                inputs[i].longHandled = false;
                if (i != 4) { // Non-EXIT acts immediately on press
                    Serial.printf("[INPUT] %s\n", inputs[i].name);
                    handleInputAction(i, false);
                }
            } else {
                // EXIT acts on release if not already handled as long-press
                if (i == 4 && !inputs[i].longHandled) {
                    Serial.println("[INPUT] EXIT");
                    handleInputAction(4, false);
                }
            }
        } else if (i == 4 && inputs[i].pressed && !inputs[i].longHandled && (now - inputs[i].changedMs) > 900) {
            inputs[i].longHandled = true;
            Serial.println("[INPUT] EXIT (LONG PRESS -> Full Refresh)");
            handleInputAction(4, true);
        }
    }

    // USB Serial console
    if (Serial.available()) {
        String line = Serial.readStringUntil('\n');
        handleSerialCommand(line);
    }
}
