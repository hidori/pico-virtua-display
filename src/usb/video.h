// USB camera (UVC) that sends the screen to the host as Motion JPEG

#pragma once

#include <stdint.h>

// Default frame rate, which is also the highest (see SPEC.md)
const int VIDEO_FRAME_RATE = 30;

// Add the camera to the USB device. name: shown on the host, screenWidth and screenHeight: size of the screen, which decides
// the frame sizes that the host can choose (see SPEC.md)
void setupVideo(const char *name, int screenWidth, int screenHeight);

// Change the size of the screen. Call it while USB is disconnected, because the host only reads the frame sizes at first
void resizeVideo(int screenWidth, int screenHeight);

// Whether an application is receiving the video
bool isVideoReceived();

// Send the frame made before when it is time to do so. Returns whether the next frame can be made with sendVideoFrame()
bool isVideoFrameDue();

// Make a frame of the screen (brightness of each pixel, 0: off. The others must be the same). Call it only when a frame is
// due. The frame is made while the one before it is being sent, so it is sent one frame later
void sendVideoFrame(uint8_t const *screen);
