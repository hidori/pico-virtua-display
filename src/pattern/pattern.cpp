// Test pattern (see pattern.h)

#include "pattern.h"

// Size of the square at the top left corner, which shows the orientation
static const int CORNER_SIZE = 16;

// Height of the moving bar at the bottom, and its width
static const int BAR_HEIGHT = 8;
static const int BAR_WIDTH = 8;

// Whether the pixel is on:
// - the border of one pixel, to see that no edge is cut off
// - the square at the top left corner, to see that the image is not flipped
// - the checkerboard of one pixel in the right half, to see that the pixels are not blurred
// - the moving bar at the bottom, to see that the video is running
static bool isPixelOn(int x, int y, int width, int height, uint32_t frameNumber) {
  if (x == 0 || y == 0 || x == width - 1 || y == height - 1) {
    return true;
  }
  if (y >= height - 2 - BAR_HEIGHT) {
    int barX = frameNumber % width;
    return y >= height - 1 - BAR_HEIGHT && x >= barX && x < barX + BAR_WIDTH;
  }
  if (x >= 2 && x < 2 + CORNER_SIZE && y >= 2 && y < 2 + CORNER_SIZE) {
    return true;
  }
  return x >= width / 2 && x < width - 2 && y >= 2 && (x + y) % 2 == 0;
}

void drawTestPattern(uint8_t *screen, int width, int height, uint32_t frameNumber) {
  for (int y = 0; y < height; y++) {
    for (int x = 0; x < width; x++) {
      *screen++ = isPixelOn(x, y, width, height, frameNumber) ? 255 : 0;
    }
  }
}
