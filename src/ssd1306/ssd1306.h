// SSD1306, the controller of an OLED display: interprets what is sent over I2C, and draws the screen

#pragma once

#include <stdint.h>

// Size of the memory of the controller, and of the largest panel
const int SSD1306_WIDTH = 128;
const int SSD1306_HEIGHT = 64;

// A panel uses only a part of the outputs of the controller
struct Ssd1306Panel {
  uint8_t width;
  uint8_t height;
  uint8_t firstColumn;  // column address of the left edge, when the segments are remapped
};

// Panels of the usual modules. The order is that of the setting (see SPEC.md)
const Ssd1306Panel SSD1306_PANELS[] = {
  {128, 64, 0}, {128, 32, 0}, {96, 16, 0}, {72, 40, 28}, {64, 48, 32}, {64, 32, 32}};
const int SSD1306_PANEL_COUNT = sizeof(SSD1306_PANELS) / sizeof(*SSD1306_PANELS);

class Ssd1306 {
public:
  // Receive a byte sent over I2C. isFirst: whether it is the first byte after the address
  void receive(uint8_t byte, bool isFirst);

  // Go on with the same settings and screen, after a break in what is received
  void resume();

  // Whether anything has been received
  bool hasReceived() const {
    return received;
  }

  // Status register, sent when the host reads from the display
  uint8_t status() const;

  // Let the time pass, to scroll
  void advance(uint32_t elapsedUs);

  // Draw what the panel shows (its width x its height, brightness of each pixel, 0: off, 255: maximum)
  void draw(uint8_t *screen, Ssd1306Panel const &panel) const;

private:
  static const int PAGES = SSD1306_HEIGHT / 8;
  static const int MAX_PARAMETERS = 6;

  // Values of the memory addressing mode
  enum AddressingMode : uint8_t { HORIZONTAL = 0, VERTICAL = 1, PAGE = 2 };

  void receiveCommand(uint8_t byte);
  void runCommand();
  void writeData(uint8_t data);
  void setUpScroll(bool isRight, uint8_t rowsPerStep);
  void scrollOneStep();
  uint32_t scrollIntervalUs() const;
  int memoryRow(int com) const;

  // Memory, by the segment (column line of the panel) and the page. The low bit is the top row of the page
  uint8_t memory[PAGES][SSD1306_WIDTH] = {};

  bool received = false;

  // State of the I2C transfer: whether the next byte is a control byte, and what the last control byte means
  bool expectsControl = true;
  bool isContinuous = false;
  bool isData = false;

  // Command being received. Its parameters may come in the following transfers
  uint8_t command = 0;
  uint8_t parameters[MAX_PARAMETERS] = {};
  int parameterCount = 0;
  int expectedParameters = 0;

  // Address of the next data
  AddressingMode addressingMode = PAGE;
  uint8_t column = 0;
  uint8_t columnStart = 0;
  uint8_t columnEnd = SSD1306_WIDTH - 1;
  uint8_t page = 0;
  uint8_t pageStart = 0;
  uint8_t pageEnd = PAGES - 1;

  // How the memory is shown
  bool isOn = false;
  bool isInverted = false;
  bool isEntirelyOn = false;
  uint8_t contrast = 0x7F;
  bool isSegmentRemapped = false;
  bool isComReversed = false;
  uint8_t startLine = 0;
  uint8_t displayOffset = 0;
  uint8_t multiplexRows = SSD1306_HEIGHT;

  // Timing, which decides the speed of scrolling
  uint8_t clockDivider = 1;
  uint8_t prechargeClocks = 4;

  // Scrolling
  bool isScrolling = false;
  bool scrollsRight = true;
  uint8_t scrollPageStart = 0;
  uint8_t scrollPageEnd = 0;
  uint16_t scrollFrames = 5;
  uint8_t scrollRowsPerStep = 0;
  uint8_t scrollTopRows = 0;
  uint8_t scrollAreaRows = SSD1306_HEIGHT;
  uint8_t scrolledRows = 0;
  uint32_t scrollElapsedUs = 0;
};
