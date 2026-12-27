#pragma once

#include "sim.h"

namespace mossglen {

bool storageInit();
bool storageLoad(VillageState& state);
bool storageSave(const VillageState& state);
bool storageReset();

} // namespace mossglen
