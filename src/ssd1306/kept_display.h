// Display that keeps its settings and its screen over the reset button
//
// The host sends the settings (display on, addressing mode, etc.) only when it starts, and the button does not reset the host.
// Without them, the display would stay off until the host starts again

#pragma once

#include "ssd1306.h"

// Get the display: as it was before the reset button was pressed, or just reset after the power is turned on or the firmware
// is written. Call it once at the start
Ssd1306 &setupKeptDisplay();
