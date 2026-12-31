// Display that keeps its state over the reset button (see kept_display.h)

#include "kept_display.h"

#include <Arduino.h>
#include <hardware/structs/vreg_and_chip_reset.h>
#include <hardware/watchdog.h>
#include <new>

// The RAM of the RP2040 keeps its contents over the reset button, but the startup code clears the usual variables, so use the
// section that it leaves as it is. The build that has stored the display there is kept with it, because the RAM has random
// contents after the power is turned on, and another build may arrange the display in another way
static const char BUILD[] = __DATE__ " " __TIME__;
static char __uninitialized_ram(keptBuild)[sizeof(BUILD)];
alignas(Ssd1306) static uint8_t __uninitialized_ram(displayMemory)[sizeof(Ssd1306)];

// After the firmware is written, the boot loader restarts the board by the watchdog. The flag of the button may still be set
// then, if the button was used to start the boot loader
static bool wasResetByButton() {
  return (vreg_and_chip_reset_hw->chip_reset & VREG_AND_CHIP_RESET_CHIP_RESET_HAD_RUN_BITS) && !watchdog_caused_reboot();
}

Ssd1306 &setupKeptDisplay() {
  if (wasResetByButton() && memcmp(keptBuild, BUILD, sizeof(BUILD)) == 0) {
    Ssd1306 *display = reinterpret_cast<Ssd1306 *>(displayMemory);
    display->resume();
    return *display;
  }
  memcpy(keptBuild, BUILD, sizeof(BUILD));
  return *new (displayMemory) Ssd1306();
}
