// JPEG encoder for the screen (see jpeg.h)
//
// A block (8x8 samples of the frame) holds 1x1, 2x2 or 4x4 pixels of the screen, and each pixel is either off or on, so the
// frequencies of a block come from small tables instead of a DCT. The video has 4:2:0 chroma, which is always gray.

// The sketch is built for size, but the largest frames need speed
#pragma GCC optimize("O3")

#include "jpeg.h"

#include <math.h>
#include <string.h>

#include "tables.h"

static const int BLOCK_SIZE = 8;
static const int BLOCK_VALUES = BLOCK_SIZE * BLOCK_SIZE;
static const int MCU_SIZE = 16;

static const int MAX_BRIGHTNESS = 255;

// The DC value of a block is 8 times the average of the samples, after 128 is subtracted from them
static const int DC_GAIN = 8;
static const int DC_OF_BLACK = -128 * DC_GAIN;

static const uint8_t ZIGZAG[BLOCK_VALUES] = {
  0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
  41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
  30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

static const uint8_t END_OF_BLOCK = 0x00;
static const uint8_t RUN_OF_16_ZEROS = 0xF0;

// A Huffman table: the lengths and the symbols as JPEG has them, and the code of each symbol
static const int CODE_LENGTHS = 16;
static const int DC_SYMBOLS = 12;
static const int AC_SYMBOLS = 256;
struct Code {
  uint32_t bits;
  uint8_t length;
};

// DC Huffman table for the scales 2 and 4. The sizes 0 (same as the previous block) and 4 are the most frequent
static const uint8_t DC_CODES[CODE_LENGTHS + DC_SYMBOLS] = {
  0, 2, 3, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0,
  0, 4, 2, 3, 5, 1, 6, 7, 8, 9, 10, 11};

// Huffman table for the chroma, which only has the symbol 0
static const uint8_t CHROMA_CODES[CODE_LENGTHS + 1] = {1};
static const int CHROMA_BITS = 4;  // DC and AC of a Cb block and a Cr block, one bit each

// AC of the blocks of scale 4, for each of the 16 patterns of 2x2 pixels
static const int PATTERNS_SCALE_4 = 16;
static const int MAX_AC_SCALE_4 = 24;
static const int PIXELS_PER_BLOCK_SCALE_4 = 2;
static Code acScale4[PATTERNS_SCALE_4][MAX_AC_SCALE_4];
static uint8_t acCountScale4[PATTERNS_SCALE_4];

// Frequencies of a row of 4 pixels in a block of scale 2, for each row and pattern: at the maximum brightness, and divided
// by the quantization step for the current brightness. In zigzag order
static const int PIXELS_PER_BLOCK_SCALE_2 = 4;
static const int ROW_PATTERNS = 1 << PIXELS_PER_BLOCK_SCALE_2;
static const int FRACTION_BITS = 5;
static int16_t rowFrequencies[PIXELS_PER_BLOCK_SCALE_2][ROW_PATTERNS][BLOCK_VALUES];
static int16_t scaledRowFrequencies[PIXELS_PER_BLOCK_SCALE_2][ROW_PATTERNS][BLOCK_VALUES];
static int scaledBrightness;
static Code acCodesScale2[AC_SYMBOLS];

static uint8_t onPixels[1 << BLOCK_SIZE];

// Writes bits to the frame
struct BitWriter {
  uint8_t *next;
  uint8_t *end;
  uint32_t bits = 0;
  int count = 0;

  // Add up to 24 bits
  void put(uint32_t value, int length) {
    bits = bits << length | value;
    count += length;
    while (count >= 8) {
      count -= 8;
      uint8_t byte = bits >> count;
      if (next + 2 > end) {
        // Too long: keep the position at the end, which tells the caller
        next = end;
        return;
      }
      *next++ = byte;
      if (byte == 0xFF) {
        *next++ = 0;
      }
    }
  }

  void put(Code code) {
    put(code.bits, code.length);
  }

  // Fill the last byte with ones
  void finish() {
    if (count > 0) {
      put((1 << (8 - count)) - 1, 8 - count);
    }
  }
};

// The number of the bits of a value without its sign
static int sizeOf(int value) {
  static const uint8_t SIZES[] = {0, 1, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4};
  int rest = value < 0 ? -value : value;
  int size = 0;
  for (; rest > 15; rest >>= 4) {
    size += 4;
  }
  return size + SIZES[rest];
}

// The code of a value: the Huffman code of its symbol, then the value itself
static Code codeOf(Code symbol, int value, int size) {
  int offset = value < 0 ? (1 << size) - 1 : 0;
  return {symbol.bits << size | static_cast<uint32_t>(value + offset), static_cast<uint8_t>(symbol.length + size)};
}

static int symbolCount(uint8_t const *table) {
  int count = 0;
  for (int i = 0; i < CODE_LENGTHS; i++) {
    count += table[i];
  }
  return count;
}

static void makeCodes(uint8_t const *table, Code *codes) {
  uint8_t const *symbol = table + CODE_LENGTHS;
  uint16_t bits = 0;
  for (int length = 1; length <= CODE_LENGTHS; length++) {
    for (int i = 0; i < table[length - 1]; i++) {
      codes[*symbol++] = {bits++, static_cast<uint8_t>(length)};
    }
    bits <<= 1;
  }
}

static float cosineOf(int position, int frequency) {
  return (frequency == 0 ? sqrtf(0.125f) : 0.5f) * cosf((2 * position + 1) * frequency * static_cast<float>(M_PI) / 16);
}

// The frequencies of one pixel at (x, y) of the block that has pixelsPerBlock x pixelsPerBlock pixels
static void addPixel(int x, int y, int pixelsPerBlock, float *frequencies) {
  int size = BLOCK_SIZE / pixelsPerBlock;
  float horizontal[BLOCK_SIZE] = {};
  float vertical[BLOCK_SIZE] = {};
  for (int frequency = 0; frequency < BLOCK_SIZE; frequency++) {
    for (int i = 0; i < size; i++) {
      horizontal[frequency] += cosineOf(x * size + i, frequency);
      vertical[frequency] += cosineOf(y * size + i, frequency);
    }
  }
  for (int i = 0; i < BLOCK_VALUES; i++) {
    frequencies[i] += MAX_BRIGHTNESS * horizontal[i % BLOCK_SIZE] * vertical[i / BLOCK_SIZE];
  }
}

static void setupScale4() {
  Code codes[AC_SYMBOLS] = {};
  makeCodes(JPEG_AC_CODES_SCALE_4, codes);

  for (int pattern = 0; pattern < PATTERNS_SCALE_4; pattern++) {
    float frequencies[BLOCK_VALUES] = {};
    for (int i = 0; i < PIXELS_PER_BLOCK_SCALE_4 * PIXELS_PER_BLOCK_SCALE_4; i++) {
      if (pattern >> i & 1) {
        addPixel(i % PIXELS_PER_BLOCK_SCALE_4, i / PIXELS_PER_BLOCK_SCALE_4, PIXELS_PER_BLOCK_SCALE_4, frequencies);
      }
    }
    int count = 0;
    int zeros = 0;
    for (int i = 1; i < BLOCK_VALUES; i++) {
      int value = lroundf(frequencies[ZIGZAG[i]] / JPEG_AC_STEPS_SCALE_4[ZIGZAG[i]]);
      if (value == 0) {
        zeros++;
        continue;
      }
      int size = sizeOf(value);
      acScale4[pattern][count++] = codeOf(codes[zeros << 4 | size], value, size);
      zeros = 0;
    }
    if (zeros > 0) {
      acScale4[pattern][count++] = codes[END_OF_BLOCK];
    }
    acCountScale4[pattern] = count;
  }
}

static void setupScale2() {
  makeCodes(JPEG_AC_CODES_SCALE_2, acCodesScale2);

  for (int y = 0; y < PIXELS_PER_BLOCK_SCALE_2; y++) {
    float pixels[PIXELS_PER_BLOCK_SCALE_2][BLOCK_VALUES] = {};
    for (int x = 0; x < PIXELS_PER_BLOCK_SCALE_2; x++) {
      addPixel(x, y, PIXELS_PER_BLOCK_SCALE_2, pixels[x]);
    }
    for (int pattern = 0; pattern < ROW_PATTERNS; pattern++) {
      for (int i = 0; i < BLOCK_VALUES; i++) {
        float sum = 0;
        for (int x = 0; x < PIXELS_PER_BLOCK_SCALE_2; x++) {
          sum += pattern >> x & 1 ? pixels[x][ZIGZAG[i]] : 0;
        }
        rowFrequencies[y][pattern][i] = lroundf(sum / JPEG_AC_STEP_SCALE_2 * (1 << FRACTION_BITS));
      }
    }
  }
}

void setupJpeg() {
  for (int pattern = 0; pattern < 1 << BLOCK_SIZE; pattern++) {
    onPixels[pattern] = (pattern & 1) + onPixels[pattern >> 1];
  }
  setupScale4();
  setupScale2();
}

static int divideRounded(int value, int divisor) {
  return (value + (value < 0 ? -divisor : divisor) / 2) / divisor;
}

// How the DC values are quantized. values: by the number of the pixels that are on
struct DcQuantization {
  uint8_t step;
  int16_t values[PIXELS_PER_BLOCK_SCALE_2 * PIXELS_PER_BLOCK_SCALE_2 + 1];
};

// Find the largest step that keeps the error of the brightness within 1. Black may become darker than 0, which is shown as 0
static DcQuantization quantizeDc(int brightness, int pixelsPerBlock) {
  int pixels = pixelsPerBlock * pixelsPerBlock;
  DcQuantization dc = {};
  for (int step = 255; step > 0; step--) {
    bool isExact = true;
    for (int on = 1; on <= pixels && isExact; on++) {
      int exact = DC_GAIN * brightness * on / pixels + DC_OF_BLACK;
      dc.values[on] = divideRounded(exact, step);
      int error = dc.values[on] * step - exact;
      isExact = error <= DC_GAIN && error >= -DC_GAIN;
    }
    if (isExact) {
      dc.step = step;
      dc.values[0] = (DC_OF_BLACK - step + 1) / step;
      break;
    }
  }
  return dc;
}

static uint8_t *putSegment(uint8_t *next, uint8_t marker, size_t length) {
  *next++ = 0xFF;
  *next++ = marker;
  *next++ = (length + 2) >> 8;
  *next++ = (length + 2) & 0xFF;
  return next;
}

static uint8_t *putHuffmanTable(uint8_t *next, uint8_t id, uint8_t const *table) {
  size_t length = CODE_LENGTHS + symbolCount(table);
  next = putSegment(next, 0xC4, 1 + length);
  *next++ = id;
  memcpy(next, table, length);
  return next + length;
}

static uint8_t *putHeader(
    uint8_t *next, JpegLayout const &layout, uint8_t const *steps, uint8_t const *dcTable, uint8_t const *acTable) {
  static const uint8_t START[] = {0xFF, 0xD8};
  memcpy(next, START, sizeof(START));
  next += sizeof(START);

  next = putSegment(next, 0xDB, 1 + BLOCK_VALUES);
  *next++ = 0;
  for (int i = 0; i < BLOCK_VALUES; i++) {
    *next++ = steps[ZIGZAG[i]];
  }

  // Y has 2x2 blocks in each unit, and Cb and Cr have one
  const uint8_t frame[] = {
    8, static_cast<uint8_t>(layout.frameHeight >> 8), static_cast<uint8_t>(layout.frameHeight),
    static_cast<uint8_t>(layout.frameWidth >> 8), static_cast<uint8_t>(layout.frameWidth),
    3, 1, 0x22, 0, 2, 0x11, 0, 3, 0x11, 0};
  next = putSegment(next, 0xC0, sizeof(frame));
  memcpy(next, frame, sizeof(frame));
  next += sizeof(frame);

  next = putHuffmanTable(next, 0x00, dcTable);
  next = putHuffmanTable(next, 0x10, acTable);
  next = putHuffmanTable(next, 0x01, CHROMA_CODES);
  next = putHuffmanTable(next, 0x11, CHROMA_CODES);

  static const uint8_t SCAN[] = {3, 1, 0x00, 2, 0x11, 3, 0x11, 0, 63, 0};
  next = putSegment(next, 0xDA, sizeof(SCAN));
  memcpy(next, SCAN, sizeof(SCAN));
  return next + sizeof(SCAN);
}

static void putAcScale2(BitWriter &writer, uint32_t pattern) {
  int16_t const *rows[PIXELS_PER_BLOCK_SCALE_2];
  for (int y = 0; y < PIXELS_PER_BLOCK_SCALE_2; y++) {
    rows[y] = scaledRowFrequencies[y][pattern >> (y * PIXELS_PER_BLOCK_SCALE_2) & (ROW_PATTERNS - 1)];
  }
  int zeros = 0;
  for (int i = 1; i < BLOCK_VALUES; i++) {
    int sum = rows[0][i] + rows[1][i] + rows[2][i] + rows[3][i];
    int value = (sum + (1 << (FRACTION_BITS - 1))) >> FRACTION_BITS;
    if (value == 0) {
      zeros++;
      continue;
    }
    for (; zeros > 15; zeros -= 16) {
      writer.put(acCodesScale2[RUN_OF_16_ZEROS]);
    }
    int size = sizeOf(value);
    writer.put(codeOf(acCodesScale2[zeros << 4 | size], value, size));
    zeros = 0;
  }
  if (zeros > 0) {
    writer.put(acCodesScale2[END_OF_BLOCK]);
  }
}

// Reads the pixels of a block of the picture
struct BlockReader {
  uint8_t const *screen;
  int width;
  int pixelsPerBlock;
  int blocksPerPixel;

  // One bit for each pixel, from the top left
  uint32_t read(int blockX, int blockY) const {
    if (pixelsPerBlock == 1) {
      return screen[blockY / blocksPerPixel * width + blockX / blocksPerPixel] != 0;
    }
    uint8_t const *row = screen + (blockY * width + blockX) * pixelsPerBlock;
    uint32_t pattern = 0;
    int bit = 0;
    for (int y = 0; y < pixelsPerBlock; y++, row += width) {
      for (int x = 0; x < pixelsPerBlock; x++) {
        pattern |= static_cast<uint32_t>(row[x] != 0) << bit++;
      }
    }
    return pattern;
  }
};

static int findBrightness(uint8_t const *screen, int count) {
  for (int i = 0; i < count; i++) {
    if (screen[i] != 0) {
      return screen[i];
    }
  }
  return MAX_BRIGHTNESS;
}

size_t encodeJpeg(uint8_t const *screen, JpegLayout const &layout, uint8_t *buffer, size_t bufferSize) {
  static const size_t MAX_HEADER_SIZE = 512;
  static const uint8_t END[] = {0xFF, 0xD9};
  if (bufferSize < MAX_HEADER_SIZE + sizeof(END)) {
    return 0;
  }

  int brightness = findBrightness(screen, layout.screenWidth * layout.screenHeight);
  int pixelsPerBlock = layout.scale < BLOCK_SIZE ? BLOCK_SIZE / layout.scale : 1;
  DcQuantization dc = quantizeDc(brightness, pixelsPerBlock);

  // Tables of this scale and brightness
  uint8_t steps[BLOCK_VALUES] = {};
  uint8_t dcTable[CODE_LENGTHS + DC_SYMBOLS];
  static const uint8_t AC_CODES_SCALE_8[CODE_LENGTHS + 1] = {1};
  uint8_t const *acTable = AC_CODES_SCALE_8;
  memcpy(dcTable, DC_CODES, sizeof(dcTable));
  memset(steps, 1, sizeof(steps));
  if (pixelsPerBlock == 1) {
    // Only two differences appear after the first block: none, and between off and on
    static const uint8_t LENGTHS[CODE_LENGTHS] = {1, 1, 0, 0, 0, 10};
    int frequent = sizeOf(dc.values[1] - dc.values[0]);
    memcpy(dcTable, LENGTHS, sizeof(LENGTHS));
    uint8_t *symbol = dcTable + CODE_LENGTHS;
    *symbol++ = 0;
    *symbol++ = frequent;
    for (int size = 1; size < DC_SYMBOLS; size++) {
      if (size != frequent) {
        *symbol++ = size;
      }
    }
  } else if (pixelsPerBlock == PIXELS_PER_BLOCK_SCALE_4) {
    acTable = JPEG_AC_CODES_SCALE_4;
    for (int i = 1; i < BLOCK_VALUES; i++) {
      int step = divideRounded(JPEG_AC_STEPS_SCALE_4[i] * brightness, MAX_BRIGHTNESS);
      steps[i] = step > 0 ? step : 1;
    }
  } else {
    acTable = JPEG_AC_CODES_SCALE_2;
    memset(steps, JPEG_AC_STEP_SCALE_2, sizeof(steps));
    if (scaledBrightness != brightness) {
      int16_t const *from = &rowFrequencies[0][0][0];
      int16_t *to = &scaledRowFrequencies[0][0][0];
      for (size_t i = 0; i < sizeof(rowFrequencies) / sizeof(*from); i++) {
        to[i] = (from[i] * (brightness + 1)) >> 8;
      }
      scaledBrightness = brightness;
    }
  }
  steps[0] = dc.step;

  Code dcCodes[DC_SYMBOLS];
  makeCodes(dcTable, dcCodes);
  Code endOfBlock = {0, 1};
  if (pixelsPerBlock == PIXELS_PER_BLOCK_SCALE_4) {
    endOfBlock = acScale4[0][0];
  } else if (pixelsPerBlock == PIXELS_PER_BLOCK_SCALE_2) {
    endOfBlock = acCodesScale2[END_OF_BLOCK];
  }

  BitWriter writer = {putHeader(buffer, layout, steps, dcTable, acTable), buffer + bufferSize - sizeof(END)};
  BlockReader reader = {screen, layout.screenWidth, pixelsPerBlock, layout.scale / BLOCK_SIZE};

  // Position of the picture, in blocks
  int columns = layout.screenWidth * layout.scale / BLOCK_SIZE;
  int rows = layout.screenHeight * layout.scale / BLOCK_SIZE;
  int left = (layout.frameWidth / BLOCK_SIZE - columns) / 2;
  int top = (layout.frameHeight / BLOCK_SIZE - rows) / 2;

  int previousDc = 0;
  auto putBlock = [&](int x, int y) {
    bool isInside = x >= 0 && x < columns && y >= 0 && y < rows;
    uint32_t pattern = isInside ? reader.read(x, y) : 0;
    int value = dc.values[onPixels[pattern & 0xFF] + onPixels[pattern >> 8]];
    int difference = value - previousDc;
    previousDc = value;
    int size = sizeOf(difference);
    writer.put(codeOf(dcCodes[size], difference, size));
    if (pattern == 0 || pixelsPerBlock == 1) {
      writer.put(endOfBlock);
    } else if (pixelsPerBlock == PIXELS_PER_BLOCK_SCALE_4) {
      for (int i = 0; i < acCountScale4[pattern]; i++) {
        writer.put(acScale4[pattern][i]);
      }
    } else {
      putAcScale2(writer, pattern);
    }
  };

  // Two blocks that are black like the block before them. A unit has four of them
  uint32_t blackBits = 0;
  int blackLength = 0;
  for (int i = 0; i < 2; i++) {
    blackBits = blackBits << dcCodes[0].length | dcCodes[0].bits;
    blackBits = blackBits << endOfBlock.length | endOfBlock.bits;
    blackLength += dcCodes[0].length + endOfBlock.length;
  }

  int unitsX = (layout.frameWidth + MCU_SIZE - 1) / MCU_SIZE;
  int unitsY = (layout.frameHeight + MCU_SIZE - 1) / MCU_SIZE;
  for (int unitY = 0; unitY < unitsY; unitY++) {
    int y = unitY * 2 - top;
    for (int unitX = 0; unitX < unitsX; unitX++) {
      int x = unitX * 2 - left;
      bool isBlack = x + 1 < 0 || x >= columns || y + 1 < 0 || y >= rows;
      if (isBlack && previousDc == dc.values[0]) {
        writer.put(blackBits, blackLength);
        writer.put(blackBits, blackLength);
      } else {
        putBlock(x, y);
        putBlock(x + 1, y);
        putBlock(x, y + 1);
        putBlock(x + 1, y + 1);
      }
      writer.put(0, CHROMA_BITS);
    }
  }
  writer.finish();
  if (writer.next == writer.end) {
    return 0;
  }
  memcpy(writer.next, END, sizeof(END));
  return writer.next + sizeof(END) - buffer;
}
