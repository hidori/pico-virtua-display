// Virtual display: shows the screen of a display device as a USB camera

#include "src/i2c/target.h"
#include "src/jpeg/jpeg.h"
#include "src/pattern/pattern.h"
#include "src/settings/settings.h"
#include "src/ssd1306/kept_display.h"
#include "src/usb/device.h"
#include "src/usb/video.h"

static Ssd1306 *display;
static uint8_t screen[SSD1306_WIDTH * SSD1306_HEIGHT];
static uint32_t frameNumber;
static uint32_t lastUs;

void setup() {
  display = &setupKeptDisplay();
  setupSettings();
  setupUsb(currentPanel().width, currentPanel().height);
  setI2cTargetStatus(display->status());
  setupI2cTarget(currentI2cAddress());
  setupJpeg();
  lastUs = micros();
}

static void updateDisplay() {
  uint8_t byte;
  bool isFirst;
  while (readI2cTarget(&byte, &isFirst)) {
    display->receive(byte, isFirst);
  }
  setI2cTargetStatus(display->status());

  uint32_t nowUs = micros();
  display->advance(nowUs - lastUs);
  lastUs = nowUs;
}

void loop() {
  updateDisplay();
  serviceSettings();
  serviceUsb();
  if (isVideoFrameDue()) {
    // Until something is sent to the display, show that the video works
    Ssd1306Panel const &panel = currentPanel();
    if (display->hasReceived()) {
      display->draw(screen, panel);
    } else {
      drawTestPattern(screen, panel.width, panel.height, frameNumber++);
    }
    sendVideoFrame(screen);
  }
}
