// Tests of the SSD1306 (src/ssd1306), run on the PC with "make test"

#include "../src/ssd1306/ssd1306.h"

#include <initializer_list>
#include <stdio.h>
#include <string.h>

static const uint8_t COMMANDS = 0x00;
static const uint8_t DATA = 0x40;

static int failures;

#define CHECK_EQUAL(expected, actual) checkEqual(__LINE__, #actual, expected, actual)

static void checkEqual(int line, const char *text, int expected, int actual) {
  if (expected != actual) {
    printf("  line %d: %s is %d, expected %d\n", line, text, actual, expected);
    failures++;
  }
}

// A display and the last screen drawn by it
struct Tester {
  Ssd1306 display;
  uint8_t screen[SSD1306_WIDTH * SSD1306_HEIGHT];

  // Send a transfer: the control byte, then the bytes
  void send(uint8_t control, std::initializer_list<int> bytes) {
    display.receive(control, true);
    for (int byte : bytes) {
      display.receive(byte, false);
    }
  }

  void sendRepeated(uint8_t control, uint8_t byte, int count) {
    display.receive(control, true);
    for (int i = 0; i < count; i++) {
      display.receive(byte, false);
    }
  }

  // Upright on the usual modules, with the maximum contrast and the horizontal addressing mode
  void turnOn() {
    send(COMMANDS, {0xA1, 0xC8, 0x81, 0xFF, 0x20, 0x00, 0xAF});
  }

  int pixel(int x, int y) {
    display.draw(screen, SSD1306_PANELS[0]);
    return screen[y * SSD1306_WIDTH + x];
  }

  int countLit() {
    display.draw(screen, SSD1306_PANELS[0]);
    int count = 0;
    for (uint8_t brightness : screen) {
      count += brightness > 0;
    }
    return count;
  }
};

static void testReset() {
  Tester t;
  CHECK_EQUAL(false, t.display.hasReceived());
  CHECK_EQUAL(0x40, t.display.status());
  t.send(COMMANDS, {0xA5});
  CHECK_EQUAL(true, t.display.hasReceived());
  CHECK_EQUAL(0, t.countLit());
  t.send(COMMANDS, {0xAF});
  CHECK_EQUAL(0x00, t.display.status());
  CHECK_EQUAL(0x7F, t.pixel(0, 0));
}

static void testResume() {
  Tester t;
  t.turnOn();
  t.send(DATA, {0x01});
  // The break comes before the parameter of the contrast. The next byte is a command again
  t.send(COMMANDS, {0x81});
  t.display.resume();
  t.send(COMMANDS, {0xA7});
  CHECK_EQUAL(0x00, t.display.status());
  CHECK_EQUAL(0, t.pixel(0, 0));
  CHECK_EQUAL(255, t.pixel(1, 0));
}

static void testOrientation() {
  Tester t;
  t.turnOn();
  t.send(DATA, {0x01, 0x80});
  CHECK_EQUAL(255, t.pixel(0, 0));
  CHECK_EQUAL(255, t.pixel(1, 7));
  CHECK_EQUAL(2, t.countLit());

  // Reversing the COMs flips the picture at once
  t.send(COMMANDS, {0xC0});
  CHECK_EQUAL(255, t.pixel(0, 63));

  // Remapping the segments only affects the data written later
  t.send(COMMANDS, {0xC8, 0xA0, 0x21, 0, 127, 0x22, 0, 7});
  CHECK_EQUAL(255, t.pixel(0, 0));
  t.send(DATA, {0x02});
  CHECK_EQUAL(255, t.pixel(127, 1));
  CHECK_EQUAL(255, t.pixel(0, 0));
}

static void testControlBytes() {
  Tester t;
  // Each byte with its own control byte, and the data following them
  t.display.receive(0x80, true);
  for (int byte : {0xA1, 0x80, 0xC8, 0x80, 0x81, 0x80, 0x64, 0x80, 0xAF, 0xC0, 0x01, 0x40, 0x03, 0x01}) {
    t.display.receive(byte, false);
  }
  CHECK_EQUAL(100, t.pixel(0, 0));
  CHECK_EQUAL(100, t.pixel(1, 0));
  CHECK_EQUAL(100, t.pixel(1, 1));
  CHECK_EQUAL(100, t.pixel(2, 0));
  CHECK_EQUAL(4, t.countLit());

  // Parameters of a command in the next transfer
  t.send(COMMANDS, {0x81});
  t.send(COMMANDS, {0x20});
  CHECK_EQUAL(0x20, t.pixel(0, 0));
}

static void testHorizontalMode() {
  Tester t;
  t.turnOn();
  t.send(COMMANDS, {0x21, 10, 12, 0x22, 2, 3});
  t.send(DATA, {1, 2, 4, 8, 16, 32, 128});
  CHECK_EQUAL(255, t.pixel(11, 17));
  CHECK_EQUAL(255, t.pixel(12, 18));
  CHECK_EQUAL(255, t.pixel(10, 27));
  CHECK_EQUAL(255, t.pixel(12, 29));
  // Back to the start, over the first byte
  CHECK_EQUAL(0, t.pixel(10, 16));
  CHECK_EQUAL(255, t.pixel(10, 23));
  CHECK_EQUAL(6, t.countLit());
}

static void testVerticalMode() {
  Tester t;
  t.turnOn();
  t.send(COMMANDS, {0x20, 0x01, 0x21, 5, 6, 0x22, 6, 7});
  t.send(DATA, {1, 1, 1, 1, 2});
  CHECK_EQUAL(0, t.pixel(5, 48));
  CHECK_EQUAL(255, t.pixel(5, 49));
  CHECK_EQUAL(255, t.pixel(5, 56));
  CHECK_EQUAL(255, t.pixel(6, 48));
  CHECK_EQUAL(255, t.pixel(6, 56));
}

static void testPageMode() {
  Tester t;
  t.turnOn();
  t.send(COMMANDS, {0x20, 0x02, 0xB3, 0x0E, 0x17});
  t.send(DATA, {1, 1, 1});
  CHECK_EQUAL(255, t.pixel(126, 24));
  CHECK_EQUAL(255, t.pixel(127, 24));
  CHECK_EQUAL(255, t.pixel(0, 24));
  CHECK_EQUAL(3, t.countLit());
}

static void testWholeScreenInOneTransfer() {
  Tester t;
  t.turnOn();
  t.sendRepeated(DATA, 0xFF, 1024);
  CHECK_EQUAL(SSD1306_WIDTH * SSD1306_HEIGHT, t.countLit());
}

static void testAppearance() {
  Tester t;
  t.turnOn();
  t.send(DATA, {0x01});
  t.send(COMMANDS, {0x81, 0xCF});
  CHECK_EQUAL(0xCF, t.pixel(0, 0));
  t.send(COMMANDS, {0x81, 0x00});
  CHECK_EQUAL(0, t.countLit());
  t.send(COMMANDS, {0x81, 0xFF, 0xA7});
  CHECK_EQUAL(0, t.pixel(0, 0));
  CHECK_EQUAL(SSD1306_WIDTH * SSD1306_HEIGHT - 1, t.countLit());
  t.send(COMMANDS, {0xA6, 0xA5});
  CHECK_EQUAL(SSD1306_WIDTH * SSD1306_HEIGHT, t.countLit());
  t.send(COMMANDS, {0xA4});
  CHECK_EQUAL(1, t.countLit());
  t.send(COMMANDS, {0xAE});
  CHECK_EQUAL(0, t.countLit());
}

// Row of the memory shown at the COM, found by writing each row alone (-1: none)
static int findMemoryRow(std::initializer_list<int> commands, int com) {
  for (int row = 0; row < SSD1306_HEIGHT; row++) {
    Tester t;
    t.turnOn();
    t.send(COMMANDS, commands);
    t.send(COMMANDS, {0x22, row / 8, 7});
    t.send(DATA, {1 << (row % 8)});
    if (t.pixel(0, SSD1306_HEIGHT - 1 - com) > 0) {
      return row;
    }
  }
  return -1;
}

static void testRowMapping() {
  // Columns of table 10-1 (COM0 to COM63 in the normal order)
  CHECK_EQUAL(8, findMemoryRow({0xC0, 0xD3, 8}, 0));
  CHECK_EQUAL(7, findMemoryRow({0xC0, 0xD3, 8}, 63));
  CHECK_EQUAL(8, findMemoryRow({0xC0, 0x48}, 0));
  CHECK_EQUAL(0, findMemoryRow({0xC0, 0x48}, 56));
  CHECK_EQUAL(-1, findMemoryRow({0xC0, 0xA8, 55}, 56));
  CHECK_EQUAL(-1, findMemoryRow({0xC0, 0xA8, 55, 0xD3, 8}, 48));
  CHECK_EQUAL(0, findMemoryRow({0xC0, 0xA8, 55, 0xD3, 8}, 56));
  CHECK_EQUAL(63, findMemoryRow({0xC0, 0xA8, 55, 0x48}, 55));

  // Columns of table 10-2 (in the reversed order)
  CHECK_EQUAL(63, findMemoryRow({0xC8}, 0));
  CHECK_EQUAL(7, findMemoryRow({0xC8, 0xD3, 8}, 0));
  CHECK_EQUAL(8, findMemoryRow({0xC8, 0xD3, 8}, 63));
  CHECK_EQUAL(7, findMemoryRow({0xC8, 0x48}, 0));
  CHECK_EQUAL(47, findMemoryRow({0xC8, 0xA8, 47}, 0));
  CHECK_EQUAL(-1, findMemoryRow({0xC8, 0xA8, 47}, 48));
  CHECK_EQUAL(-1, findMemoryRow({0xC8, 0xA8, 47, 0xD3, 8}, 7));
  CHECK_EQUAL(47, findMemoryRow({0xC8, 0xA8, 47, 0xD3, 8}, 8));
  CHECK_EQUAL(0, findMemoryRow({0xC8, 0xA8, 47, 0xD3, 8}, 55));
  CHECK_EQUAL(63, findMemoryRow({0xC8, 0xA8, 47, 0xD3, 8, 0x50}, 8));
}

static void testScroll() {
  // A step of 2 frames: 2 x (2 + 2 + 50) clocks x 64 rows / 370 kHz
  const int STEP_US = 18682;

  Tester t;
  t.turnOn();
  t.send(DATA, {0x01});
  t.send(COMMANDS, {0x22, 1, 7, 0x21, 0, 127});
  t.send(DATA, {0x01});
  // Only page 0, to the right
  t.send(COMMANDS, {0x26, 0x00, 0, 7, 0, 0x00, 0xFF, 0x2F});
  t.display.advance(STEP_US - 10);
  CHECK_EQUAL(255, t.pixel(0, 0));
  t.display.advance(20);
  CHECK_EQUAL(255, t.pixel(1, 0));
  CHECK_EQUAL(255, t.pixel(0, 8));
  t.send(COMMANDS, {0x2E, 0x27, 0x00, 0, 7, 0, 0x00, 0xFF, 0x2F});
  t.display.advance(STEP_US * 2 + 10);
  CHECK_EQUAL(255, t.pixel(127, 0));
  t.send(COMMANDS, {0x2E});
  t.display.advance(STEP_US * 10);
  CHECK_EQUAL(255, t.pixel(127, 0));
  CHECK_EQUAL(2, t.countLit());
}

static void testVerticalScroll() {
  const int STEP_US = 18682;

  Tester t;
  t.turnOn();
  t.send(COMMANDS, {0x20, 0x01});
  t.send(DATA, {0x01, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x80});
  // The top 8 rows are fixed, and the next 48 rows move up by 1 row for each step
  t.send(COMMANDS, {0xA3, 8, 48, 0x29, 0x00, 0, 7, 7, 0x01, 0x2F});
  t.display.advance(STEP_US + 10);
  CHECK_EQUAL(255, t.pixel(1, 0));
  CHECK_EQUAL(255, t.pixel(1, 15));
  CHECK_EQUAL(255, t.pixel(1, 63));
  CHECK_EQUAL(3, t.countLit());
  // The command after the 5 parameters of 29h has been run, and the row goes around in the area
  t.display.advance(STEP_US * 8);
  CHECK_EQUAL(255, t.pixel(9, 55));
}

// The corners of each panel, with the settings that drivers send for it
static void testPanels() {
  for (Ssd1306Panel const &panel : SSD1306_PANELS) {
    Tester t;
    t.turnOn();
    t.send(COMMANDS, {0xA8, panel.height - 1, 0x21, panel.firstColumn, panel.firstColumn + panel.width - 1, 0x22, 0,
                      panel.height / 8 - 1});
    for (int i = 0; i < panel.width * panel.height / 8; i++) {
      bool isTop = i < panel.width;
      bool isBottom = i >= panel.width * (panel.height / 8 - 1);
      bool isEdge = i % panel.width == 0 || i % panel.width == panel.width - 1;
      t.send(DATA, {isEdge ? 0xFF : (isTop ? 0x01 : 0) | (isBottom ? 0x80 : 0)});
    }
    t.display.draw(t.screen, panel);
    for (int i = 0; i < panel.width * panel.height; i++) {
      int x = i % panel.width;
      int y = i / panel.width;
      bool isBorder = x == 0 || x == panel.width - 1 || y == 0 || y == panel.height - 1;
      CHECK_EQUAL(isBorder ? 255 : 0, t.screen[i]);
    }
  }
}

int main() {
  const struct {
    const char *name;
    void (*run)();
  } tests[] = {
      {"reset", testReset},
      {"resume", testResume},
      {"orientation", testOrientation},
      {"control bytes", testControlBytes},
      {"horizontal addressing mode", testHorizontalMode},
      {"vertical addressing mode", testVerticalMode},
      {"page addressing mode", testPageMode},
      {"whole screen in one transfer", testWholeScreenInOneTransfer},
      {"appearance", testAppearance},
      {"row mapping", testRowMapping},
      {"horizontal scroll", testScroll},
      {"vertical scroll", testVerticalScroll},
      {"panels", testPanels},
  };
  for (const auto &test : tests) {
    int failuresBefore = failures;
    test.run();
    printf("%s: %s\n", failures == failuresBefore ? "ok" : "FAILED", test.name);
  }
  return failures > 0;
}
