// Virtual display: shows the screen of a display device as a USB camera

#include "src/i2c/target.h"
#include "src/pattern/pattern.h"
#include "src/ssd1306/ssd1306.h"
#include "src/usb/video.h"

// I2C address of the display (see SPEC.md)
static const uint8_t I2C_ADDRESS = 0x3C;

static_assert(SSD1306_WIDTH == VIDEO_WIDTH && SSD1306_HEIGHT == VIDEO_HEIGHT, "The video must have the size of the screen");

static Ssd1306 display;
static uint8_t screen[VIDEO_WIDTH * VIDEO_HEIGHT];
static uint32_t frameNumber;
static uint32_t lastUs;

void setup() {
  setupVideo();
  setI2cTargetStatus(display.status());
  setupI2cTarget(I2C_ADDRESS);
  lastUs = micros();
}

static void updateDisplay() {
  uint8_t byte;
  bool isFirst;
  while (readI2cTarget(&byte, &isFirst)) {
    display.receive(byte, isFirst);
  }
  setI2cTargetStatus(display.status());

  uint32_t nowUs = micros();
  display.advance(nowUs - lastUs);
  lastUs = nowUs;
}

void loop() {
  updateDisplay();
  if (isVideoFrameDue()) {
    // Until something is sent to the display, show that the video works
    if (display.hasReceived()) {
      display.draw(screen);
    } else {
      drawTestPattern(screen, VIDEO_WIDTH, VIDEO_HEIGHT, frameNumber++);
    }
    sendVideoFrame(screen);
  }
}
