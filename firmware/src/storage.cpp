#include "storage.h"
#include <LittleFS.h>

namespace mossglen {

constexpr const char* SAVE_PATH = "/mossglen.bin";
static bool fsReady = false;

bool storageInit() {
    if (LittleFS.begin(true)) {
        fsReady = true;
        return true;
    }
    Serial.println("[STORAGE] LittleFS mount failed.");
    return false;
}

bool storageLoad(VillageState& state) {
    if (!fsReady || !LittleFS.exists(SAVE_PATH)) return false;
    File f = LittleFS.open(SAVE_PATH, "r");
    if (!f) return false;
    if (f.size() != sizeof(VillageState)) {
        f.close();
        return false;
    }
    VillageState tmp;
    size_t n = f.read(reinterpret_cast<uint8_t*>(&tmp), sizeof(VillageState));
    f.close();
    if (n != sizeof(VillageState) || tmp.magic != 0x4D4F5353 || tmp.version != 1) {
        return false;
    }
    state = tmp;
    return true;
}

bool storageSave(const VillageState& state) {
    if (!fsReady) return false;
    File f = LittleFS.open(SAVE_PATH, "w");
    if (!f) return false;
    size_t n = f.write(reinterpret_cast<const uint8_t*>(&state), sizeof(VillageState));
    f.close();
    return (n == sizeof(VillageState));
}

bool storageReset() {
    if (!fsReady) return false;
    if (LittleFS.exists(SAVE_PATH)) {
        return LittleFS.remove(SAVE_PATH);
    }
    return true;
}

} // namespace mossglen
