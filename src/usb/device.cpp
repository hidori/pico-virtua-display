// USB device (see device.h)

#include "device.h"

#include <Adafruit_TinyUSB.h>

#include "video.h"

// Name of the device on the host. The web page finds the camera by this name (see SPEC.md)
static const char *const DEVICE_NAME = "Pico UVC Display";

// Settings HID: a vendor-defined collection, with the report ID of the requests and the responses (see SPEC.md)
static const uint8_t SETTINGS_REPORT_ID = 2;
static uint8_t const SETTINGS_DESCRIPTOR[] = {
  TUD_HID_REPORT_DESC_GENERIC_INOUT(SETTINGS_REPORT_SIZE, HID_REPORT_ID(SETTINGS_REPORT_ID))};
static Adafruit_USBD_HID settings;

// The buffer of the library is too small for the descriptors of the camera
static uint8_t configuration[768];

// The last request, passed from the USB interrupt to loop()
static uint8_t receivedRequest[SETTINGS_REPORT_SIZE];
static volatile bool hasRequest;

// How long USB stays disconnected. Chrome on Windows may ignore a camera that comes back within 4 seconds
static const uint32_t DISCONNECTED_MS = 5000;

// Time for the host to take the response before USB is disconnected
static const uint32_t RESPONSE_MS = 100;

static enum { CONNECTED, DISCONNECTING, DISCONNECTED } connection = CONNECTED;
static uint32_t connectionChangedMs;
static int nextScreenWidth;
static int nextScreenHeight;

// Runs in the USB interrupt, so only keep the request here. The page waits for the response before the next request
static void onReport(uint8_t reportId, hid_report_type_t type, uint8_t const *buffer, uint16_t size) {
  // The host sends a request either by SET_REPORT, or to the OUT endpoint. TinyUSB leaves the report ID of the latter in the
  // buffer, and passes 0 as the ID
  if (reportId == 0 && size > 0) {
    reportId = buffer[0];
    buffer++;
    size--;
  }
  if (type != HID_REPORT_TYPE_OUTPUT || reportId != SETTINGS_REPORT_ID || hasRequest) {
    return;
  }
  memset(receivedRequest, 0, sizeof(receivedRequest));
  memcpy(receivedRequest, buffer, min(size, sizeof(receivedRequest)));
  hasRequest = true;
}

void setupUsb(int screenWidth, int screenHeight) {
  TinyUSBDevice.setConfigurationBuffer(configuration, sizeof(configuration));
  TinyUSBDevice.setProductDescriptor(DEVICE_NAME);

  setupVideo(DEVICE_NAME, screenWidth, screenHeight);

  settings.enableOutEndpoint(true);
  settings.setReportDescriptor(SETTINGS_DESCRIPTOR, sizeof(SETTINGS_DESCRIPTOR));
  settings.setStringDescriptor(DEVICE_NAME);
  settings.setReportCallback(nullptr, onReport);
  settings.begin();

  // USB has already started before setup(), so re-enumerate to apply the settings above
  if (TinyUSBDevice.mounted()) {
    TinyUSBDevice.detach();
    delay(10);
    TinyUSBDevice.attach();
  }
}

void serviceUsb() {
  uint32_t elapsedMs = millis() - connectionChangedMs;
  if (connection == DISCONNECTING && elapsedMs >= RESPONSE_MS) {
    TinyUSBDevice.detach();
    connection = DISCONNECTED;
    connectionChangedMs = millis();
  } else if (connection == DISCONNECTED && elapsedMs >= DISCONNECTED_MS) {
    resizeVideo(nextScreenWidth, nextScreenHeight);
    TinyUSBDevice.attach();
    connection = CONNECTED;
  }
}

void reconnectUsb(int screenWidth, int screenHeight) {
  nextScreenWidth = screenWidth;
  nextScreenHeight = screenHeight;
  if (connection == CONNECTED) {
    connection = DISCONNECTING;
    connectionChangedMs = millis();
  }
}

bool receiveSettingsRequest(uint8_t *request) {
  if (!hasRequest) {
    return false;
  }
  memcpy(request, receivedRequest, sizeof(receivedRequest));
  hasRequest = false;
  return true;
}

void sendSettingsResponse(uint8_t command, uint8_t result, uint8_t const *data, size_t size) {
  uint8_t response[SETTINGS_REPORT_SIZE] = {command, result};
  if (size > 0) {
    memcpy(response + 2, data, size);
  }
  // TinyUSB runs in an interrupt, which would wait forever for a lock that this call holds
  noInterrupts();
  settings.sendReport(SETTINGS_REPORT_ID, response, sizeof(response));
  interrupts();
}
