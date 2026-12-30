// JPEG encoder for the screen: enlarges each pixel to a square with sharp edges, and centers the picture on a black frame

#pragma once

#include <stddef.h>
#include <stdint.h>

// Size of the largest frame that the encoder makes for a screen of up to 128x64 pixels (see test/jpeg_test.cpp)
const size_t JPEG_MAX_SIZE = 32768;

struct JpegLayout {
  uint16_t screenWidth, screenHeight;  // multiples of 8 (pixels)
  uint16_t frameWidth, frameHeight;    // at least the size of the enlarged screen
  uint8_t scale;                       // 2, 4 or a multiple of 8
};

// Prepare the tables. Call it once before encodeJpeg()
void setupJpeg();

// Encode the screen (screenWidth x screenHeight, brightness of each pixel). All of the pixels that are not 0 must have the
// same brightness. Returns the length of the frame, or 0 if it does not fit in the buffer
size_t encodeJpeg(uint8_t const *screen, JpegLayout const &layout, uint8_t *buffer, size_t bufferSize);
