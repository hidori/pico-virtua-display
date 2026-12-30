// USB camera (UVC) that sends the screen to the host

#pragma once

#include <stdint.h>

// Size of the video, and its default frame rate (see SPEC.md)
const int VIDEO_WIDTH = 128;
const int VIDEO_HEIGHT = 64;
const int VIDEO_FRAME_RATE = 30;

// Set up the USB device
void setupVideo();

// Whether the host is receiving the video and it is time to send the next frame
bool isVideoFrameDue();

// Send the screen (VIDEO_WIDTH x VIDEO_HEIGHT, brightness of each pixel, 0: off, 255: maximum). Call it only when a frame is due
void sendVideoFrame(uint8_t const *screen);
