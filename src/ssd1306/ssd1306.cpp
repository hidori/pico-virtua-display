// SSD1306 (see ssd1306.h). The numbers of the tables and the sections are those of the datasheet, Rev 1.1

#include "ssd1306.h"

#include <string.h>

// Bits of the control byte (section 8.1.5.2)
static const uint8_t CONTROL_SINGLE = 0x80;  // Co: another control byte follows the next byte
static const uint8_t CONTROL_DATA = 0x40;    // D/C#: data for the memory, not a command

static const uint8_t STATUS_DISPLAY_OFF = 0x40;

// Commands (table 9-1)
static const uint8_t SET_ADDRESSING_MODE = 0x20;
static const uint8_t SET_COLUMN_RANGE = 0x21;
static const uint8_t SET_PAGE_RANGE = 0x22;
static const uint8_t SET_FADE = 0x23;
static const uint8_t SCROLL_RIGHT = 0x26;
static const uint8_t SCROLL_LEFT = 0x27;
static const uint8_t SCROLL_VERTICAL_RIGHT = 0x29;
static const uint8_t SCROLL_VERTICAL_LEFT = 0x2A;
static const uint8_t STOP_SCROLL = 0x2E;
static const uint8_t START_SCROLL = 0x2F;
static const uint8_t SET_START_LINE = 0x40;
static const uint8_t SET_CONTRAST = 0x81;
static const uint8_t SET_CHARGE_PUMP = 0x8D;
static const uint8_t SEGMENT_NORMAL = 0xA0;
static const uint8_t SEGMENT_REMAPPED = 0xA1;
static const uint8_t SET_VERTICAL_SCROLL_AREA = 0xA3;
static const uint8_t SHOW_MEMORY = 0xA4;
static const uint8_t SHOW_ALL_ON = 0xA5;
static const uint8_t SHOW_NORMAL = 0xA6;
static const uint8_t SHOW_INVERTED = 0xA7;
static const uint8_t SET_MULTIPLEX = 0xA8;
static const uint8_t DISPLAY_OFF = 0xAE;
static const uint8_t DISPLAY_ON = 0xAF;
static const uint8_t SET_PAGE = 0xB0;
static const uint8_t COM_NORMAL = 0xC0;
static const uint8_t COM_REVERSED = 0xC8;
static const uint8_t SET_DISPLAY_OFFSET = 0xD3;
static const uint8_t SET_CLOCK = 0xD5;
static const uint8_t SET_ZOOM = 0xD6;
static const uint8_t SET_PRECHARGE = 0xD9;
static const uint8_t SET_COM_PINS = 0xDA;
static const uint8_t SET_VCOMH = 0xDB;

// Fewest rows of the multiplex ratio
static const uint8_t MIN_MULTIPLEX_ROWS = 16;

// Frames between the steps of scrolling, by the parameter C
static const uint16_t SCROLL_FRAMES[] = {5, 64, 128, 256, 3, 4, 25, 2};

// Typical frequency of the oscillator, and the clocks to show a row in addition to the pre-charge (section 8.3).
// The frequency set by the command D5h is not reproduced
static const uint32_t OSCILLATOR_KHZ = 370;
static const uint32_t ROW_CLOCKS = 50;

static int countParameters(uint8_t command) {
  switch (command) {
    case SCROLL_RIGHT:
    case SCROLL_LEFT:
      return 6;
    case SCROLL_VERTICAL_RIGHT:
    case SCROLL_VERTICAL_LEFT:
      return 5;
    case SET_COLUMN_RANGE:
    case SET_PAGE_RANGE:
    case SET_VERTICAL_SCROLL_AREA:
      return 2;
    case SET_ADDRESSING_MODE:
    case SET_FADE:
    case SET_CONTRAST:
    case SET_CHARGE_PUMP:
    case SET_MULTIPLEX:
    case SET_DISPLAY_OFFSET:
    case SET_CLOCK:
    case SET_ZOOM:
    case SET_PRECHARGE:
    case SET_COM_PINS:
    case SET_VCOMH:
      return 1;
    default:
      return 0;
  }
}

uint8_t Ssd1306::status() const {
  return isOn ? 0 : STATUS_DISPLAY_OFF;
}

void Ssd1306::resume() {
  // Forget the transfer and the command that were being received
  expectsControl = true;
  parameterCount = 0;
  expectedParameters = 0;
}

void Ssd1306::receive(uint8_t byte, bool isFirst) {
  received = true;
  if (isFirst) {
    expectsControl = true;
  }
  if (expectsControl) {
    isContinuous = !(byte & CONTROL_SINGLE);
    isData = byte & CONTROL_DATA;
    expectsControl = false;
    return;
  }
  if (isData) {
    writeData(byte);
  } else {
    receiveCommand(byte);
  }
  expectsControl = !isContinuous;
}

void Ssd1306::receiveCommand(uint8_t byte) {
  if (parameterCount < expectedParameters) {
    parameters[parameterCount++] = byte;
  } else {
    command = byte;
    parameterCount = 0;
    expectedParameters = countParameters(command);
  }
  if (parameterCount == expectedParameters) {
    runCommand();
    parameterCount = 0;
    expectedParameters = 0;
  }
}

void Ssd1306::runCommand() {
  // Commands that have a value in their low bits
  if (command < 0x20) {
    if (addressingMode == PAGE) {
      column = command < 0x10 ? (column & 0x70) | command : (command & 0x07) << 4 | (column & 0x0F);
    }
    return;
  }
  if (command >= SET_START_LINE && command < SET_START_LINE + SSD1306_HEIGHT) {
    startLine = command - SET_START_LINE;
    return;
  }
  if (command >= SET_PAGE && command < SET_PAGE + PAGES) {
    if (addressingMode == PAGE) {
      page = command - SET_PAGE;
    }
    return;
  }

  switch (command) {
    case SET_ADDRESSING_MODE:
      if ((parameters[0] & 0x03) <= PAGE) {
        addressingMode = static_cast<AddressingMode>(parameters[0] & 0x03);
      }
      break;
    case SET_COLUMN_RANGE:
      columnStart = parameters[0] & 0x7F;
      columnEnd = parameters[1] & 0x7F;
      column = columnStart;
      break;
    case SET_PAGE_RANGE:
      pageStart = parameters[0] & 0x07;
      pageEnd = parameters[1] & 0x07;
      page = pageStart;
      break;
    case SCROLL_RIGHT:
      setUpScroll(true, 0);
      break;
    case SCROLL_LEFT:
      setUpScroll(false, 0);
      break;
    case SCROLL_VERTICAL_RIGHT:
      setUpScroll(true, parameters[4] & 0x3F);
      break;
    case SCROLL_VERTICAL_LEFT:
      setUpScroll(false, parameters[4] & 0x3F);
      break;
    case STOP_SCROLL:
      isScrolling = false;
      scrolledRows = 0;
      break;
    case START_SCROLL:
      isScrolling = true;
      scrollElapsedUs = 0;
      break;
    case SET_CONTRAST:
      contrast = parameters[0];
      break;
    case SEGMENT_NORMAL:
    case SEGMENT_REMAPPED:
      isSegmentRemapped = command == SEGMENT_REMAPPED;
      break;
    case SET_VERTICAL_SCROLL_AREA:
      scrollTopRows = parameters[0] & 0x3F;
      scrollAreaRows = parameters[1] & 0x7F;
      scrolledRows = 0;
      break;
    case SHOW_MEMORY:
    case SHOW_ALL_ON:
      isEntirelyOn = command == SHOW_ALL_ON;
      break;
    case SHOW_NORMAL:
    case SHOW_INVERTED:
      isInverted = command == SHOW_INVERTED;
      break;
    case SET_MULTIPLEX: {
      uint8_t rows = (parameters[0] & 0x3F) + 1;
      if (rows >= MIN_MULTIPLEX_ROWS) {
        multiplexRows = rows;
      }
      break;
    }
    case DISPLAY_OFF:
    case DISPLAY_ON:
      isOn = command == DISPLAY_ON;
      break;
    case COM_NORMAL:
    case COM_REVERSED:
      isComReversed = command == COM_REVERSED;
      break;
    case SET_DISPLAY_OFFSET:
      displayOffset = parameters[0] & 0x3F;
      break;
    case SET_CLOCK:
      clockDivider = (parameters[0] & 0x0F) + 1;
      break;
    case SET_PRECHARGE:
      prechargeClocks = (parameters[0] & 0x0F) + (parameters[0] >> 4);
      break;
    default:
      // The others do not change the picture that is reproduced here
      break;
  }
}

void Ssd1306::writeData(uint8_t data) {
  // The remapping changes where the data is written, not how the data already written is shown (section 10.1.8)
  memory[page][isSegmentRemapped ? SSD1306_WIDTH - 1 - column : column] = data;

  switch (addressingMode) {
    case HORIZONTAL:
      if (column == columnEnd) {
        column = columnStart;
        page = page == pageEnd ? pageStart : (page + 1) % PAGES;
      } else {
        column = (column + 1) % SSD1306_WIDTH;
      }
      break;
    case VERTICAL:
      if (page == pageEnd) {
        page = pageStart;
        column = column == columnEnd ? columnStart : (column + 1) % SSD1306_WIDTH;
      } else {
        page = (page + 1) % PAGES;
      }
      break;
    case PAGE:
      column = (column + 1) % SSD1306_WIDTH;
      break;
  }
}

void Ssd1306::setUpScroll(bool isRight, uint8_t rowsPerStep) {
  scrollsRight = isRight;
  scrollPageStart = parameters[1] & 0x07;
  scrollFrames = SCROLL_FRAMES[parameters[2] & 0x07];
  scrollPageEnd = parameters[3] & 0x07;
  scrollRowsPerStep = rowsPerStep;
}

uint32_t Ssd1306::scrollIntervalUs() const {
  uint64_t clocksPerFrame = clockDivider * (prechargeClocks + ROW_CLOCKS) * multiplexRows;
  return scrollFrames * clocksPerFrame * 1000 / OSCILLATOR_KHZ;
}

void Ssd1306::advance(uint32_t elapsedUs) {
  if (!isScrolling) {
    return;
  }
  scrollElapsedUs += elapsedUs;
  uint32_t intervalUs = scrollIntervalUs();
  while (scrollElapsedUs >= intervalUs) {
    scrollElapsedUs -= intervalUs;
    scrollOneStep();
  }
}

void Ssd1306::scrollOneStep() {
  // The direction is that of the column addresses
  bool toHigherSegment = scrollsRight != isSegmentRemapped;
  for (int i = scrollPageStart; i <= scrollPageEnd; i++) {
    uint8_t *segments = memory[i];
    if (toHigherSegment) {
      uint8_t last = segments[SSD1306_WIDTH - 1];
      memmove(segments + 1, segments, SSD1306_WIDTH - 1);
      segments[0] = last;
    } else {
      uint8_t first = segments[0];
      memmove(segments, segments + 1, SSD1306_WIDTH - 1);
      segments[SSD1306_WIDTH - 1] = first;
    }
  }
  if (scrollAreaRows > 0) {
    scrolledRows = (scrolledRows + scrollRowsPerStep) % scrollAreaRows;
  }
}

// Row of the memory shown at the COM (row line of the panel), or -1 if the COM is not driven (tables 10-1 and 10-2)
int Ssd1306::memoryRow(int com) const {
  int row = (isComReversed ? multiplexRows - 1 - com + SSD1306_HEIGHT : com) + displayOffset;
  row %= SSD1306_HEIGHT;
  if (row >= multiplexRows) {
    return -1;
  }
  int areaRow = row - scrollTopRows;
  if (areaRow >= 0 && areaRow < scrollAreaRows) {
    row = scrollTopRows + (areaRow + scrolledRows) % scrollAreaRows;
  }
  return (row + startLine) % SSD1306_HEIGHT;
}

void Ssd1306::draw(uint8_t *screen, Ssd1306Panel const &panel) const {
  // The panel is mounted so that the picture is upright with the segments remapped and the COMs reversed
  for (int y = 0; y < panel.height; y++) {
    int row = isOn ? memoryRow(panel.height - 1 - y) : -1;
    for (int x = 0; x < panel.width; x++) {
      bool isLit = false;
      if (row >= 0) {
        bool bit = memory[row / 8][SSD1306_WIDTH - 1 - panel.firstColumn - x] >> (row % 8) & 1;
        isLit = isEntirelyOn || bit != isInverted;
      }
      *screen++ = isLit ? contrast : 0;
    }
  }
}
