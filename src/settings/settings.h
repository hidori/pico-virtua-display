// Settings: kept in the flash memory, and changed from the web page over the settings HID (see SPEC.md)

#pragma once

#include <stdint.h>

#include "../ssd1306/ssd1306.h"

// Load the settings
void setupSettings();

// Handle a request from the web page, if there is one
void serviceSettings();

// Panel of the display
Ssd1306Panel const &currentPanel();

// I2C address of the display
uint8_t currentI2cAddress();
