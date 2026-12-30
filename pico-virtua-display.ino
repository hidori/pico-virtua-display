// Virtual display: shows the screen of a display device as a USB camera

#include "src/pattern/pattern.h"
#include "src/usb/video.h"

static uint8_t screen[VIDEO_WIDTH * VIDEO_HEIGHT];
static uint32_t frameNumber;

void setup() {
  setupVideo();
}

void loop() {
  if (isVideoFrameDue()) {
    drawTestPattern(screen, VIDEO_WIDTH, VIDEO_HEIGHT, frameNumber++);
    sendVideoFrame(screen);
  }
}
