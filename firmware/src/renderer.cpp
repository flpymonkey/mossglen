#include "renderer.h"
#include <stdio.h>
#include <string.h>

namespace mossglen {

// 4x4 Bayer ordered dithering matrix (0..15)
static const uint8_t BAYER4[4][4] = {
    { 0,  8,  2, 10},
    {12,  4, 14,  6},
    { 3, 11,  1,  9},
    {15,  7, 13,  5},
};

static void fillDitherRect(DisplayType& d, int16_t x, int16_t y, int16_t w, int16_t h, uint8_t level0to16) {
    for (int16_t py = y; py < y + h; py++) {
        if (py < 0 || py >= 300) continue;
        for (int16_t px = x; px < x + w; px++) {
            if (px < 0 || px >= 400) continue;
            bool black = (BAYER4[py & 3][px & 3] < level0to16);
            d.drawPixel(px, py, black ? GxEPD_BLACK : GxEPD_WHITE);
        }
    }
}

static void drawProgressBar(DisplayType& d, int16_t x, int16_t y, int16_t w, int16_t h, int pct) {
    pct = constrain(pct, 0, 100);
    d.fillRect(x, y, w, h, GxEPD_WHITE);
    d.drawRect(x, y, w, h, GxEPD_BLACK);
    int16_t fillW = ((w - 4) * pct) / 100;
    if (fillW > 0) {
        d.fillRect(x + 2, y + 2, fillW, h - 4, GxEPD_BLACK);
    }
}

static void drawTopBar(DisplayType& d, const VillageState& state) {
    d.fillRect(0, 0, 400, 22, GxEPD_BLACK);
    d.setTextColor(GxEPD_WHITE);
    d.setTextSize(1);
    d.setCursor(8, 7);
    uint8_t dispMin = state.ntpSynced ? state.syncedMinute : 0;
    d.printf("MOSSGLEN  W%u D%u %02u:%02u",
             getWeek(state), getDayOfWeek(state), getHourOfDay(state), dispMin);

    if (state.debate.active) {
        // High-contrast inverted alert pill
        d.fillRect(254, 3, 140, 16, GxEPD_WHITE);
        d.setTextColor(GxEPD_BLACK);
        d.setCursor(264, 7);
        d.print("! VOTE IN MENU !");
    } else {
        d.setTextColor(GxEPD_WHITE);
        d.setCursor(246, 7);
        d.printf("%s  %s  %d/9",
                 getSeasonName(getSeason(state)),
                 getWeatherName(static_cast<Weather>(state.weather)),
                 countCompletedLandmarks(state));
    }
}

static void drawSkyAndWeather(DisplayType& d, const VillageState& state) {
    bool night = isNight(state);
    Weather w = static_cast<Weather>(state.weather);
    Season s = getSeason(state);

    // Subtle sky dithering
    if (night) {
        fillDitherRect(d, 0, 22, 400, 96, 12);
        // Crescent moon & stars
        d.fillCircle(342, 48, 11, GxEPD_WHITE);
        d.fillCircle(347, 45, 9, GxEPD_BLACK);
        const int16_t stars[][2] = {{42,38},{88,52},{134,34},{195,46},{248,36},{292,54},{372,36}};
        for (auto& st : stars) {
            d.drawPixel(st[0], st[1], GxEPD_WHITE);
            d.drawPixel(st[0]+1, st[1], GxEPD_WHITE);
            d.drawPixel(st[0], st[1]+1, GxEPD_WHITE);
        }
    } else {
        uint8_t skyLevel = (w == WEATHER_CLOUDY || w == WEATHER_RAIN) ? 3 : 1;
        fillDitherRect(d, 0, 22, 400, 96, skyLevel);
        // Sun
        if (w == WEATHER_CLEAR || w == WEATHER_BREEZY) {
            d.fillCircle(344, 48, 10, GxEPD_WHITE);
            d.drawCircle(344, 48, 10, GxEPD_BLACK);
            for (int a = 0; a < 8; a++) {
                static const int8_t dx[8] = {15,11,0,-11,-15,-11,0,11};
                static const int8_t dy[8] = {0,11,15,11,0,-11,-15,-11};
                d.drawLine(344 + dx[a]*2/3, 48 + dy[a]*2/3, 344 + dx[a], 48 + dy[a], GxEPD_BLACK);
            }
        }
        // Soft clouds
        if (w != WEATHER_CLEAR) {
            auto drawCloud = [&](int16_t cx, int16_t cy) {
                d.fillRoundRect(cx, cy, 46, 12, 5, GxEPD_WHITE);
                d.fillCircle(cx + 14, cy, 8, GxEPD_WHITE);
                d.fillCircle(cx + 28, cy - 2, 10, GxEPD_WHITE);
                d.drawRoundRect(cx, cy, 46, 12, 5, GxEPD_BLACK);
            };
            drawCloud(48, 44);
            drawCloud(186, 38);
            drawCloud(270, 50);
        }
    }

    // Rain streaks or winter snow
    if (w == WEATHER_RAIN) {
        uint16_t col = night ? GxEPD_WHITE : GxEPD_BLACK;
        for (int16_t rx = 12; rx < 395; rx += 22) {
            for (int16_t ry = 30; ry < 240; ry += 34) {
                int16_t ox = (ry / 34) * 7;
                if (s == SEASON_WINTER) {
                    d.fillCircle((rx + ox) % 396, ry, 1, col);
                } else {
                    d.drawLine((rx + ox) % 396, ry, ((rx + ox) % 396) - 4, ry + 8, col);
                }
            }
        }
    } else if (w == WEATHER_BREEZY) {
        uint16_t col = night ? GxEPD_WHITE : GxEPD_BLACK;
        d.drawFastHLine(70, 62, 26, col);
        d.drawFastHLine(90, 59, 12, col);
        d.drawFastHLine(230, 74, 30, col);
    }
}

static void drawTerrainAndCreek(DisplayType& d, const VillageState& state) {
    Season s = getSeason(state);
    uint8_t ridgeTone  = (s == SEASON_WINTER) ? 1 : (s == SEASON_AUTUMN) ? 5 : 4;
    uint8_t midTone    = (s == SEASON_WINTER) ? 1 : 2;

    // Distant rolling ridge
    for (int16_t x = 0; x < 400; x++) {
        int16_t ridgeY = 114 - (int16_t)(16 * sinf(x * 0.015f)) - (int16_t)(8 * cosf(x * 0.035f));
        for (int16_t y = ridgeY; y < 146; y++) {
            bool black = (BAYER4[y & 3][x & 3] < ridgeTone);
            d.drawPixel(x, y, black ? GxEPD_BLACK : GxEPD_WHITE);
        }
        d.drawPixel(x, ridgeY, GxEPD_BLACK);
    }

    // Middle & lower mossy hollow terraces
    fillDitherRect(d, 0, 146, 400, 74, midTone);
    d.drawFastHLine(0, 146, 400, GxEPD_BLACK);
    d.drawFastHLine(0, 184, 400, GxEPD_BLACK);

    // Winding creek across the foreground (y=220..254)
    fillDitherRect(d, 0, 220, 400, 35, 7);
    d.drawFastHLine(0, 220, 400, GxEPD_BLACK);
    d.drawFastHLine(0, 221, 400, GxEPD_BLACK);
    // Animated water ripples
    int16_t rippleShift = (state.sceneTick % 4) * 5;
    for (int16_t rx = 18; rx < 380; rx += 46) {
        int16_t sx = (rx + rippleShift) % 384;
        d.drawFastHLine(sx, 232 + ((rx / 46) % 2) * 8, 16, GxEPD_WHITE);
        d.drawFastHLine((sx + 20) % 388, 243, 10, GxEPD_WHITE);
    }

    // Starter weathered canvas tent & simmering camp kettle (heart of Mossglen)
    int16_t tx = 162, ty = 194;
    d.fillTriangle(tx, ty - 22, tx - 20, ty + 6, tx + 20, ty + 6, GxEPD_WHITE);
    d.drawTriangle(tx, ty - 22, tx - 20, ty + 6, tx + 20, ty + 6, GxEPD_BLACK);
    d.fillTriangle(tx, ty - 8, tx - 6, ty + 6, tx + 6, ty + 6, GxEPD_BLACK);
    // Camp kettle & animated rising steam
    d.fillCircle(tx + 28, ty + 3, 5, GxEPD_BLACK);
    int8_t sw = (state.sceneTick & 1) ? 2 : -2;
    d.drawLine(tx + 26, ty - 4, tx + 28 + sw, ty - 10, GxEPD_BLACK);
    d.drawLine(tx + 30, ty - 5, tx + 28 - sw, ty - 12, GxEPD_BLACK);
}

static void drawLandmarkStage(DisplayType& d, int idx, BuildStage stage, int pct) {
    if (stage == STAGE_UNBUILT) return;
    const LandmarkDef& lm = LANDMARK_DEFS[idx];
    int16_t x = lm.x;
    int16_t y = lm.y;

    if (stage == STAGE_STAKES) {
        // Stage 1: Foundation stakes, dashed rope, stacked lumber
        d.fillRect(x - 20, y - 10, 40, 14, GxEPD_WHITE);
        d.drawFastVLine(x - 16, y - 8, 10, GxEPD_BLACK);
        d.drawFastVLine(x + 16, y - 8, 10, GxEPD_BLACK);
        for (int16_t rx = x - 14; rx < x + 15; rx += 4) {
            d.drawFastHLine(rx, y - 5, 2, GxEPD_BLACK);
        }
        d.drawRect(x - 8, y - 2, 16, 4, GxEPD_BLACK);
        d.drawRect(x - 6, y - 5, 12, 3, GxEPD_BLACK);
        return;
    }

    if (stage == STAGE_SCAFFOLD) {
        // Stage 2: Cross-braced timber scaffolding + pennant + % badge
        d.fillRect(x - 18, y - 26, 36, 28, GxEPD_WHITE);
        d.drawRect(x - 18, y - 26, 36, 28, GxEPD_BLACK);
        d.drawLine(x - 18, y - 26, x + 17, y + 1, GxEPD_BLACK);
        d.drawLine(x + 17, y - 26, x - 18, y + 1, GxEPD_BLACK);
        d.drawFastHLine(x - 18, y - 13, 36, GxEPD_BLACK);
        // Tiny pennant
        d.drawFastVLine(x + 14, y - 34, 8, GxEPD_BLACK);
        d.fillTriangle(x + 14, y - 34, x + 23, y - 31, x + 14, y - 28, GxEPD_BLACK);
        // % pill
        d.fillRect(x - 14, y - 20, 28, 11, GxEPD_BLACK);
        d.setTextColor(GxEPD_WHITE);
        d.setTextSize(1);
        d.setCursor(x - 11, y - 18);
        d.printf("%d%%", pct);
        return;
    }

    // Stage 3: Finished 1-bit pixel landmark architecture
    switch (idx) {
        case 0: // Moss-Stone Creek Bridge
            d.fillRect(x - 28, y - 10, 56, 14, GxEPD_WHITE);
            d.drawRect(x - 28, y - 10, 56, 5, GxEPD_BLACK);
            d.fillRect(x - 28, y - 5, 12, 10, GxEPD_BLACK);
            d.fillRect(x + 16, y - 5, 12, 10, GxEPD_BLACK);
            d.drawCircle(x, y + 5, 14, GxEPD_BLACK);
            d.drawFastHLine(x - 28, y - 12, 56, GxEPD_BLACK);
            break;
        case 1: // Solar Kettle Pavilion
            d.fillRect(x - 20, y - 22, 40, 24, GxEPD_WHITE);
            d.fillTriangle(x, y - 32, x - 24, y - 18, x + 24, y - 18, GxEPD_BLACK);
            d.drawFastVLine(x - 16, y - 18, 20, GxEPD_BLACK);
            d.drawFastVLine(x + 16, y - 18, 20, GxEPD_BLACK);
            d.fillCircle(x, y - 5, 6, GxEPD_BLACK); // Tea kettle
            d.drawLine(x - 2, y - 13, x, y - 17, GxEPD_BLACK);
            break;
        case 2: // Glass Seed-Dome
            d.fillCircle(x, y - 4, 20, GxEPD_WHITE);
            d.drawCircle(x, y - 4, 20, GxEPD_BLACK);
            d.drawFastVLine(x, y - 24, 24, GxEPD_BLACK);
            d.drawFastHLine(x - 20, y - 4, 40, GxEPD_BLACK);
            d.fillRect(x - 22, y - 3, 44, 10, GxEPD_WHITE);
            d.drawFastHLine(x - 20, y - 3, 40, GxEPD_BLACK);
            break;
        case 3: // Copper Chime Spire
            d.fillTriangle(x, y - 38, x - 10, y, x + 10, y, GxEPD_WHITE);
            d.drawTriangle(x, y - 38, x - 10, y, x + 10, y, GxEPD_BLACK);
            d.drawFastHLine(x - 14, y - 26, 28, GxEPD_BLACK);
            d.drawFastVLine(x - 11, y - 26, 9, GxEPD_BLACK);
            d.drawFastVLine(x + 11, y - 26, 9, GxEPD_BLACK);
            break;
        case 4: // Rain-Catcher Millwheel
            d.fillCircle(x, y - 10, 14, GxEPD_WHITE);
            d.drawCircle(x, y - 10, 14, GxEPD_BLACK);
            d.drawCircle(x, y - 10, 5, GxEPD_BLACK);
            d.drawLine(x - 14, y - 10, x + 14, y - 10, GxEPD_BLACK);
            d.drawLine(x, y - 24, x, y + 4, GxEPD_BLACK);
            d.drawLine(x - 10, y - 20, x + 10, y, GxEPD_BLACK);
            d.drawLine(x + 10, y - 20, x - 10, y, GxEPD_BLACK);
            break;
        case 5: // Bamboo Vine Aqueduct
            d.fillRect(x - 24, y - 18, 48, 6, GxEPD_WHITE);
            d.drawRect(x - 24, y - 18, 48, 6, GxEPD_BLACK);
            d.drawFastVLine(x - 18, y - 12, 14, GxEPD_BLACK);
            d.drawFastVLine(x,      y - 12, 14, GxEPD_BLACK);
            d.drawFastVLine(x + 18, y - 12, 14, GxEPD_BLACK);
            break;
        case 6: // Dusk Lantern Line
            for (int16_t lx = x - 24; lx <= x + 24; lx += 16) {
                d.drawFastVLine(lx, y - 16, 16, GxEPD_BLACK);
                d.fillCircle(lx, y - 18, 4, GxEPD_WHITE);
                d.drawCircle(lx, y - 18, 4, GxEPD_BLACK);
            }
            d.drawFastHLine(x - 24, y - 14, 48, GxEPD_BLACK);
            break;
        case 7: // Skyline Moss Pergola
            d.fillRect(x - 22, y - 22, 44, 6, GxEPD_BLACK);
            d.drawFastVLine(x - 18, y - 16, 18, GxEPD_BLACK);
            d.drawFastVLine(x + 18, y - 16, 18, GxEPD_BLACK);
            d.drawFastHLine(x - 20, y + 1, 40, GxEPD_BLACK);
            break;
        case 8: // Star-Glass Observatory
            d.fillRect(x - 18, y - 18, 36, 20, GxEPD_WHITE);
            d.drawRect(x - 18, y - 18, 36, 20, GxEPD_BLACK);
            d.fillCircle(x, y - 18, 16, GxEPD_WHITE);
            d.drawCircle(x, y - 18, 16, GxEPD_BLACK);
            d.drawLine(x + 6, y - 24, x + 20, y - 34, GxEPD_BLACK);
            d.drawLine(x + 7, y - 23, x + 21, y - 33, GxEPD_BLACK);
            break;
    }
}

static void drawVillagerSprite(DisplayType& d, int idx, int16_t x, int16_t y,
                               bool sleeping, bool focused,
                               int8_t facing = 1, uint8_t animFrame = 0,
                               bool carrying = false, uint8_t workTicks = 0) {
    // Subtle 1-bit walk bob when awake
    int16_t by = (!sleeping && animFrame) ? (y - 2) : y;

    // White halo for crisp 1-bit readability over dithered hills
    d.fillCircle(x, by - 6, 11, GxEPD_WHITE);

    switch (idx) {
        case V_BRAM: // Wide leaf-hat mason
            d.fillRect(x - 9, by - 13, 18, 3, GxEPD_BLACK);
            d.fillTriangle(x, by - 18, x - 6, by - 13, x + 6, by - 13, GxEPD_BLACK);
            d.fillRect(x - 5, by - 10, 10, 8, GxEPD_BLACK);
            d.drawPixel(x - 2 + facing, by - 8, GxEPD_WHITE);
            d.drawPixel(x + 2 + facing, by - 8, GxEPD_WHITE);
            break;
        case V_PIP: // Goggles & hair tuft tinkerer
            d.drawLine(x, by - 17, x + 3 * facing, by - 14, GxEPD_BLACK);
            d.fillCircle(x, by - 10, 5, GxEPD_BLACK);
            d.drawCircle(x - 2, by - 10, 2, GxEPD_WHITE);
            d.drawCircle(x + 2, by - 10, 2, GxEPD_WHITE);
            d.fillRect(x - 4, by - 5, 8, 4, GxEPD_BLACK);
            break;
        case V_FERN: // Scarf & head sprout botanist
            d.drawFastVLine(x, by - 18, 4, GxEPD_BLACK);
            d.drawPixel(x - 2, by - 17, GxEPD_BLACK);
            d.drawPixel(x + 2, by - 17, GxEPD_BLACK);
            d.fillCircle(x, by - 11, 4, GxEPD_BLACK);
            d.fillTriangle(x, by - 8, x - 6, by - 1, x + 6, by - 1, GxEPD_BLACK);
            d.drawFastHLine(x - 5, by - 7, 10, GxEPD_WHITE); // scarf
            break;
        case V_T04: // Round patchwork kettle-bot
            d.drawFastVLine(x, by - 17, 4, GxEPD_BLACK);
            d.fillCircle(x, by - 17, 1, GxEPD_BLACK);
            d.fillCircle(x, by - 7, 6, GxEPD_BLACK);
            d.drawLine(x + 5 * facing, by - 8, x + 9 * facing, by - 11, GxEPD_BLACK); // spout
            d.fillRect(x - 3, by - 9, 6, 3, GxEPD_WHITE); // visor
            break;
        case V_KAI: // Pointed hood & chime staff
            d.fillTriangle(x, by - 18, x - 6, by - 8, x + 6, by - 8, GxEPD_BLACK);
            d.fillRect(x - 4, by - 8, 8, 7, GxEPD_BLACK);
            d.drawFastVLine(x + 7 * facing, by - 16, 16, GxEPD_BLACK); // chime staff
            d.drawPixel(x + 8 * facing, by - 14, GxEPD_BLACK);
            break;
    }

    // Little alternating walking feet pixels
    if (!sleeping) {
        if (animFrame) {
            d.fillRect(x - 4, y - 1, 2, 2, GxEPD_BLACK);
            d.fillRect(x + 2, y,     2, 2, GxEPD_BLACK);
        } else {
            d.fillRect(x - 3, y,     2, 2, GxEPD_BLACK);
            d.fillRect(x + 3, y - 1, 2, 2, GxEPD_BLACK);
        }
    }

    // Carrying timber/stone crate toward active build site
    if (carrying && !sleeping) {
        int16_t cx = x + (facing > 0 ? 6 : -12);
        d.fillRect(cx, by - 8, 6, 5, GxEPD_WHITE);
        d.drawRect(cx, by - 8, 6, 5, GxEPD_BLACK);
        d.drawFastHLine(cx, by - 6, 6, GxEPD_BLACK);
    }

    // Hammering sparks when actively working at build site
    if (workTicks > 0 && !sleeping) {
        int16_t sx = x + 8 * facing;
        d.drawPixel(sx, by - 15, GxEPD_BLACK);
        d.drawPixel(sx + 2 * facing, by - 17, GxEPD_BLACK);
        d.drawPixel(sx + 3 * facing, by - 13, GxEPD_BLACK);
    }

    if (sleeping) {
        d.setTextColor(GxEPD_BLACK);
        d.setTextSize(1);
        d.setCursor(x + 6, by - (animFrame ? 24 : 21));
        d.print("zZ");
    }

    if (focused) {
        // Playdate-style inverted selection caret above villager
        d.fillTriangle(x, by - 20, x - 5, by - 26, x + 5, by - 26, GxEPD_BLACK);
    }
}

static void drawBottomTicker(DisplayType& d, const VillageState& state, const UiState& ui) {
    d.fillRect(0, 255, 400, 45, GxEPD_WHITE);
    d.drawFastHLine(0, 255, 400, GxEPD_BLACK);
    d.drawFastHLine(0, 256, 400, GxEPD_BLACK);

    uint8_t idx = ui.focusedVillager;
    const VillagerDef& def = VILLAGER_DEFS[idx];
    const VillagerState& v = state.villagers[idx];

    // Focused villager name badge
    d.fillRect(6, 261, 46, 13, GxEPD_BLACK);
    d.setTextColor(GxEPD_WHITE);
    d.setTextSize(1);
    d.setCursor(11, 264);
    d.print(def.name);

    // Speech / thought line
    d.setTextColor(GxEPD_BLACK);
    d.setCursor(58, 264);
    if (ui.toast[0] != '\0') {
        d.print(ui.toast);
    } else {
        d.print(v.thought);
    }

    // Active project progress or debate prompt
    d.setCursor(8, 283);
    if (state.debate.active) {
        d.print("DEBATE OPEN! Press MENU to cast Patron vote.");
    } else if (state.activeLandmark >= 0) {
        int pct = getActiveProgressPct(state);
        d.printf("BUILD: %s (%d%%)", LANDMARK_DEFS[state.activeLandmark].shortName, pct);
        drawProgressBar(d, 210, 281, 105, 11, pct);
    } else {
        d.printf("SANCTUARY COMPLETE! Festivals: %u", state.festivalCount);
    }

    d.setCursor(324, 283);
    d.print("CLICK:Card");
}

static void drawDioramaView(DisplayType& d, const VillageState& state, const UiState& ui) {
    drawTopBar(d, state);
    drawSkyAndWeather(d, state);
    drawTerrainAndCreek(d, state);

    int activePct = getActiveProgressPct(state);
    for (int i = 0; i < NUM_LANDMARKS; i++) {
        drawLandmarkStage(d, i, static_cast<BuildStage>(state.landmarkStage[i]),
                          (i == state.activeLandmark) ? activePct : 100);
    }

    // Draw any Gemini Flash-Lite generated 64x64 1-bit AI buildings cached in LittleFS
    for (int i = 0; i < MAX_CUSTOM_SPRITES; i++) {
        const CustomSpriteSlot& sp = customSprites[i];
        if (!sp.active) continue;
        int16_t sx = sp.x - (CUSTOM_SPRITE_W / 2);
        int16_t sy = sp.y - (CUSTOM_SPRITE_H - 6);
        d.fillRoundRect(sx + 4, sy + 4, CUSTOM_SPRITE_W - 8, CUSTOM_SPRITE_H - 6, 6, GxEPD_WHITE);
        d.drawBitmap(sx, sy, sp.bitmap, CUSTOM_SPRITE_W, CUSTOM_SPRITE_H, GxEPD_BLACK);
    }

    for (int i = 0; i < NUM_VILLAGERS; i++) {
        const VillagerState& v = state.villagers[i];
        drawVillagerSprite(d, i, v.posX, v.posY,
                           v.activity == ACT_SLEEPING,
                           i == ui.focusedVillager,
                           v.facing ? v.facing : 1,
                           v.animFrame,
                           v.carrying,
                           v.workTicks);
    }

    drawBottomTicker(d, state, ui);
}

static void drawVillagerCardView(DisplayType& d, const VillageState& state, const UiState& ui) {
    drawTopBar(d, state);
    d.fillRect(0, 22, 400, 278, GxEPD_WHITE);
    d.drawRect(14, 34, 372, 252, GxEPD_BLACK);
    d.drawRect(16, 36, 368, 248, GxEPD_BLACK);

    uint8_t idx = ui.focusedVillager;
    const VillagerDef& def = VILLAGER_DEFS[idx];
    const VillagerState& v = state.villagers[idx];

    // Portrait frame
    d.drawRect(28, 48, 64, 64, GxEPD_BLACK);
    drawVillagerSprite(d, idx, 60, 92, v.activity == ACT_SLEEPING, false);

    // Identity
    d.setTextColor(GxEPD_BLACK);
    d.setTextSize(2);
    d.setCursor(106, 50);
    d.print(def.name);

    d.setTextSize(1);
    d.setCursor(106, 72);
    d.printf("%s  |  %s", def.role, def.traits);
    d.setCursor(106, 88);
    d.printf("Status: %s  |  Friend: %s",
             getActivityName(static_cast<Activity>(v.activity)),
             VILLAGER_DEFS[def.friendId].name);
    if (def.tiffId >= 0) {
        d.printf("  |  Tiff: %s", VILLAGER_DEFS[def.tiffId].name);
    }

    // Mood & Energy bars
    d.setCursor(28, 126);
    d.printf("MOOD   %3d%%", (int)v.mood);
    drawProgressBar(d, 106, 124, 260, 12, (int)v.mood);

    d.setCursor(28, 146);
    d.printf("ENERGY %3d%%", (int)v.energy);
    drawProgressBar(d, 106, 144, 260, 12, (int)v.energy);

    // Speech bubble
    d.drawRoundRect(28, 168, 344, 36, 6, GxEPD_BLACK);
    d.setCursor(38, 182);
    d.printf("\"%s\"", v.thought);

    // Patron actions (Tea / Praise)
    bool teaReady    = (state.totalHours >= state.teaReadyHour);
    bool praiseReady = (state.totalHours >= state.praiseReadyHour);

    auto drawBtn = [&](int16_t bx, const char* label, bool selected, bool ready, uint32_t readyHr) {
        if (selected) {
            d.fillRect(bx, 218, 162, 34, GxEPD_BLACK);
            d.setTextColor(GxEPD_WHITE);
        } else {
            d.drawRect(bx, 218, 162, 34, GxEPD_BLACK);
            d.setTextColor(GxEPD_BLACK);
        }
        d.setCursor(bx + 10, 225);
        d.print(label);
        d.setCursor(bx + 10, 239);
        if (ready) {
            d.print("Ready (CLICK)");
        } else {
            d.printf("Cooldown: %luh", (unsigned long)(readyHr - state.totalHours));
        }
    };

    drawBtn(28,  "Offer Warm Tea", ui.cardSelection == 0, teaReady, state.teaReadyHour);
    drawBtn(210, "Offer Praise",   ui.cardSelection == 1, praiseReady, state.praiseReadyHour);

    d.setTextColor(GxEPD_BLACK);
    d.setCursor(28, 266);
    d.print("DIAL: Choose Action   CLICK: Confirm   EXIT: Back");
}

static void drawMenuView(DisplayType& d, const VillageState& state, const UiState& ui) {
    drawTopBar(d, state);
    d.fillRect(0, 22, 400, 278, GxEPD_WHITE);

    d.setTextColor(GxEPD_BLACK);
    d.setTextSize(2);
    d.setCursor(24, 34);
    d.print("OUTPOST DRAWER");
    d.setTextSize(1);
    d.setCursor(248, 41);
    d.printf("LINK: %s", getLinkModeName(ui.linkMode));
    d.drawFastHLine(24, 56, 352, GxEPD_BLACK);

    const char* items[8] = {
        state.debate.active ? "Projects & CAST VOTE !" : "Projects & Landmarks",
        "Outpost Chronicle",
        "Villager Roster",
        (state.totalHours >= state.chimeReadyHour) ? "Ring Wind-Chime (Ready)" : "Ring Wind-Chime (Cooldown)",
        state.motionEnabled ? "Live Motion: ON (8s steps)" : "Live Motion: PAUSED",
        "Sync Now (Auto-Detect Link)",
        "Wi-Fi Setup (Phone Hotspot)",
        "Reset Village (Back to Day 1)",
    };

    d.setTextSize(1);
    for (int i = 0; i < 8; i++) {
        int16_t y = 62 + i * 25;
        if (i == ui.menuSelection) {
            d.fillRect(24, y, 352, 20, GxEPD_BLACK);
            d.setTextColor(GxEPD_WHITE);
            d.setCursor(34, y + 6);
            d.printf("> %s", items[i]);
        } else {
            d.drawRect(24, y, 352, 20, GxEPD_BLACK);
            d.setTextColor(GxEPD_BLACK);
            d.setCursor(34, y + 6);
            d.printf("  %s", items[i]);
        }
    }

    d.setTextColor(GxEPD_BLACK);
    d.setCursor(24, 276);
    d.print("DIAL: Move   CLICK: Open   EXIT: Diorama");
}

static void drawProjectsView(DisplayType& d, const VillageState& state, const UiState& ui) {
    drawTopBar(d, state);
    d.fillRect(0, 22, 400, 278, GxEPD_WHITE);
    d.setTextColor(GxEPD_BLACK);

    if (state.debate.active) {
        d.setTextSize(2);
        d.setCursor(20, 34);
        d.print("PROPOSAL DEBATE");
        d.setTextSize(1);
        d.setCursor(20, 56);
        d.printf("Cast Patron tie-breaker (auto-settles in %uh):", 24 - state.debate.hoursElapsed);

        int8_t opts[2] = {state.debate.optionA, state.debate.optionB};
        for (int i = 0; i < 2; i++) {
            if (opts[i] < 0) continue;
            const LandmarkDef& lm = LANDMARK_DEFS[opts[i]];
            int16_t y = 76 + i * 88;
            bool sel = (ui.voteSelection == i);
            if (sel) {
                d.fillRect(20, y, 360, 76, GxEPD_BLACK);
                d.setTextColor(GxEPD_WHITE);
            } else {
                d.drawRect(20, y, 360, 76, GxEPD_BLACK);
                d.setTextColor(GxEPD_BLACK);
            }
            d.setTextSize(2);
            d.setCursor(30, y + 8);
            d.printf("%s %s", sel ? ">" : " ", lm.name);
            d.setTextSize(1);
            d.setCursor(30, y + 32);
            d.printf("Pitch (%s): \"%s\"", VILLAGER_DEFS[lm.passionVillager].name, lm.pitchQuote);
            d.setCursor(30, y + 50);
            d.printf("Effort: %uh  |  Buff: %s", lm.hoursRequired, lm.buffDesc);
        }

        d.setTextColor(GxEPD_BLACK);
        d.setCursor(20, 274);
        d.print("DIAL: Pick Proposal   CLICK: Cast Vote   EXIT: Back");
        return;
    }

    d.setTextSize(2);
    d.setCursor(20, 34);
    if (ui.voteSelection == 1) {
        d.print("AI-INVENTED LANDMARKS");
        d.setTextSize(1);
        d.drawFastHLine(20, 56, 360, GxEPD_BLACK);
        int shown = 0;
        for (int i = 0; i < MAX_CUSTOM_SPRITES; i++) {
            const CustomSpriteSlot& sp = customSprites[i];
            if (!sp.active) continue;
            int16_t y = 68 + shown * 46;
            d.drawRect(20, y, 360, 38, GxEPD_BLACK);
            d.setCursor(28, y + 6);
            d.printf("[%d] %s  (by %s)", i + 1, sp.name, sp.by);
            d.setCursor(28, y + 22);
            d.printf("Buff: %s", sp.buff);
            shown++;
        }
        if (shown == 0) {
            d.setCursor(24, 90);
            d.print("No AI landmarks synced yet.");
            d.setCursor(24, 108);
            d.print("Build one on your GCP dashboard & Sync Now!");
        }
        d.setCursor(20, 276);
        d.print("DIAL: Starter Landmarks   EXIT: Back");
        return;
    }

    d.print("VILLAGE LANDMARKS (1/2)");
    d.setTextSize(1);

    for (int i = 0; i < NUM_LANDMARKS; i++) {
        int16_t y = 62 + i * 22;
        uint8_t st = state.landmarkStage[i];
        d.setCursor(20, y);
        const char* tag = (st == STAGE_COMPLETE) ? "[DONE]" :
                          (i == state.activeLandmark) ? "[BUILD]" : "[    ]";
        d.printf("%s %-22s", tag, LANDMARK_DEFS[i].name);
        if (i == state.activeLandmark) {
            drawProgressBar(d, 232, y - 1, 90, 10, getActiveProgressPct(state));
            d.setCursor(330, y);
            d.printf("%d%%", getActiveProgressPct(state));
        } else if (st == STAGE_COMPLETE) {
            d.setCursor(232, y);
            d.print(LANDMARK_DEFS[i].buffDesc);
        }
    }

    d.setCursor(20, 276);
    d.print("DIAL: AI Landmarks (Page 2)   EXIT: Back");
}

static void drawChronicleView(DisplayType& d, const VillageState& state, const UiState& ui) {
    drawTopBar(d, state);
    d.fillRect(0, 22, 400, 278, GxEPD_WHITE);
    d.setTextColor(GxEPD_BLACK);
    d.setTextSize(2);
    d.setCursor(20, 34);
    d.print("OUTPOST CHRONICLE");
    d.drawFastHLine(20, 56, 360, GxEPD_BLACK);

    d.setTextSize(1);
    const int perPage = 8;
    for (int row = 0; row < perPage; row++) {
        const ChronicleEntry* e = getChronicleFromNewest(state, ui.chronicleScroll + row);
        if (!e) break;
        int16_t y = 66 + row * 24;
        uint16_t wk = (e->simHour / (24 * 7)) + 1;
        uint8_t dy = ((e->simHour / 24) % 7) + 1;
        uint8_t hr = e->simHour % 24;
        d.setCursor(20, y);
        d.printf("W%u D%u %02uh  %s", wk, dy, hr, e->text);
        d.drawFastHLine(20, y + 14, 360, GxEPD_BLACK);
    }

    d.setCursor(20, 276);
    d.printf("DIAL: Scroll (%d entries)   EXIT: Back", state.chronicleCount);
}

static void drawRosterView(DisplayType& d, const VillageState& state, const UiState& ui) {
    drawTopBar(d, state);
    d.fillRect(0, 22, 400, 278, GxEPD_WHITE);
    d.setTextColor(GxEPD_BLACK);
    d.setTextSize(2);
    d.setCursor(20, 34);
    d.print("VILLAGER ROSTER");
    d.drawFastHLine(20, 56, 360, GxEPD_BLACK);

    d.setTextSize(1);
    for (int i = 0; i < NUM_VILLAGERS; i++) {
        int16_t y = 66 + i * 40;
        const VillagerDef& def = VILLAGER_DEFS[i];
        const VillagerState& v = state.villagers[i];
        bool sel = (i == ui.focusedVillager);
        if (sel) {
            d.fillRect(18, y - 2, 364, 34, GxEPD_BLACK);
            d.setTextColor(GxEPD_WHITE);
        } else {
            d.drawRect(18, y - 2, 364, 34, GxEPD_BLACK);
            d.setTextColor(GxEPD_BLACK);
        }
        d.setCursor(26, y + 3);
        d.printf("%-4s (%-14s)  %-9s  M:%3d%%  E:%3d%%",
                 def.name, def.role,
                 getActivityName(static_cast<Activity>(v.activity)),
                 (int)v.mood, (int)v.energy);
        d.setCursor(26, y + 17);
        d.print(v.thought);
    }

    d.setTextColor(GxEPD_BLACK);
    d.setCursor(20, 276);
    d.print("DIAL: Select   CLICK: Open Card   EXIT: Back");
}

static void drawWifiSetupView(DisplayType& d, const VillageState& state) {
    drawTopBar(d, state);
    d.fillRect(0, 22, 400, 278, GxEPD_WHITE);
    d.drawRect(16, 34, 368, 250, GxEPD_BLACK);
    d.drawRect(18, 36, 364, 246, GxEPD_BLACK);

    d.setTextColor(GxEPD_BLACK);
    d.setTextSize(2);
    d.setCursor(32, 48);
    d.print("WI-FI SETUP MODE");
    d.drawFastHLine(32, 72, 336, GxEPD_BLACK);

    d.setTextSize(1);
    d.setCursor(32, 88);
    d.print("1. On your phone or laptop, join Wi-Fi:");
    d.fillRect(32, 102, 336, 26, GxEPD_BLACK);
    d.setTextColor(GxEPD_WHITE);
    d.setTextSize(2);
    d.setCursor(44, 108);
    d.print("Mossglen-Setup");

    d.setTextColor(GxEPD_BLACK);
    d.setTextSize(1);
    d.setCursor(32, 142);
    d.print("2. Setup page opens automatically, or visit:");
    d.setTextSize(2);
    d.setCursor(44, 158);
    d.print("http://192.168.4.1");

    d.setTextSize(1);
    d.setCursor(32, 194);
    d.print("3. Pick your 2.4 GHz Wi-Fi, enter password,");
    d.setCursor(32, 208);
    d.print("   and tap Save & Sync Mossglen.");

    d.drawFastHLine(32, 236, 336, GxEPD_BLACK);
    d.setCursor(32, 250);
    d.print("Waiting for phone...   Press EXIT to cancel.");
}

static void drawConfirmResetView(DisplayType& d, const VillageState& state, const UiState& ui) {
    drawTopBar(d, state);
    d.fillRect(0, 22, 400, 278, GxEPD_WHITE);
    d.drawRect(20, 42, 360, 232, GxEPD_BLACK);
    d.drawRect(22, 44, 356, 228, GxEPD_BLACK);

    d.setTextColor(GxEPD_BLACK);
    d.setTextSize(2);
    d.setCursor(38, 60);
    d.print("RESET MOSSGLEN?");
    d.drawFastHLine(38, 84, 324, GxEPD_BLACK);

    d.setTextSize(1);
    d.setCursor(38, 102);
    d.print("This wipes your saved village progress and");
    d.setCursor(38, 118);
    d.print("cached AI sprites back to Week 1, Day 1.");
    d.setCursor(38, 140);
    d.print("(Your Wi-Fi & server config will be kept.)");

    auto drawChoice = [&](int16_t bx, const char* label, bool sel) {
        if (sel) {
            d.fillRect(bx, 184, 152, 34, GxEPD_BLACK);
            d.setTextColor(GxEPD_WHITE);
        } else {
            d.drawRect(bx, 184, 152, 34, GxEPD_BLACK);
            d.setTextColor(GxEPD_BLACK);
        }
        d.setCursor(bx + 16, 197);
        d.print(label);
    };

    drawChoice(38,  "Cancel (Keep)", ui.voteSelection == 0);
    drawChoice(210, "Confirm Reset", ui.voteSelection == 1);

    d.setTextColor(GxEPD_BLACK);
    d.setCursor(38, 246);
    d.print("DIAL: Choose   CLICK: Confirm   EXIT: Back");
}

void renderScreen(DisplayType& display, const VillageState& state, UiState& ui, bool forceFullRefresh) {
    bool doFull = forceFullRefresh || (ui.partialRefreshCount >= 8);
    if (doFull) {
        display.setFullWindow();
        ui.partialRefreshCount = 0;
    } else {
        display.setPartialWindow(0, 0, 400, 300);
        ui.partialRefreshCount++;
    }

    display.firstPage();
    do {
        switch (ui.view) {
            case VIEW_DIORAMA:       drawDioramaView(display, state, ui); break;
            case VIEW_VILLAGER_CARD: drawVillagerCardView(display, state, ui); break;
            case VIEW_MENU:          drawMenuView(display, state, ui); break;
            case VIEW_PROJECTS:      drawProjectsView(display, state, ui); break;
            case VIEW_CHRONICLE:     drawChronicleView(display, state, ui); break;
            case VIEW_ROSTER:        drawRosterView(display, state, ui); break;
            case VIEW_WIFI_SETUP:    drawWifiSetupView(display, state); break;
            case VIEW_CONFIRM_RESET: drawConfirmResetView(display, state, ui); break;
        }
    } while (display.nextPage());

    // Keep power off between updates (image persists statically on e-paper)
    display.powerOff();
}

} // namespace mossglen
