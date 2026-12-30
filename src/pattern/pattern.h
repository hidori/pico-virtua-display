// Test pattern, to check the video without a display controller connected

#pragma once

#include <stdint.h>

// Draw the pattern on the screen (one byte per pixel, 0: off, 1: on). A bar moves by one pixel for each frame number
void drawTestPattern(uint8_t *screen, int width, int height, uint32_t frameNumber);
