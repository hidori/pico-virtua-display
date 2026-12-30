// Settings (see settings.h)

#include "settings.h"

#include <EEPROM.h>

#include "../i2c/target.h"
#include "../usb/device.h"
#include "../usb/video.h"

enum Command : uint8_t { RECONNECT = 0x01, GET_SETTINGS = 0x02, SET_SETTINGS = 0x03 };

enum Result : uint8_t { OK = 0x00, UNKNOWN_COMMAND = 0x01, INVALID_ARGUMENT = 0x02, BUSY = 0x03 };

// As they are sent and saved. Add new ones at the end
struct Settings {
  uint8_t panel;
  uint8_t i2cAddress;
};
static const uint8_t I2C_ADDRESSES[] = {0x3C, 0x3D};
static Settings settings = {0, I2C_ADDRESSES[0]};

// The settings follow this mark in the flash memory
static const uint32_t SAVED_MARK = 0x31445650;  // "PVD1"
static const int MARK_POSITION = 0;
static const int SETTINGS_POSITION = sizeof(SAVED_MARK);
static const int SAVED_SIZE = 256;

static bool isValid(Settings const &candidate) {
  bool isAddressValid = false;
  for (uint8_t address : I2C_ADDRESSES) {
    isAddressValid |= candidate.i2cAddress == address;
  }
  return candidate.panel < SSD1306_PANEL_COUNT && isAddressValid;
}

void setupSettings() {
  EEPROM.begin(SAVED_SIZE);
  uint32_t mark = 0;
  Settings saved = {};
  EEPROM.get(MARK_POSITION, mark);
  EEPROM.get(SETTINGS_POSITION, saved);
  if (mark == SAVED_MARK && isValid(saved)) {
    settings = saved;
  }
}

Ssd1306Panel const &currentPanel() {
  return SSD1306_PANELS[settings.panel];
}

uint8_t currentI2cAddress() {
  return settings.i2cAddress;
}

static Result reconnect() {
  // Do not cut off the video that an application is showing
  if (isVideoReceived()) {
    return BUSY;
  }
  reconnectUsb(currentPanel().width, currentPanel().height);
  return OK;
}

static Result changeSettings(Settings const &changed) {
  if (!isValid(changed)) {
    return INVALID_ARGUMENT;
  }
  // The frame sizes depend on the panel, and the host only reads them when USB is connected
  bool needsReconnection = changed.panel != settings.panel;
  if (needsReconnection && isVideoReceived()) {
    return BUSY;
  }
  settings = changed;
  EEPROM.put(MARK_POSITION, SAVED_MARK);
  EEPROM.put(SETTINGS_POSITION, settings);
  EEPROM.commit();
  setI2cTargetAddress(settings.i2cAddress);
  return needsReconnection ? reconnect() : OK;
}

void serviceSettings() {
  uint8_t request[SETTINGS_REPORT_SIZE];
  if (!receiveSettingsRequest(request)) {
    return;
  }
  uint8_t command = request[0];
  Result result = UNKNOWN_COMMAND;
  switch (command) {
    case RECONNECT:
      result = reconnect();
      break;
    case GET_SETTINGS:
      result = OK;
      break;
    case SET_SETTINGS: {
      Settings changed;
      memcpy(&changed, request + 1, sizeof(changed));
      result = changeSettings(changed);
      break;
    }
  }
  // The settings after the request
  sendSettingsResponse(command, result, reinterpret_cast<uint8_t const *>(&settings), sizeof(settings));
}
