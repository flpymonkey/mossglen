#pragma once

#include <Arduino.h>
#include <stdint.h>

namespace mossglen {

constexpr int NUM_VILLAGERS = 5;
constexpr int NUM_LANDMARKS = 9;
constexpr int MAX_CHRONICLE = 24;
constexpr int CHRONICLE_LEN = 64;
constexpr int THOUGHT_LEN   = 56;

enum VillagerId : uint8_t {
    V_BRAM = 0,
    V_PIP  = 1,
    V_FERN = 2,
    V_T04  = 3,
    V_KAI  = 4,
};

enum Weather : uint8_t {
    WEATHER_CLEAR = 0,
    WEATHER_CLOUDY = 1,
    WEATHER_RAIN = 2,
    WEATHER_BREEZY = 3,
};

enum Season : uint8_t {
    SEASON_SPRING = 0,
    SEASON_SUMMER = 1,
    SEASON_AUTUMN = 2,
    SEASON_WINTER = 3,
};

enum BuildStage : uint8_t {
    STAGE_UNBUILT  = 0,
    STAGE_STAKES   = 1, // 0-34%
    STAGE_SCAFFOLD = 2, // 35-99%
    STAGE_COMPLETE = 3, // 100%
};

enum Activity : uint8_t {
    ACT_SLEEPING = 0,
    ACT_BUILDING = 1,
    ACT_RESTING  = 2,
    ACT_TEA      = 3,
    ACT_FESTIVAL = 4,
};

struct VillagerDef {
    const char* name;
    const char* role;
    const char* traits;
    uint8_t wakeHour;
    uint8_t sleepHour;
    uint8_t friendId;
    int8_t tiffId; // -1 if none
    bool lovesRain;
    bool dislikesRain;
    bool lovesBreeze;
    int16_t restX;
    int16_t restY;
};

struct LandmarkDef {
    const char* name;
    const char* shortName;
    const char* buffDesc;
    const char* pitchQuote;
    uint8_t passionVillager;
    uint16_t hoursRequired;
    int16_t x;
    int16_t y;
};

struct VillagerState {
    float mood;       // 0.0 - 100.0
    float energy;     // 0.0 - 100.0
    uint8_t activity; // Activity enum
    uint8_t bondPts;  // friendship counter
    int16_t posX;
    int16_t posY;
    int16_t targetX;
    int16_t targetY;
    int8_t facing;    // -1 left, +1 right
    uint8_t animFrame;
    uint8_t workTicks;
    bool carrying;
    char thought[THOUGHT_LEN];
};

struct DebateState {
    bool active;
    int8_t optionA;      // Landmark index
    int8_t optionB;      // Landmark index (-1 if only 1 left)
    uint8_t hoursElapsed; // auto-resolves at 24h
};

struct ChronicleEntry {
    uint32_t simHour;
    char text[CHRONICLE_LEN];
};

struct VillageState {
    uint32_t magic;
    uint16_t version;
    uint32_t totalHours;      // starts at 8 (Week 1, Day 1, 08:00)
    uint8_t weather;          // Weather enum
    uint8_t weatherHoursLeft;
    bool buzzerEnabled;
    bool motionEnabled;
    uint16_t sceneTick;
    uint8_t syncedMinute;     // 0..59 from NTP when Wi-Fi synced
    bool ntpSynced;

    int8_t activeLandmark;    // -1 when debating or all complete
    float landmarkProgress[NUM_LANDMARKS];
    uint8_t landmarkStage[NUM_LANDMARKS]; // BuildStage
    bool halfwayLogged[NUM_LANDMARKS];

    DebateState debate;
    VillagerState villagers[NUM_VILLAGERS];

    // Patron 4-hour cooldowns (stored as simHour when next available)
    uint32_t teaReadyHour;
    uint32_t praiseReadyHour;
    uint32_t chimeReadyHour;

    uint16_t festivalCount;
    uint8_t chronicleCount;
    uint8_t chronicleHead;
    ChronicleEntry chronicle[MAX_CHRONICLE];
};

extern const VillagerDef VILLAGER_DEFS[NUM_VILLAGERS];
extern const LandmarkDef LANDMARK_DEFS[NUM_LANDMARKS];

void initVillage(VillageState& state);
void advanceHours(VillageState& state, uint32_t hours);
void stepVillagerMotion(VillageState& state);
bool castPatronVote(VillageState& state, uint8_t choiceIndex); // 0 = optionA, 1 = optionB
bool patronOfferTea(VillageState& state, uint8_t villagerIdx);
bool patronOfferPraise(VillageState& state, uint8_t villagerIdx);
bool patronRingChime(VillageState& state);
void setWeatherOverride(VillageState& state, Weather w);

// Calendar & helper queries
uint16_t getWeek(const VillageState& state);
uint8_t getDayOfWeek(const VillageState& state);
uint8_t getHourOfDay(const VillageState& state);
Season getSeason(const VillageState& state);
const char* getSeasonName(Season s);
const char* getWeatherName(Weather w);
const char* getActivityName(Activity a);
bool isNight(const VillageState& state);
int countCompletedLandmarks(const VillageState& state);
int getActiveProgressPct(const VillageState& state);
const ChronicleEntry* getChronicleFromNewest(const VillageState& state, int offset);
void addChronicle(VillageState& state, const char* msg);
void printStateSummary(const VillageState& state);

} // namespace mossglen
