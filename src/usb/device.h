// USB device: its configuration, its connection, and the settings HID that the web page uses

#pragma once

#include <stddef.h>
#include <stdint.h>

// Size of a request and of a response of the settings HID, without the report ID (see SPEC.md)
const uint8_t SETTINGS_REPORT_SIZE = 63;

// Set up the USB device: a camera that shows a screen of this size, and the settings HID
void setupUsb(int screenWidth, int screenHeight);

// Disconnect USB for a while when reconnectUsb() was called. Call it often
void serviceUsb();

// Start to disconnect USB, and connect it again with a screen of this size after a time that is long enough for browsers to
// notice (see SPEC.md)
void reconnectUsb(int screenWidth, int screenHeight);

// Take the next request from the web page (SETTINGS_REPORT_SIZE bytes). Returns false if there is none
bool receiveSettingsRequest(uint8_t *request);

// Send a response to the web page
void sendSettingsResponse(uint8_t command, uint8_t result, uint8_t const *data, size_t size);
