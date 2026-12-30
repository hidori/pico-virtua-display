// Sends test screens to an SSD1306 (128x64, I2C address 0x3C), to compare the virtual display with a real one.
//
// Write this to another board than the virtual display, and connect both boards (see README.md). A real SSD1306 can
// be connected to the same pins at the same time. Each screen is shown for some seconds, and its name is sent to the
// serial port.

#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Wire.h>
#include <hardware/i2c.h>

static const int WIDTH = 128;
static const int HEIGHT = 64;
static const uint8_t I2C_ADDRESS = 0x3C;
static const uint32_t I2C_SPEED_HZ = 400000;
static const int NO_RESET_PIN = -1;

static const uint32_t SCREEN_MS = 3000;
static const uint32_t STEP_MS = 1000;

static const uint8_t DEFAULT_CONTRAST = 0xCF;

// Keep the speed after each transfer, instead of slowing down to 100 kHz
static Adafruit_SSD1306 display(WIDTH, HEIGHT, &Wire, NO_RESET_PIN, I2C_SPEED_HZ, I2C_SPEED_HZ);

static void sendCommands(std::initializer_list<uint8_t> commands) {
  for (uint8_t command : commands) {
    display.ssd1306_command(command);
  }
}

// Start a new picture with its name at the top left
static void startScreen(const char *name) {
  Serial.println(name);
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(4, 4);
  display.print(name);
}

// A picture that shows the edges, the orientation and the position
static void drawPicture(const char *name) {
  startScreen(name);
  display.drawRect(0, 0, WIDTH, HEIGHT, SSD1306_WHITE);
  display.fillRect(4, 40, 20, 20, SSD1306_WHITE);
  display.drawCircle(64, 40, 18, SSD1306_WHITE);
  for (int y = 24; y < 60; y++) {
    for (int x = 92 + y % 2; x < 124; x += 2) {
      display.drawPixel(x, y, SSD1306_WHITE);
    }
  }
}

static void showText() {
  startScreen("1 TEXT");
  display.setTextSize(2);
  display.setCursor(4, 18);
  display.print("SSD1306");
  display.setTextSize(1);
  display.setCursor(4, 40);
  display.print("ABCDEFGHIJKLMNOPQRS");
  display.setCursor(4, 52);
  display.print("0123456789 !?#$%&()");
  display.display();
  delay(SCREEN_MS);
}

static void showPicture() {
  drawPicture("2 PICTURE");
  display.display();
  delay(SCREEN_MS);
}

static void showInversion() {
  drawPicture("3 INVERT");
  display.display();
  for (bool isInverted : {true, false, true, false}) {
    display.invertDisplay(isInverted);
    delay(STEP_MS);
  }
}

static void showFlips() {
  // The remapping of the columns needs the data to be sent again, while that of the rows works at once
  drawPicture("4 FLIP X");
  sendCommands({0xA0});
  display.display();
  delay(SCREEN_MS);

  sendCommands({0xA1});
  drawPicture("5 FLIP Y");
  display.display();
  sendCommands({0xC0});
  delay(SCREEN_MS);
  sendCommands({0xC8});
}

static void showContrasts() {
  for (int contrast : {255, 207, 127, 63, 31, 0}) {
    drawPicture("6 CONTRAST");
    display.setCursor(80, 4);
    display.print(contrast);
    display.display();
    sendCommands({0x81, (uint8_t)contrast});
    delay(STEP_MS * 3 / 2);
  }
  sendCommands({0x81, DEFAULT_CONTRAST});
}

static void showEntirelyOnAndOff() {
  drawPicture("7 ALL ON, OFF");
  display.display();
  delay(STEP_MS);
  sendCommands({0xA5});
  delay(STEP_MS);
  sendCommands({0xA4});
  delay(STEP_MS);
  sendCommands({0xAE});
  delay(STEP_MS);
  sendCommands({0xAF});
  delay(STEP_MS);
}

static void showStartLine() {
  drawPicture("8 START LINE");
  display.display();
  for (int line = 0; line <= HEIGHT; line++) {
    sendCommands({(uint8_t)(0x40 | line % HEIGHT)});
    delay(30);
  }
  delay(STEP_MS);
}

static void showOffsetAndRows() {
  drawPicture("9 OFFSET 16");
  display.display();
  sendCommands({0xD3, 16});
  delay(SCREEN_MS);
  sendCommands({0xD3, 0});

  drawPicture("10 ROWS 48");
  display.display();
  sendCommands({0xA8, 47});
  delay(SCREEN_MS);
  sendCommands({0xA8, HEIGHT - 1});
}

static void showScrolls() {
  drawPicture("11 SCROLL RIGHT");
  display.display();
  display.startscrollright(0, 7);
  delay(SCREEN_MS);
  display.stopscroll();

  drawPicture("12 SCROLL LEFT");
  display.display();
  display.startscrollleft(0, 7);
  delay(SCREEN_MS);
  display.stopscroll();

  // Only the pages 4 to 7
  drawPicture("13 SCROLL BOTTOM");
  display.display();
  display.startscrollright(4, 7);
  delay(SCREEN_MS);
  display.stopscroll();

  drawPicture("14 DIAG RIGHT");
  display.display();
  display.startscrolldiagright(0, 7);
  delay(SCREEN_MS);
  display.stopscroll();

  drawPicture("15 DIAG LEFT");
  display.display();
  display.startscrolldiagleft(0, 7);
  delay(SCREEN_MS);
  display.stopscroll();
}

// Send the picture page by page
static void showPageMode() {
  drawPicture("16 PAGE MODE");
  sendCommands({0x20, 0x02});
  for (int page = 0; page < HEIGHT / 8; page++) {
    sendCommands({(uint8_t)(0xB0 | page), 0x00, 0x10});
    for (int x = 0; x < WIDTH; x += 16) {
      Wire.beginTransmission(I2C_ADDRESS);
      Wire.write(0x40);
      Wire.write(display.getBuffer() + page * WIDTH + x, 16);
      Wire.endTransmission();
    }
  }
  delay(SCREEN_MS);
  sendCommands({0x20, 0x00});
}

// Send the picture column by column
static void showVerticalMode() {
  drawPicture("17 VERTICAL MODE");
  sendCommands({0x20, 0x01, 0x21, 0, WIDTH - 1, 0x22, 0, HEIGHT / 8 - 1});
  for (int x = 0; x < WIDTH; x++) {
    Wire.beginTransmission(I2C_ADDRESS);
    Wire.write(0x40);
    for (int page = 0; page < HEIGHT / 8; page++) {
      Wire.write(display.getBuffer()[page * WIDTH + x]);
    }
    Wire.endTransmission();
  }
  delay(SCREEN_MS);
  sendCommands({0x20, 0x00});
}

// Send the whole screen in one transfer of 1025 bytes, which is more than Wire can send
static void showWholeScreenInOneTransfer() {
  static uint8_t transfer[1 + WIDTH * HEIGHT / 8];
  drawPicture("18 ONE TRANSFER");
  sendCommands({0x21, 0, WIDTH - 1, 0x22, 0, HEIGHT / 8 - 1});
  transfer[0] = 0x40;
  memcpy(transfer + 1, display.getBuffer(), sizeof(transfer) - 1);
  i2c_write_blocking(i2c0, I2C_ADDRESS, transfer, sizeof(transfer), false);
  delay(SCREEN_MS);
}

// Send the screens as fast as possible
static void showAnimation() {
  uint32_t startMs = millis();
  int frames = 0;
  while (millis() - startMs < 2 * SCREEN_MS) {
    startScreen("19 ANIMATION");
    display.setCursor(96, 4);
    display.print(frames);
    display.fillCircle(8 + frames * 2 % (WIDTH - 16), 40, 8, SSD1306_WHITE);
    display.display();
    frames++;
  }
}

void setup() {
  Serial.begin(115200);
  if (!display.begin(SSD1306_SWITCHCAPVCC, I2C_ADDRESS)) {
    Serial.println("Not enough memory");
    while (true) {
      delay(STEP_MS);
    }
  }
}

void loop() {
  showText();
  showPicture();
  showInversion();
  showFlips();
  showContrasts();
  showEntirelyOnAndOff();
  showStartLine();
  showOffsetAndRows();
  showScrolls();
  showPageMode();
  showVerticalMode();
  showWholeScreenInOneTransfer();
  showAnimation();
}
