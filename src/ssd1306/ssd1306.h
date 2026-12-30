// SSD1306, the controller of an OLED display: interprets what is sent over I2C, and draws the screen

#pragma once

#include <stdint.h>

// Size of the memory of the controller, and of the panel
const int SSD1306_WIDTH = 128;
const int SSD1306_HEIGHT = 64;

class Ssd1306 {
public:
  // Receive a byte sent over I2C. isFirst: whether it is the first byte after the address
  void receive(uint8_t byte, bool isFirst);

  // Whether anything has been received
  bool hasReceived() const {
    return received;
  }

  // Status register, sent when the host reads from the display
  uint8_t status() const;

  // Let the time pass, to scroll
  void advance(uint32_t elapsedUs);

  // Draw what the panel shows (SSD1306_WIDTH x SSD1306_HEIGHT, brightness of each pixel, 0: off, 255: maximum)
  void draw(uint8_t *screen) const;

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
