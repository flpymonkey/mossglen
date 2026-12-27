#include "sim.h"
#include "net_sync.h"
#include <stdio.h>
#include <string.h>

namespace mossglen {

constexpr uint32_t STATE_MAGIC   = 0x4D4F5353; // "MOSS"
constexpr uint16_t STATE_VERSION = 3;

const VillagerDef VILLAGER_DEFS[NUM_VILLAGERS] = {
    {"BRAM", "Moss-Mason",      "Patient, Perfectionist", 5,  20, V_T04,  V_PIP, false, false, false, 68,  212},
    {"PIP",  "Glass-Tinkerer",  "Inventive, Dreamer",     8,  23, V_FERN, V_BRAM,false, false, false, 315, 198},
    {"FERN", "Quiet Botanist",  "Gentle, Night-Owl",      13, 3,  V_KAI,  -1,    true,  false, false, 146, 204},
    {"T-04", "Patchwork Bot",   "Devoted, Steam-Powered", 6,  22, V_BRAM, -1,    false, true,  false, 224, 214},
    {"KAI",  "Chime Wanderer",  "Whimsical, Breeze-Lover",7,  22, V_FERN, -1,    false, false, true,  274, 210},
};

const LandmarkDef LANDMARK_DEFS[NUM_LANDMARKS] = {
    {"Moss-Stone Bridge",     "Creek Bridge",  "+10% village build speed",    "A proper stone arch over the creek!", V_BRAM, 60,  196, 232},
    {"Solar Kettle Pavilion", "Tea Pavilion",  "Passive hourly mood boost",   "Warm tea for every muddy boot.",      V_T04,  68,  84,  188},
    {"Glass Seed-Dome",       "Seed-Dome",     "+15% villager energy rest",   "A sunlit dome for Fern's sprouts!",   V_PIP,  76,  302, 174},
    {"Copper Chime Spire",    "Chime Spire",   "Breezy days lift morale",     "Let the valley wind sing to us!",     V_KAI,  80,  346, 118},
    {"Rain-Catcher Millwheel","Millwheel",     "No rain build slowdown",      "Turn rainstorms into steady power.",  V_BRAM, 90,  112, 228},
    {"Bamboo Vine Aqueduct",  "Vine Aqueduct", "Spring/Summer mood bonus",    "Creek water woven through moss.",     V_FERN, 96,  248, 166},
    {"Dusk Lantern Line",     "Lantern Line",  "Boosts dusk & night work",    "Warm pools of light along the path.", V_KAI,  104, 152, 162},
    {"Skyline Moss Pergola",  "Sky Pergola",   "Deepens villager bonds",      "A shaded trellis high on the bluff.", V_FERN, 116, 62,  126},
    {"Star-Glass Observatory","Observatory",   "Unlocks seasonal festivals",  "A glass crown to chart the stars!",   V_PIP,  132, 200, 96},
};

static uint32_t lcgState = 0x13579BDF;
static uint32_t nextRand() {
    lcgState = lcgState * 1664525UL + 1013904223UL;
    return (lcgState >> 16) & 0x7FFF;
}

static bool isAwakeHour(const VillagerDef& def, uint8_t hour) {
    if (def.wakeHour < def.sleepHour) {
        return hour >= def.wakeHour && hour < def.sleepHour;
    }
    // Night-owl wrap-around (e.g. Fern: 13..23 and 0..2)
    return hour >= def.wakeHour || hour < def.sleepHour;
}

static bool hasLandmark(const VillageState& state, int idx) {
    return idx >= 0 && idx < NUM_LANDMARKS && state.landmarkStage[idx] == STAGE_COMPLETE;
}

void addChronicle(VillageState& state, const char* msg) {
    uint8_t slot = state.chronicleHead;
    state.chronicle[slot].simHour = state.totalHours;
    strncpy(state.chronicle[slot].text, msg, CHRONICLE_LEN - 1);
    state.chronicle[slot].text[CHRONICLE_LEN - 1] = '\0';
    state.chronicleHead = (state.chronicleHead + 1) % MAX_CHRONICLE;
    if (state.chronicleCount < MAX_CHRONICLE) {
        state.chronicleCount++;
    }
}

static void startNextDebateOrFinish(VillageState& state) {
    int8_t candidates[NUM_LANDMARKS];
    int count = 0;
    for (int i = 0; i < NUM_LANDMARKS; i++) {
        if (state.landmarkStage[i] == STAGE_UNBUILT) {
            candidates[count++] = i;
        }
    }
    if (count == 0) {
        state.activeLandmark = -1;
        state.debate.active = false;
        return;
    }
    if (count == 1) {
        // Final landmark (Observatory) starts directly!
        int idx = candidates[0];
        state.activeLandmark = idx;
        state.landmarkStage[idx] = STAGE_STAKES;
        state.debate.active = false;
        char buf[CHRONICLE_LEN];
        snprintf(buf, sizeof(buf), "Final dream begun: %s!", LANDMARK_DEFS[idx].shortName);
        addChronicle(state, buf);
        return;
    }

    // Pick next two unbuilt landmarks in tier order
    state.activeLandmark = -1;
    state.debate.active = true;
    state.debate.optionA = candidates[0];
    state.debate.optionB = candidates[1];
    state.debate.hoursElapsed = 0;

    char buf[CHRONICLE_LEN];
    snprintf(buf, sizeof(buf), "Debate: %s vs %s!",
             LANDMARK_DEFS[candidates[0]].shortName,
             LANDMARK_DEFS[candidates[1]].shortName);
    addChronicle(state, buf);
}

static void pickVillagerThought(VillageState& state, int i) {
    VillagerState& v = state.villagers[i];
    const VillagerDef& def = VILLAGER_DEFS[i];
    Weather w = static_cast<Weather>(state.weather);

    if (v.activity == ACT_SLEEPING) {
        static const char* sleepLines[NUM_VILLAGERS] = {
            "Dreaming of perfectly level flagstones...",
            "Sketching constellations in sleep...",
            "Listening to soft moss-root whispers...",
            "Pilot light humming in standby mode.",
            "Counting breeze chimes till dawn...",
        };
        strncpy(v.thought, sleepLines[i], THOUGHT_LEN - 1);
        return;
    }

    if (v.activity == ACT_FESTIVAL) {
        snprintf(v.thought, THOUGHT_LEN, "Celebrating the %s Festival!", getSeasonName(getSeason(state)));
        return;
    }

    if (state.debate.active) {
        if (LANDMARK_DEFS[state.debate.optionA].passionVillager == i) {
            strncpy(v.thought, LANDMARK_DEFS[state.debate.optionA].pitchQuote, THOUGHT_LEN - 1);
            return;
        }
        if (state.debate.optionB >= 0 && LANDMARK_DEFS[state.debate.optionB].passionVillager == i) {
            strncpy(v.thought, LANDMARK_DEFS[state.debate.optionB].pitchQuote, THOUGHT_LEN - 1);
            return;
        }
    }

    if (v.activity == ACT_BUILDING && state.activeLandmark >= 0) {
        const LandmarkDef& lm = LANDMARK_DEFS[state.activeLandmark];
        if (w == WEATHER_RAIN && def.dislikesRain) {
            strncpy(v.thought, "My rivets squeak in this drizzle...", THOUGHT_LEN - 1);
        } else if (w == WEATHER_RAIN && def.lovesRain) {
            snprintf(v.thought, THOUGHT_LEN, "Rain makes %s work feel peaceful.", lm.shortName);
        } else if (lm.passionVillager == i) {
            snprintf(v.thought, THOUGHT_LEN, "My pride & joy: %s!", lm.shortName);
        } else {
            snprintf(v.thought, THOUGHT_LEN, "Hauling timber for %s.", lm.shortName);
        }
        return;
    }

    if (v.activity == ACT_TEA) {
        snprintf(v.thought, THOUGHT_LEN, "Sipping warm moss-mint tea.");
    } else {
        snprintf(v.thought, THOUGHT_LEN, "Catching a quiet breath on the terrace.");
    }
}

static void pickNextWaypoint(const VillageState& state, int i, VillagerState& v) {
    const VillagerDef& def = VILLAGER_DEFS[i];
    if (v.activity == ACT_SLEEPING) {
        v.targetX = 162 + (i - 2) * 10;
        v.targetY = 200;
        v.carrying = false;
        return;
    }

    if (v.activity == ACT_BUILDING && state.activeLandmark >= 0) {
        const LandmarkDef& lm = LANDMARK_DEFS[state.activeLandmark];
        int16_t siteX = constrain(lm.x + (i - 2) * 14, 28, 372);
        int16_t siteY = constrain(lm.y + ((i % 2 == 0) ? 14 : 20), 96, 240);
        // Alternate between hauling from camp supply pile and working at build site
        if (!v.carrying) {
            v.targetX = siteX;
            v.targetY = siteY;
            v.carrying = true;
        } else {
            // Head back to camp supply / kettle area to fetch more timber/stone
            v.targetX = constrain(162 + ((int)(nextRand() % 56) - 28), 32, 368);
            v.targetY = constrain(196 + ((int)(nextRand() % 20) - 10), 152, 214);
            v.carrying = false;
        }
        return;
    }

    // Resting / Tea / Festival: stroll along the terraces or visit the camp kettle
    v.carrying = false;
    if ((nextRand() % 3) == 0) {
        // Visit the simmering camp kettle
        v.targetX = constrain(190 + ((int)(nextRand() % 36) - 18), 32, 368);
        v.targetY = constrain(200 + ((int)(nextRand() % 14) - 7), 154, 214);
    } else {
        v.targetX = constrain(def.restX + ((int)(nextRand() % 96) - 48), 26, 374);
        v.targetY = constrain(def.restY + ((int)(nextRand() % 24) - 12), 152, 216);
    }
}

static void positionVillagers(VillageState& state) {
    for (int i = 0; i < NUM_VILLAGERS; i++) {
        VillagerState& v = state.villagers[i];
        const VillagerDef& def = VILLAGER_DEFS[i];
        if (v.posX == 0 && v.posY == 0) {
            v.posX = def.restX;
            v.posY = def.restY;
            v.facing = (i % 2 == 0) ? 1 : -1;
        }
        pickNextWaypoint(state, i, v);
    }
}

void stepVillagerMotion(VillageState& state) {
    state.sceneTick++;
    for (int i = 0; i < NUM_VILLAGERS; i++) {
        VillagerState& v = state.villagers[i];
        v.animFrame ^= 1;

        if (v.activity == ACT_SLEEPING) {
            v.posX = 162 + (i - 2) * 10;
            v.posY = 200;
            v.carrying = false;
            continue;
        }

        int16_t dx = v.targetX - v.posX;
        int16_t dy = v.targetY - v.posY;

        // Arrived at waypoint?
        if (abs(dx) <= 6 && abs(dy) <= 4) {
            // Pause for 2 ticks while hammering at the build site
            if (v.activity == ACT_BUILDING && v.carrying && v.workTicks < 2) {
                v.workTicks++;
                continue;
            }
            v.workTicks = 0;
            pickNextWaypoint(state, i, v);
            dx = v.targetX - v.posX;
            dy = v.targetY - v.posY;
        }

        // Step smoothly toward waypoint (~14px per e-paper partial update)
        const int16_t stepX = 14;
        const int16_t stepY = 6;
        if (dx > stepX) { v.posX += stepX; v.facing = 1; }
        else if (dx < -stepX) { v.posX -= stepX; v.facing = -1; }
        else if (dx != 0) { v.posX = v.targetX; v.facing = (dx > 0) ? 1 : -1; }

        if (dy > stepY) v.posY += stepY;
        else if (dy < -stepY) v.posY -= stepY;
        else v.posY = v.targetY;

        v.posX = constrain(v.posX, 24, 376);
        v.posY = constrain(v.posY, 96, 240);
    }
}

void initVillage(VillageState& state) {
    memset(&state, 0, sizeof(state));
    state.magic = STATE_MAGIC;
    state.version = STATE_VERSION;
    state.totalHours = 8; // Week 1, Day 1, 08:00
    state.weather = WEATHER_CLEAR;
    state.weatherHoursLeft = 8;
    state.buzzerEnabled = true;
    state.motionEnabled = true;
    state.sceneTick = 0;
    state.activeLandmark = -1;

    for (int i = 0; i < NUM_VILLAGERS; i++) {
        state.villagers[i].mood = 78.0f;
        state.villagers[i].energy = 86.0f;
        state.villagers[i].activity = isAwakeHour(VILLAGER_DEFS[i], 8) ? ACT_RESTING : ACT_SLEEPING;
        state.villagers[i].bondPts = 1;
    }

    addChronicle(state, "Arrived at Mossglen Hollow. Kettle is on!");
    startNextDebateOrFinish(state);
    for (int i = 0; i < NUM_VILLAGERS; i++) {
        pickVillagerThought(state, i);
    }
    positionVillagers(state);
}

static void rollNextWeather(VillageState& state) {
    Season s = getSeason(state);
    uint32_t r = nextRand() % 100;
    if (s == SEASON_SPRING) {
        state.weather = (r < 40) ? WEATHER_CLEAR : (r < 65) ? WEATHER_CLOUDY : (r < 90) ? WEATHER_RAIN : WEATHER_BREEZY;
    } else if (s == SEASON_SUMMER) {
        state.weather = (r < 55) ? WEATHER_CLEAR : (r < 75) ? WEATHER_BREEZY : (r < 90) ? WEATHER_CLOUDY : WEATHER_RAIN;
    } else if (s == SEASON_AUTUMN) {
        state.weather = (r < 30) ? WEATHER_CLEAR : (r < 60) ? WEATHER_BREEZY : (r < 85) ? WEATHER_CLOUDY : WEATHER_RAIN;
    } else {
        state.weather = (r < 35) ? WEATHER_CLEAR : (r < 70) ? WEATHER_CLOUDY : (r < 90) ? WEATHER_RAIN : WEATHER_BREEZY;
    }
    state.weatherHoursLeft = 6 + (nextRand() % 7); // 6-12 hours
}

static void stepOneHour(VillageState& state) {
    state.totalHours++;
    uint8_t hour = getHourOfDay(state);

    // Weather transitions
    if (state.weatherHoursLeft > 0) {
        state.weatherHoursLeft--;
    } else {
        rollNextWeather(state);
    }

    // Debate auto-resolution after 24 hours
    if (state.debate.active) {
        state.debate.hoursElapsed++;
        if (state.debate.hoursElapsed >= 24) {
            uint8_t pick = (nextRand() % 2);
            int8_t chosen = (pick == 0 || state.debate.optionB < 0) ? state.debate.optionA : state.debate.optionB;
            state.debate.active = false;
            state.activeLandmark = chosen;
            state.landmarkStage[chosen] = STAGE_STAKES;
            char buf[CHRONICLE_LEN];
            snprintf(buf, sizeof(buf), "Settled over tea: building %s!", LANDMARK_DEFS[chosen].shortName);
            addChronicle(state, buf);
        }
    }

    // Post-completion micro-festival every 72h once all 9 landmarks are done
    bool festivalNow = false;
    if (countCompletedLandmarks(state) == NUM_LANDMARKS) {
        if ((state.totalHours % 72) == 18) {
            state.festivalCount++;
            char buf[CHRONICLE_LEN];
            snprintf(buf, sizeof(buf), "%s Lantern Festival #%u!",
                     getSeasonName(getSeason(state)), state.festivalCount);
            addChronicle(state, buf);
        }
        festivalNow = ((state.totalHours % 72) >= 18 && (state.totalHours % 72) < 22);
    }

    // Compound buffs
    const bool hasBridge   = hasLandmark(state, 0);
    const bool hasPavilion = hasLandmark(state, 1);
    const bool hasSeedDome = hasLandmark(state, 2);
    const bool hasChime    = hasLandmark(state, 3);
    const bool hasMill     = hasLandmark(state, 4);
    const bool hasAqueduct = hasLandmark(state, 5);
    const bool hasLanterns = hasLandmark(state, 6);
    const bool hasPergola  = hasLandmark(state, 7);

    // Aggregate mechanical bonuses from AI-invented custom landmarks
    int aiMoodBoosts = 0, aiSpeedBoosts = 0, aiRainShields = 0, aiEnergyBoosts = 0, aiNightBoosts = 0;
    for (int c = 0; c < MAX_CUSTOM_SPRITES; c++) {
        if (!customSprites[c].active) continue;
        switch (customSprites[c].buffType) {
            case BUFF_MOOD_BOOST:  aiMoodBoosts++;   break;
            case BUFF_BUILD_SPEED: aiSpeedBoosts++;  break;
            case BUFF_RAIN_SHIELD: aiRainShields++;  break;
            case BUFF_ENERGY_REST: aiEnergyBoosts++; break;
            case BUFF_NIGHT_WORK:  aiNightBoosts++;  break;
        }
    }

    Weather w = static_cast<Weather>(state.weather);
    Season s = getSeason(state);

    for (int i = 0; i < NUM_VILLAGERS; i++) {
        VillagerState& v = state.villagers[i];
        const VillagerDef& def = VILLAGER_DEFS[i];

        if (!isAwakeHour(def, hour)) {
            v.activity = ACT_SLEEPING;
            float restGain = hasSeedDome ? 11.5f : 10.0f;
            v.energy = min(100.0f, v.energy + restGain);
            v.mood   = min(100.0f, v.mood + (hasPavilion ? 2.0f : 1.0f));
            continue;
        }

        // Passive compound mood effects
        if (hasPavilion) v.mood = min(100.0f, v.mood + 1.2f);
        if (aiMoodBoosts > 0) v.mood = min(100.0f, v.mood + 0.8f * aiMoodBoosts);
        if (aiEnergyBoosts > 0) v.energy = min(100.0f, v.energy + 1.5f * aiEnergyBoosts);
        if (hasChime && w == WEATHER_BREEZY) v.mood = min(100.0f, v.mood + 2.5f);
        if (hasAqueduct && (s == SEASON_SPRING || s == SEASON_SUMMER)) v.mood = min(100.0f, v.mood + 1.0f);
        if (w == WEATHER_RAIN && def.lovesRain) v.mood = min(100.0f, v.mood + 2.0f);
        if (w == WEATHER_RAIN && def.dislikesRain && !hasMill) v.mood = max(25.0f, v.mood - 1.5f);

        if (festivalNow) {
            v.activity = ACT_FESTIVAL;
            v.mood = min(100.0f, v.mood + 4.0f);
            v.energy = max(30.0f, v.energy - 1.5f);
            continue;
        }

        // Decide whether to build or rest
        if (state.activeLandmark >= 0 && v.energy >= 28.0f) {
            v.activity = ACT_BUILDING;
            const LandmarkDef& lm = LANDMARK_DEFS[state.activeLandmark];

            float affinity = (lm.passionVillager == i) ? 1.45f : 0.90f;
            float moodMult = 0.65f + (v.mood / 100.0f) * 0.60f; // 0.65x .. 1.25x
            float weatherMult = 1.0f;
            if (w == WEATHER_RAIN && !def.lovesRain && !hasMill) {
                weatherMult = (aiRainShields > 0) ? 0.85f : 0.65f;
            }
            float buffMult = 1.0f + (0.06f * aiSpeedBoosts);
            if (hasBridge) buffMult *= 1.10f;
            if ((hasLanterns || aiNightBoosts > 0) && (hour >= 18 || hour < 6)) buffMult *= 1.12f;

            float work = 0.21f * affinity * moodMult * weatherMult * buffMult;
            state.landmarkProgress[state.activeLandmark] += work;

            v.energy = max(10.0f, v.energy - 5.2f);
            v.mood   = max(20.0f, v.mood - 0.6f);

            // Occasional friendship bond bump
            if ((nextRand() % 24) == 0) {
                if (v.bondPts < 99) v.bondPts += (hasPergola ? 2 : 1);
            }
        } else {
            v.activity = (v.mood < 60.0f) ? ACT_TEA : ACT_RESTING;
            float restGain = hasSeedDome ? 13.0f : 11.0f;
            v.energy = min(100.0f, v.energy + restGain);
            v.mood   = min(100.0f, v.mood + 3.0f);
        }
    }

    // Check active landmark milestones
    if (state.activeLandmark >= 0) {
        int idx = state.activeLandmark;
        float req = static_cast<float>(LANDMARK_DEFS[idx].hoursRequired);
        float pct = (state.landmarkProgress[idx] / req) * 100.0f;

        if (pct >= 100.0f) {
            state.landmarkProgress[idx] = req;
            state.landmarkStage[idx] = STAGE_COMPLETE;
            char buf[CHRONICLE_LEN];
            snprintf(buf, sizeof(buf), "Completed %s!", LANDMARK_DEFS[idx].name);
            addChronicle(state, buf);
            for (int i = 0; i < NUM_VILLAGERS; i++) {
                state.villagers[i].mood = min(100.0f, state.villagers[i].mood + 15.0f);
            }
            startNextDebateOrFinish(state);
        } else if (pct >= 35.0f && state.landmarkStage[idx] < STAGE_SCAFFOLD) {
            state.landmarkStage[idx] = STAGE_SCAFFOLD;
            if (!state.halfwayLogged[idx]) {
                state.halfwayLogged[idx] = true;
                char buf[CHRONICLE_LEN];
                snprintf(buf, sizeof(buf), "Scaffolding up on %s!", LANDMARK_DEFS[idx].shortName);
                addChronicle(state, buf);
            }
        }
    }

    for (int i = 0; i < NUM_VILLAGERS; i++) {
        pickVillagerThought(state, i);
    }
    positionVillagers(state);
}

void advanceHours(VillageState& state, uint32_t hours) {
    for (uint32_t h = 0; h < hours; h++) {
        stepOneHour(state);
    }
}

bool castPatronVote(VillageState& state, uint8_t choiceIndex) {
    if (!state.debate.active) return false;
    int8_t chosen = (choiceIndex == 0 || state.debate.optionB < 0) ? state.debate.optionA : state.debate.optionB;
    if (chosen < 0 || chosen >= NUM_LANDMARKS) return false;

    state.debate.active = false;
    state.activeLandmark = chosen;
    state.landmarkStage[chosen] = STAGE_STAKES;

    char buf[CHRONICLE_LEN];
    snprintf(buf, sizeof(buf), "Patron chose %s!", LANDMARK_DEFS[chosen].shortName);
    addChronicle(state, buf);

    for (int i = 0; i < NUM_VILLAGERS; i++) {
        pickVillagerThought(state, i);
    }
    positionVillagers(state);
    return true;
}

bool patronOfferTea(VillageState& state, uint8_t villagerIdx) {
    if (villagerIdx >= NUM_VILLAGERS) return false;
    if (state.totalHours < state.teaReadyHour) return false;

    VillagerState& v = state.villagers[villagerIdx];
    v.mood = min(100.0f, v.mood + 18.0f);
    v.energy = min(100.0f, v.energy + 15.0f);
    v.activity = ACT_TEA;
    strncpy(v.thought, "Oh! Warm Patron tea! Thank you!", THOUGHT_LEN - 1);
    state.teaReadyHour = state.totalHours + 4;

    char buf[CHRONICLE_LEN];
    snprintf(buf, sizeof(buf), "Shared warm tea with %s.", VILLAGER_DEFS[villagerIdx].name);
    addChronicle(state, buf);
    return true;
}

bool patronOfferPraise(VillageState& state, uint8_t villagerIdx) {
    if (villagerIdx >= NUM_VILLAGERS) return false;
    if (state.totalHours < state.praiseReadyHour) return false;

    VillagerState& v = state.villagers[villagerIdx];
    v.mood = min(100.0f, v.mood + 14.0f);
    strncpy(v.thought, "Beaming with quiet pride!", THOUGHT_LEN - 1);
    if (state.activeLandmark >= 0) {
        state.landmarkProgress[state.activeLandmark] += 1.0f;
    }
    state.praiseReadyHour = state.totalHours + 4;

    char buf[CHRONICLE_LEN];
    snprintf(buf, sizeof(buf), "Praised %s's craftsmanship.", VILLAGER_DEFS[villagerIdx].name);
    addChronicle(state, buf);
    return true;
}

bool patronRingChime(VillageState& state) {
    if (state.totalHours < state.chimeReadyHour) return false;
    for (int i = 0; i < NUM_VILLAGERS; i++) {
        state.villagers[i].mood = min(100.0f, state.villagers[i].mood + 10.0f);
    }
    state.chimeReadyHour = state.totalHours + 4;
    addChronicle(state, "A gentle wind-chime echoed across Mossglen.");
    return true;
}

void setWeatherOverride(VillageState& state, Weather w) {
    state.weather = static_cast<uint8_t>(w);
    state.weatherHoursLeft = 8;
    for (int i = 0; i < NUM_VILLAGERS; i++) {
        pickVillagerThought(state, i);
    }
}

uint16_t getWeek(const VillageState& state) {
    return (state.totalHours / (24 * 7)) + 1;
}

uint8_t getDayOfWeek(const VillageState& state) {
    return ((state.totalHours / 24) % 7) + 1;
}

uint8_t getHourOfDay(const VillageState& state) {
    return state.totalHours % 24;
}

Season getSeason(const VillageState& state) {
    // 2-week seasonal drift (14 days = 336 hours per season)
    return static_cast<Season>((state.totalHours / 336) % 4);
}

const char* getSeasonName(Season s) {
    switch (s) {
        case SEASON_SPRING: return "SPRING";
        case SEASON_SUMMER: return "SUMMER";
        case SEASON_AUTUMN: return "AUTUMN";
        case SEASON_WINTER: return "WINTER";
    }
    return "SPRING";
}

const char* getWeatherName(Weather w) {
    switch (w) {
        case WEATHER_CLEAR:  return "CLEAR";
        case WEATHER_CLOUDY: return "CLOUDY";
        case WEATHER_RAIN:   return "RAIN";
        case WEATHER_BREEZY: return "BREEZY";
    }
    return "CLEAR";
}

const char* getActivityName(Activity a) {
    switch (a) {
        case ACT_SLEEPING: return "Sleeping";
        case ACT_BUILDING: return "Building";
        case ACT_RESTING:  return "Resting";
        case ACT_TEA:      return "Tea Break";
        case ACT_FESTIVAL: return "Festival";
    }
    return "Resting";
}

bool isNight(const VillageState& state) {
    uint8_t h = getHourOfDay(state);
    return (h >= 20 || h < 6);
}

int countCompletedLandmarks(const VillageState& state) {
    int c = 0;
    for (int i = 0; i < NUM_LANDMARKS; i++) {
        if (state.landmarkStage[i] == STAGE_COMPLETE) c++;
    }
    return c;
}

int getActiveProgressPct(const VillageState& state) {
    if (state.activeLandmark < 0) return 0;
    float req = static_cast<float>(LANDMARK_DEFS[state.activeLandmark].hoursRequired);
    int pct = static_cast<int>((state.landmarkProgress[state.activeLandmark] / req) * 100.0f);
    return constrain(pct, 0, 100);
}

const ChronicleEntry* getChronicleFromNewest(const VillageState& state, int offset) {
    if (offset < 0 || offset >= state.chronicleCount) return nullptr;
    int idx = (static_cast<int>(state.chronicleHead) - 1 - offset + MAX_CHRONICLE * 4) % MAX_CHRONICLE;
    return &state.chronicle[idx];
}

void printStateSummary(const VillageState& state) {
    Serial.println("========== MOSSGLEN STATE ==========");
    Serial.printf("Time: W%u D%u %02u:00 (total %luh) | Season: %s | Weather: %s\n",
                  getWeek(state), getDayOfWeek(state), getHourOfDay(state),
                  (unsigned long)state.totalHours,
                  getSeasonName(getSeason(state)),
                  getWeatherName(static_cast<Weather>(state.weather)));
    Serial.printf("Landmarks Completed: %d / %d\n", countCompletedLandmarks(state), NUM_LANDMARKS);
    if (state.debate.active) {
        Serial.printf("ACTIVE DEBATE (%uh/24h): [1] %s  vs  [2] %s\n",
                      state.debate.hoursElapsed,
                      LANDMARK_DEFS[state.debate.optionA].name,
                      state.debate.optionB >= 0 ? LANDMARK_DEFS[state.debate.optionB].name : "(none)");
    } else if (state.activeLandmark >= 0) {
        Serial.printf("Active Build: %s (%d%%, stage %u)\n",
                      LANDMARK_DEFS[state.activeLandmark].name,
                      getActiveProgressPct(state),
                      state.landmarkStage[state.activeLandmark]);
    } else {
        Serial.printf("Sanctuary Complete! Festivals held: %u\n", state.festivalCount);
    }
    for (int i = 0; i < NUM_VILLAGERS; i++) {
        const VillagerState& v = state.villagers[i];
        Serial.printf("  %-4s | %-9s | Mood:%3d Energy:%3d | %s\n",
                      VILLAGER_DEFS[i].name,
                      getActivityName(static_cast<Activity>(v.activity)),
                      (int)v.mood, (int)v.energy, v.thought);
    }
    Serial.println("====================================");
}

} // namespace mossglen
