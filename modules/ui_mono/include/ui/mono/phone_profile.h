#pragma once

// The ESP-IDF T-Deck baseline also builds the portrait screen family.
// Only the Pro selects the phone launcher and touch/keyboard controls.
#if defined(ARDUINO_T_DECK_PRO)
#define TRAIL_MATE_PHONE_UI 1
#else
#define TRAIL_MATE_PHONE_UI 0
#endif
