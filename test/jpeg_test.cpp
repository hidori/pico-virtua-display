// Tests of the JPEG encoder (src/jpeg), run on the PC with "make test"

#include "../src/jpeg/jpeg.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <vector>

static const uint8_t ZIGZAG[64] = {0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
                                   41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
                                   30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

static int failures;

static void check(bool isOk, const char *text, JpegLayout const &layout, int brightness, int value) {
  if (!isOk) {
    printf("  %s: screen %dx%d, scale %d, frame %dx%d, brightness %d, value %d\n", text, layout.screenWidth,
           layout.screenHeight, layout.scale, layout.frameWidth, layout.frameHeight, brightness, value);
    failures++;
  }
}

// Minimal decoder of baseline JPEG, for the luma of 4:2:0 frames. isValid becomes false when the data is broken
class Decoder {
public:
  bool isValid = true;
  int width = 0;
  int height = 0;
  std::vector<uint8_t> luma;

  Decoder(uint8_t const *data, size_t size) : next(data), end(data + size) {
    isValid = size > 4 && next[0] == 0xFF && next[1] == 0xD8 && end[-2] == 0xFF && end[-1] == 0xD9;
    next += 2;
    while (isValid) {
      uint8_t marker = next[1];
      int length = next[2] << 8 | next[3];
      uint8_t const *body = next + 4;
      isValid = next[0] == 0xFF && next + 2 + length < end;
      next += 2 + length;
      if (marker == 0xDB) {
        for (int i = 0; i < 64; i++) {
          steps[ZIGZAG[i]] = body[1 + i];
        }
      } else if (marker == 0xC0) {
        height = body[1] << 8 | body[2];
        width = body[3] << 8 | body[4];
      } else if (marker == 0xC4) {
        readTable(body);
      } else if (marker == 0xDA) {
        readScan();
        return;
      }
    }
  }

private:
  struct Table {
    int firstCode[17];
    int count[17];
    uint8_t const *symbols[17];
  };

  uint8_t const *next;
  uint8_t const *end;
  int bitsLeft = 0;
  int steps[64] = {};
  Table tables[2][2] = {};
  int unitsX = 0;

  void readTable(uint8_t const *body) {
    Table &table = tables[body[0] >> 4][body[0] & 1];
    uint8_t const *symbol = body + 17;
    int code = 0;
    for (int length = 1; length <= 16; length++) {
      table.firstCode[length] = code;
      table.count[length] = body[length];
      table.symbols[length] = symbol;
      symbol += body[length];
      code += body[length];
      isValid = isValid && code < 1 << length;  // the code of all ones must not be used
      code <<= 1;
    }
  }

  int readBit() {
    if (bitsLeft == 0) {
      bitsLeft = 8;
    }
    int bit = *next >> --bitsLeft & 1;
    if (bitsLeft == 0) {
      isValid = isValid && (*next != 0xFF || next[1] == 0);
      next += *next == 0xFF ? 2 : 1;
      isValid = isValid && next < end;
    }
    return bit;
  }

  int readSymbol(Table const &table) {
    int code = 0;
    for (int length = 1; length <= 16 && isValid; length++) {
      code = code << 1 | readBit();
      if (code - table.firstCode[length] < table.count[length]) {
        return table.symbols[length][code - table.firstCode[length]];
      }
    }
    isValid = false;
    return 0;
  }

  int readValue(int size) {
    int value = 0;
    for (int i = 0; i < size && isValid; i++) {
      value = value << 1 | readBit();
    }
    return size > 0 && value < 1 << (size - 1) ? value - (1 << size) + 1 : value;
  }

  void readBlock(int component, int &previousDc, float *frequencies) {
    previousDc += readValue(readSymbol(tables[0][component]));
    frequencies[0] = previousDc * steps[0];
    for (int i = 1; i < 64 && isValid; i++) {
      int symbol = readSymbol(tables[1][component]);
      if (symbol == 0) {
        break;
      }
      i += symbol >> 4;
      int value = readValue(symbol & 15);
      isValid = isValid && i < 64;
      if (isValid) {
        frequencies[ZIGZAG[i]] = value * steps[ZIGZAG[i]];
      }
    }
  }

  void drawBlock(int left, int top, float const *frequencies) {
    bool isFlat = true;
    for (int i = 1; i < 64; i++) {
      isFlat = isFlat && frequencies[i] == 0;
    }
    if (isFlat) {
      int value = lroundf(128 + frequencies[0] / 8);
      for (int y = 0; y < 8; y++) {
        memset(&luma[(top + y) * unitsX * 16 + left], value < 0 ? 0 : value > 255 ? 255 : value, 8);
      }
      return;
    }
    static float cosines[8][8];
    if (cosines[0][0] == 0) {
      for (int i = 0; i < 64; i++) {
        cosines[i / 8][i % 8] = (i % 8 == 0 ? sqrt(0.125) : 0.5) * cos((2 * (i / 8) + 1) * (i % 8) * M_PI / 16);
      }
    }
    float columns[8][8] = {};
    for (int v = 0; v < 8; v++) {
      for (int x = 0; x < 8; x++) {
        for (int u = 0; u < 8; u++) {
          columns[v][x] += frequencies[v * 8 + u] * cosines[x][u];
        }
      }
    }
    for (int y = 0; y < 8; y++) {
      for (int x = 0; x < 8; x++) {
        float sum = 128;
        for (int v = 0; v < 8; v++) {
          sum += columns[v][x] * cosines[y][v];
        }
        luma[(top + y) * unitsX * 16 + left + x] = sum < 0 ? 0 : sum > 255 ? 255 : lroundf(sum);
      }
    }
  }

  void readScan() {
    unitsX = (width + 15) / 16;
    int unitsY = (height + 15) / 16;
    luma.resize(unitsX * 16 * unitsY * 16);
    int previousDc[3] = {};
    for (int unit = 0; unit < unitsX * unitsY && isValid; unit++) {
      for (int block = 0; block < 6; block++) {
        float frequencies[64] = {};
        readBlock(block < 4 ? 0 : 1, previousDc[block < 4 ? 0 : block - 3], frequencies);
        if (block < 4) {
          drawBlock(unit % unitsX * 16 + block % 2 * 8, unit / unitsX * 16 + block / 2 * 8, frequencies);
        }
      }
      isValid = isValid && previousDc[1] == 0 && previousDc[2] == 0;
    }
    isValid = isValid && next + (bitsLeft > 0 ? 1 : 0) == end - 2;
  }

public:
  int at(int x, int y) const {
    return luma[y * unitsX * 16 + x];
  }
};

static uint8_t frame[JPEG_MAX_SIZE];

// Encode the screen, decode it, and check the error of the samples
static void checkFrame(JpegLayout const &layout, uint8_t const *screen, int brightness, int allowedError) {
  size_t size = encodeJpeg(screen, layout, frame, sizeof(frame));
  check(size > 0, "does not fit", layout, brightness, size);
  if (size == 0) {
    return;
  }
  Decoder decoder(frame, size);
  bool isValid = decoder.isValid && decoder.width == layout.frameWidth && decoder.height == layout.frameHeight;
  check(isValid, "is broken", layout, brightness, size);
  if (!isValid) {
    return;
  }
  int left = (layout.frameWidth / 8 - layout.screenWidth * layout.scale / 8) / 2 * 8;
  int top = (layout.frameHeight / 8 - layout.screenHeight * layout.scale / 8) / 2 * 8;
  int worst = 0;
  for (int y = 0; y < layout.frameHeight; y++) {
    for (int x = 0; x < layout.frameWidth; x++) {
      int pixelX = x < left ? -1 : (x - left) / layout.scale;
      int pixelY = y < top ? -1 : (y - top) / layout.scale;
      bool isInside = pixelX >= 0 && pixelX < layout.screenWidth && pixelY >= 0 && pixelY < layout.screenHeight;
      int error = abs(decoder.at(x, y) - (isInside ? screen[pixelY * layout.screenWidth + pixelX] : 0));
      worst = error > worst ? error : worst;
    }
  }
  check(worst <= allowedError, "has an error", layout, brightness, worst);
}

static const int PIXELS = 128 * 64;

static void fillWithNoise(uint8_t *screen, int brightness) {
  for (int i = 0; i < PIXELS; i++) {
    screen[i] = rand() >> 7 & 1 ? brightness : 0;
  }
}

// Fill with two blocks (one bit for each pixel) that take turns from left to right
static void fillWithBlocks(uint8_t *screen, int pixelsPerBlock, uint32_t even, uint32_t odd, int brightness) {
  for (int i = 0; i < PIXELS; i++) {
    int x = i % 128;
    int y = i / 128;
    int bit = y % pixelsPerBlock * pixelsPerBlock + x % pixelsPerBlock;
    screen[i] = (x / pixelsPerBlock % 2 ? odd : even) >> bit & 1 ? brightness : 0;
  }
}

static int allowedErrorOf(int scale) {
  return scale == 2 ? 6 : scale == 4 ? 3 : 1;
}

static const JpegLayout LAYOUTS[] = {
  {128, 64, 256, 128, 2},   {128, 64, 512, 256, 4},   {128, 64, 1024, 512, 8},  {128, 64, 640, 480, 4},
  {128, 64, 800, 600, 4},   {128, 64, 1024, 768, 8},  {128, 64, 1280, 720, 8},  {128, 64, 1920, 1080, 8},
  {128, 32, 256, 64, 2},    {128, 32, 640, 480, 4},   {96, 16, 192, 32, 2},     {96, 16, 1920, 1080, 16},
  {72, 40, 144, 80, 2},     {72, 40, 1920, 1080, 24}, {72, 40, 640, 480, 8},    {64, 48, 1024, 768, 16},
  {64, 48, 128, 96, 2},     {64, 32, 128, 64, 2},     {64, 32, 1920, 1080, 24}, {64, 32, 256, 128, 4},
};

static void testPictures() {
  static uint8_t screen[PIXELS];
  for (JpegLayout const &layout : LAYOUTS) {
    for (int brightness : {255, 207, 127, 50, 1}) {
      fillWithNoise(screen, brightness);
      checkFrame(layout, screen, brightness, allowedErrorOf(layout.scale));
    }
    memset(screen, 0, sizeof(screen));
    checkFrame(layout, screen, 0, 0);
    memset(screen, 255, sizeof(screen));
    checkFrame(layout, screen, 255, 1);
  }
}

// The screens that take the most bits
static void testLargestFrames() {
  static uint8_t screen[PIXELS];
  for (int brightness = 3; brightness <= 255; brightness += 4) {
    for (JpegLayout const &layout : LAYOUTS) {
      static const uint32_t WORST[][2] = {{0xE635, 0xC562}, {0xCB45, 0xDD2D}, {0xE, 0x8}, {0x1, 0xE}, {1, 0}};
      for (auto const &blocks : WORST) {
        fillWithBlocks(screen, layout.scale < 8 ? 8 / layout.scale : 1, blocks[0], blocks[1], brightness);
        size_t size = encodeJpeg(screen, layout, frame, sizeof(frame));
        check(size > 0, "does not fit", layout, brightness, size);
      }
    }
  }
}

static void testSmallBuffer() {
  static uint8_t screen[PIXELS];
  JpegLayout layout = LAYOUTS[4];
  fillWithNoise(screen, 255);
  size_t size = encodeJpeg(screen, layout, frame, sizeof(frame));
  check(encodeJpeg(screen, layout, frame, size - 1) == 0, "should not fit", layout, 255, size);
  check(encodeJpeg(screen, layout, frame, 100) == 0, "should not fit", layout, 255, 100);
}

int main() {
  setupJpeg();
  const struct {
    const char *name;
    void (*run)();
  } tests[] = {
      {"pictures", testPictures},
      {"largest frames", testLargestFrames},
      {"small buffer", testSmallBuffer},
  };
  for (const auto &test : tests) {
    int failuresBefore = failures;
    test.run();
    printf("%s: %s\n", failures == failuresBefore ? "ok" : "FAILED", test.name);
  }
  return failures > 0;
}
