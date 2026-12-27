#pragma once

#include <GxEPD2_BW.h>
#include "sim.h"
#include "net_sync.h"

namespace mossglen {

enum UiView : uint8_t {
    VIEW_DIORAMA = 0,
    VIEW_VILLAGER_CARD = 1,
    VIEW_MENU = 2,
    VIEW_PROJECTS = 3,
    VIEW_CHRONICLE = 4,
    VIEW_ROSTER = 5,
    VIEW_WIFI_SETUP = 6,
    VIEW_CONFIRM_RESET = 7,
};

struct UiState {
    UiView view;
    uint8_t focusedVillager; // 0..4
    uint8_t cardSelection;   // 0 = Tea, 1 = Praise
    uint8_t menuSelection;   // 0..5
    uint8_t voteSelection;   // 0 = A, 1 = B
    uint8_t chronicleScroll; // 0..MAX_CHRONICLE-1
    char toast[48];
    uint8_t partialRefreshCount;
    LinkMode linkMode;
};

#if MOSSGLEN_EPD_SSD1683
using DisplayType = GxEPD2_BW<GxEPD2_420_GDEY042T81, GxEPD2_420_GDEY042T81::HEIGHT>;
#else
using DisplayType = GxEPD2_BW<GxEPD2_420_SE0420NQ04, GxEPD2_420_SE0420NQ04::HEIGHT>;
#endif

void renderScreen(DisplayType& display, const VillageState& state, UiState& ui, bool forceFullRefresh);

} // namespace mossglen
