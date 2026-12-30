// USB camera (see video.h)

#include "video.h"

#include <Adafruit_TinyUSB.h>

// Name of the camera on the host. The web page finds the camera by this name (see SPEC.md)
static const char *const DEVICE_NAME = "Pico Virtua Display";

static const uint8_t TERMINAL_CAMERA = 1;
static const uint8_t TERMINAL_OUTPUT = 2;

// YUY2 has 16 bits per pixel: Y of each pixel, and U and V shared by two pixels
static const uint8_t BITS_PER_PIXEL = 16;
static const uint32_t FRAME_SIZE = VIDEO_WIDTH * VIDEO_HEIGHT * BITS_PER_PIXEL / 8;

// Luma of a pixel that is off and of the maximum brightness (limited range), and the chroma of gray
static const uint8_t LUMA_OFF = 16;
static const uint8_t LUMA_MAX = 235;
static const uint8_t CHROMA_GRAY = 128;

// Frame intervals of UVC are in units of 100 ns
static const uint32_t FRAME_INTERVAL = 10000000 / VIDEO_FRAME_RATE;
static const uint32_t INTERVAL_UNITS_PER_US = 10;

static Adafruit_USBD_Video video;
static uint8_t frameBuffer[FRAME_SIZE];

// Set from the USB interrupt: whether a frame is being sent, and the frame interval that the host has chosen
static volatile bool sending;
static volatile uint32_t frameIntervalUs = FRAME_INTERVAL / INTERVAL_UNITS_PER_US;

static uint32_t lastFrameUs;

static void setupDescriptors() {
  // The library fills in the lengths and the types of the descriptors
  tusb_desc_video_control_camera_terminal_t camera = {};
  camera.bTerminalID = TERMINAL_CAMERA;
  camera.wTerminalType = VIDEO_ITT_CAMERA;
  video.addTerminal(&camera);

  tusb_desc_video_control_output_terminal_t output = {};
  output.bTerminalID = TERMINAL_OUTPUT;
  output.wTerminalType = VIDEO_TT_STREAMING;
  output.bSourceID = TERMINAL_CAMERA;
  video.addTerminal(&output);

  static const uint8_t guidYuy2[] = {TUD_VIDEO_GUID_YUY2};
  tusb_desc_video_format_uncompressed_t format = {};
  format.bFormatIndex = 1;
  format.bNumFrameDescriptors = 1;
  memcpy(format.guidFormat, guidYuy2, sizeof(guidYuy2));
  format.bBitsPerPixel = BITS_PER_PIXEL;
  format.bDefaultFrameIndex = 1;
  video.addFormat(&format);

  // Any rate from 1 fps to the default rate
  tusb_desc_video_frame_uncompressed_continuous_t frame = {};
  frame.bFrameIndex = 1;
  frame.wWidth = VIDEO_WIDTH;
  frame.wHeight = VIDEO_HEIGHT;
  frame.dwMinBitRate = FRAME_SIZE * 8;
  frame.dwMaxBitRate = FRAME_SIZE * 8 * VIDEO_FRAME_RATE;
  frame.dwMaxVideoFrameBufferSize = FRAME_SIZE;
  frame.dwDefaultFrameInterval = FRAME_INTERVAL;
  frame.dwFrameInterval[0] = FRAME_INTERVAL;                     // min
  frame.dwFrameInterval[1] = FRAME_INTERVAL * VIDEO_FRAME_RATE;  // max
  frame.dwFrameInterval[2] = FRAME_INTERVAL;                     // step
  video.addFrame(&frame);

  tusb_desc_video_streaming_color_matching_t color = {};
  color.bColorPrimaries = VIDEO_COLOR_PRIMARIES_BT709;
  color.bTransferCharacteristics = VIDEO_COLOR_XFER_CH_BT709;
  color.bMatrixCoefficients = VIDEO_COLOR_COEF_SMPTE170M;
  video.addColorMatching(&color);
}

void setupVideo() {
  TinyUSBDevice.setProductDescriptor(DEVICE_NAME);
  video.setStringDescriptor(DEVICE_NAME);
  setupDescriptors();
  video.begin();

  // USB has already started before setup(), so re-enumerate to apply the settings above
  if (TinyUSBDevice.mounted()) {
    TinyUSBDevice.detach();
    delay(10);
    TinyUSBDevice.attach();
  }
}

bool isVideoFrameDue() {
  if (!tud_video_n_streaming(0, 0)) {
    // A frame dropped by a reset of the bus never completes
    sending = false;
    return false;
  }
  return !sending && micros() - lastFrameUs >= frameIntervalUs;
}

void sendVideoFrame(uint8_t const *screen) {
  // Keep the pace even if this frame is a little late, but do not hurry after a pause
  uint32_t nowUs = micros();
  lastFrameUs = nowUs - lastFrameUs < 2 * frameIntervalUs ? lastFrameUs + frameIntervalUs : nowUs;

  for (uint32_t i = 0; i < FRAME_SIZE; i += 2) {
    frameBuffer[i] = LUMA_OFF + (LUMA_MAX - LUMA_OFF) * *screen++ / 255;
    frameBuffer[i + 1] = CHROMA_GRAY;
  }

  sending = true;
  if (!tud_video_n_frame_xfer(0, 0, frameBuffer, FRAME_SIZE)) {
    sending = false;
  }
}

// Callbacks of TinyUSB (run in the USB interrupt). A frame that is aborted also comes to the first one
extern "C" void tud_video_frame_xfer_complete_cb(uint_fast8_t controlIndex, uint_fast8_t streamIndex) {
  sending = false;
}

extern "C" int tud_video_commit_cb(
    uint_fast8_t controlIndex, uint_fast8_t streamIndex, video_probe_and_commit_control_t const *parameters) {
  frameIntervalUs = parameters->dwFrameInterval / INTERVAL_UNITS_PER_US;
  return VIDEO_ERROR_NONE;
}
