// USB camera (see video.h)

#include "video.h"

#include <Adafruit_TinyUSB.h>

#include "../jpeg/jpeg.h"

static const uint8_t TERMINAL_CAMERA = 1;
static const uint8_t TERMINAL_OUTPUT = 2;

static const uint32_t CLOCK_FREQUENCY = 27000000;
static const uint16_t BULK_PACKET_SIZE = 64;

// Frame intervals of UVC are in units of 100 ns
static const uint32_t FRAME_INTERVAL = 10000000 / VIDEO_FRAME_RATE;
static const uint32_t INTERVAL_UNITS_PER_US = 10;

// Frame sizes that the host can choose: the screen enlarged by these scales, then the common sizes
static const uint8_t SCALES[] = {2, 4, 8};
static const uint16_t COMMON_SIZES[][2] = {{640, 480}, {800, 600}, {1024, 768}, {1280, 720}, {1920, 1080}};
static const int SCALE_COUNT = sizeof(SCALES) / sizeof(*SCALES);
static const int LAYOUT_COUNT = SCALE_COUNT + sizeof(COMMON_SIZES) / sizeof(*COMMON_SIZES);
static const int DEFAULT_LAYOUT = 2;
static JpegLayout layouts[LAYOUT_COUNT];

// The encoder can enlarge by 4 or by a multiple of this
static const int SCALE_UNIT = 8;
static const int SMALL_SCALE = 4;

// The library only has an uncompressed camera with one frame size, so make the descriptors here
class Camera : public Adafruit_USBD_Interface {
public:
  uint16_t getInterfaceDescriptor(uint8_t, uint8_t *buffer, uint16_t bufferSize) override;
};

static Camera camera;

// One frame is made while the other is being sent
struct Frame {
  uint8_t data[JPEG_MAX_SIZE];
  size_t size;
  int layout;
};
static Frame frames[2];
static int nextFrame;
static bool isNextFrameReady;

// Set from the USB interrupt: whether a frame is being sent, and what the host has chosen
static volatile bool isSending;
static volatile int chosenLayout = DEFAULT_LAYOUT;
static volatile uint32_t payloadSize = CFG_TUD_VIDEO_STREAMING_EP_BUFSIZE;
static volatile uint32_t frameIntervalUs = FRAME_INTERVAL / INTERVAL_UNITS_PER_US;

static uint32_t lastFrameUs;

// When the host took the last frame. The host does not tell that it has stopped, so the video is taken as stopped after
// this time, which is longer than the longest frame interval
static volatile uint32_t lastSentMs;
static const uint32_t STOPPED_MS = 1500;

struct TU_ATTR_PACKED CameraDescriptor {
  tusb_desc_interface_assoc_t association;

  tusb_desc_interface_t control;
  struct TU_ATTR_PACKED {
    tusb_desc_video_control_header_1itf_t header;
    tusb_desc_video_control_camera_terminal_t camera;
    tusb_desc_video_control_output_terminal_t output;
  } controlDetails;

  tusb_desc_interface_t streaming;
  struct TU_ATTR_PACKED {
    tusb_desc_video_streaming_input_header_1byte_t header;
    tusb_desc_video_format_mjpeg_t format;
    tusb_desc_video_frame_mjpeg_continuous_t frames[LAYOUT_COUNT];
    tusb_desc_video_streaming_color_matching_t color;
  } streamingDetails;
  tusb_desc_endpoint_t endpoint;
};

// The descriptor given to the USB device, to change the frame sizes later
static CameraDescriptor *installedDescriptor;

// Put the frame sizes, which depend on the size of the screen
static void putFrameSizes(CameraDescriptor *descriptor) {
  for (int i = 0; i < LAYOUT_COUNT; i++) {
    auto &frame = descriptor->streamingDetails.frames[i];
    frame.wWidth = layouts[i].frameWidth;
    frame.wHeight = layouts[i].frameHeight;
    frame.dwMaxVideoFrameBufferSize = static_cast<uint32_t>(layouts[i].frameWidth) * layouts[i].frameHeight * 2;
  }
}

uint16_t Camera::getInterfaceDescriptor(uint8_t, uint8_t *buffer, uint16_t bufferSize) {
  CameraDescriptor descriptor = {};
  if (buffer == nullptr) {
    return sizeof(descriptor);
  }
  if (bufferSize < sizeof(descriptor)) {
    return 0;
  }
  uint8_t controlInterface = TinyUSBDevice.allocInterface(2);
  uint8_t streamingInterface = controlInterface + 1;
  uint8_t endpoint = TinyUSBDevice.allocEndpoint(TUSB_DIR_IN);

  auto &association = descriptor.association;
  association.bLength = sizeof(association);
  association.bDescriptorType = TUSB_DESC_INTERFACE_ASSOCIATION;
  association.bFirstInterface = controlInterface;
  association.bInterfaceCount = 2;
  association.bFunctionClass = TUSB_CLASS_VIDEO;
  association.bFunctionSubClass = VIDEO_SUBCLASS_INTERFACE_COLLECTION;
  association.bFunctionProtocol = VIDEO_ITF_PROTOCOL_UNDEFINED;

  auto &control = descriptor.control;
  control.bLength = sizeof(control);
  control.bDescriptorType = TUSB_DESC_INTERFACE;
  control.bInterfaceNumber = controlInterface;
  control.bInterfaceClass = TUSB_CLASS_VIDEO;
  control.bInterfaceSubClass = VIDEO_SUBCLASS_CONTROL;
  control.bInterfaceProtocol = VIDEO_ITF_PROTOCOL_15;
  control.iInterface = _strid;

  auto &controlHeader = descriptor.controlDetails.header;
  controlHeader.bLength = sizeof(controlHeader);
  controlHeader.bDescriptorType = TUSB_DESC_CS_INTERFACE;
  controlHeader.bDescriptorSubType = VIDEO_CS_ITF_VC_HEADER;
  controlHeader.bcdUVC = VIDEO_BCD_1_50;
  controlHeader.wTotalLength = sizeof(descriptor.controlDetails);
  controlHeader.dwClockFrequency = CLOCK_FREQUENCY;
  controlHeader.bInCollection = 1;
  controlHeader.baInterfaceNr[0] = streamingInterface;

  auto &cameraTerminal = descriptor.controlDetails.camera;
  cameraTerminal.bLength = sizeof(cameraTerminal);
  cameraTerminal.bDescriptorType = TUSB_DESC_CS_INTERFACE;
  cameraTerminal.bDescriptorSubType = VIDEO_CS_ITF_VC_INPUT_TERMINAL;
  cameraTerminal.bTerminalID = TERMINAL_CAMERA;
  cameraTerminal.wTerminalType = VIDEO_ITT_CAMERA;
  cameraTerminal.bControlSize = 3;

  auto &outputTerminal = descriptor.controlDetails.output;
  outputTerminal.bLength = sizeof(outputTerminal);
  outputTerminal.bDescriptorType = TUSB_DESC_CS_INTERFACE;
  outputTerminal.bDescriptorSubType = VIDEO_CS_ITF_VC_OUTPUT_TERMINAL;
  outputTerminal.bTerminalID = TERMINAL_OUTPUT;
  outputTerminal.wTerminalType = VIDEO_TT_STREAMING;
  outputTerminal.bSourceID = TERMINAL_CAMERA;

  auto &streaming = descriptor.streaming;
  streaming.bLength = sizeof(streaming);
  streaming.bDescriptorType = TUSB_DESC_INTERFACE;
  streaming.bInterfaceNumber = streamingInterface;
  streaming.bNumEndpoints = 1;
  streaming.bInterfaceClass = TUSB_CLASS_VIDEO;
  streaming.bInterfaceSubClass = VIDEO_SUBCLASS_STREAMING;
  streaming.bInterfaceProtocol = VIDEO_ITF_PROTOCOL_15;
  streaming.iInterface = _strid;

  auto &streamingHeader = descriptor.streamingDetails.header;
  streamingHeader.bLength = sizeof(streamingHeader);
  streamingHeader.bDescriptorType = TUSB_DESC_CS_INTERFACE;
  streamingHeader.bDescriptorSubType = VIDEO_CS_ITF_VS_INPUT_HEADER;
  streamingHeader.bNumFormats = 1;
  streamingHeader.wTotalLength = sizeof(descriptor.streamingDetails);
  streamingHeader.bEndpointAddress = endpoint;
  streamingHeader.bTerminalLink = TERMINAL_OUTPUT;
  streamingHeader.bControlSize = 1;

  auto &format = descriptor.streamingDetails.format;
  format.bLength = sizeof(format);
  format.bDescriptorType = TUSB_DESC_CS_INTERFACE;
  format.bDescriptorSubType = VIDEO_CS_ITF_VS_FORMAT_MJPEG;
  format.bFormatIndex = 1;
  format.bNumFrameDescriptors = LAYOUT_COUNT;
  format.bDefaultFrameIndex = DEFAULT_LAYOUT + 1;

  for (int i = 0; i < LAYOUT_COUNT; i++) {
    // Any rate from 1 fps to the default rate
    auto &frame = descriptor.streamingDetails.frames[i];
    frame.bLength = sizeof(frame);
    frame.bDescriptorType = TUSB_DESC_CS_INTERFACE;
    frame.bDescriptorSubType = VIDEO_CS_ITF_VS_FRAME_MJPEG;
    frame.bFrameIndex = i + 1;
    frame.dwMinBitRate = JPEG_MAX_SIZE * 8;
    frame.dwMaxBitRate = JPEG_MAX_SIZE * 8 * VIDEO_FRAME_RATE;
    frame.dwDefaultFrameInterval = FRAME_INTERVAL;
    frame.dwFrameInterval[0] = FRAME_INTERVAL;                     // min
    frame.dwFrameInterval[1] = FRAME_INTERVAL * VIDEO_FRAME_RATE;  // max
    frame.dwFrameInterval[2] = FRAME_INTERVAL;                     // step
  }

  putFrameSizes(&descriptor);

  auto &color = descriptor.streamingDetails.color;
  color.bLength = sizeof(color);
  color.bDescriptorType = TUSB_DESC_CS_INTERFACE;
  color.bDescriptorSubType = VIDEO_CS_ITF_VS_COLORFORMAT;
  color.bColorPrimaries = VIDEO_COLOR_PRIMARIES_BT709;
  color.bTransferCharacteristics = VIDEO_COLOR_XFER_CH_BT709;
  color.bMatrixCoefficients = VIDEO_COLOR_COEF_SMPTE170M;

  auto &bulk = descriptor.endpoint;
  bulk.bLength = sizeof(bulk);
  bulk.bDescriptorType = TUSB_DESC_ENDPOINT;
  bulk.bEndpointAddress = endpoint;
  bulk.bmAttributes.xfer = TUSB_XFER_BULK;
  bulk.wMaxPacketSize = BULK_PACKET_SIZE;

  memcpy(buffer, &descriptor, sizeof(descriptor));
  installedDescriptor = reinterpret_cast<CameraDescriptor *>(buffer);
  return sizeof(descriptor);
}

// The largest scale that the encoder can use for the screen to fit in the frame
static int findScale(int screenWidth, int screenHeight, int frameWidth, int frameHeight) {
  int scale = min(frameWidth / screenWidth, frameHeight / screenHeight);
  return scale >= SCALE_UNIT ? scale / SCALE_UNIT * SCALE_UNIT : SMALL_SCALE;
}

static void updateLayouts(int screenWidth, int screenHeight) {
  for (int i = 0; i < LAYOUT_COUNT; i++) {
    JpegLayout &layout = layouts[i];
    layout.screenWidth = screenWidth;
    layout.screenHeight = screenHeight;
    if (i < SCALE_COUNT) {
      layout.scale = SCALES[i];
      layout.frameWidth = screenWidth * layout.scale;
      layout.frameHeight = screenHeight * layout.scale;
    } else {
      layout.frameWidth = COMMON_SIZES[i - SCALE_COUNT][0];
      layout.frameHeight = COMMON_SIZES[i - SCALE_COUNT][1];
      layout.scale = findScale(screenWidth, screenHeight, layout.frameWidth, layout.frameHeight);
    }
  }
}

void setupVideo(const char *name, int screenWidth, int screenHeight) {
  updateLayouts(screenWidth, screenHeight);
  camera.setStringDescriptor(name);
  TinyUSBDevice.addInterface(camera);
}

void resizeVideo(int screenWidth, int screenHeight) {
  updateLayouts(screenWidth, screenHeight);
  putFrameSizes(installedDescriptor);
}

bool isVideoReceived() {
  return tud_video_n_streaming(0, 0) && millis() - lastSentMs < STOPPED_MS;
}

bool isVideoFrameDue() {
  if (!tud_video_n_streaming(0, 0)) {
    // A frame dropped by a reset of the bus never completes
    isSending = false;
    isNextFrameReady = false;
    return false;
  }
  Frame &frame = frames[nextFrame];
  if (isNextFrameReady && frame.layout != chosenLayout) {
    isNextFrameReady = false;
  }
  uint32_t nowUs = micros();
  if (isNextFrameReady && !isSending && nowUs - lastFrameUs >= frameIntervalUs) {
    // Keep the pace even if this frame is a little late, but do not hurry after a pause
    lastFrameUs = nowUs - lastFrameUs < 2 * frameIntervalUs ? lastFrameUs + frameIntervalUs : nowUs;
    // TinyUSB runs in an interrupt, which would wait forever for a lock that this call holds
    noInterrupts();
    isSending = tud_video_n_frame_xfer(0, 0, frame.data, frame.size);
    interrupts();
    nextFrame = 1 - nextFrame;
    isNextFrameReady = false;
  }
  return !isNextFrameReady;
}

// Whether the host cannot see the end of the last payload of the frame. A payload ends with a packet that is not full, or at
// its maximum size. The library does not send an empty packet, so the next frame would be taken as a part of this one
static bool isEndHidden(size_t frameSize) {
  static const size_t HEADER_SIZE = sizeof(tusb_video_payload_header_t);
  size_t lastSize = HEADER_SIZE + frameSize % (payloadSize - HEADER_SIZE);
  return lastSize % BULK_PACKET_SIZE == 0;
}

void sendVideoFrame(uint8_t const *screen) {
  Frame &frame = frames[nextFrame];
  frame.layout = chosenLayout;
  frame.size = encodeJpeg(screen, layouts[frame.layout], frame.data, sizeof(frame.data) - 1);
  isNextFrameReady = frame.size > 0;
  if (isNextFrameReady && isEndHidden(frame.size)) {
    // Bytes after the end of the picture are ignored
    frame.data[frame.size++] = 0;
  }
}

// Callbacks of TinyUSB (run in the USB interrupt). A frame that is aborted also comes to the first one
extern "C" void tud_video_frame_xfer_complete_cb(uint_fast8_t, uint_fast8_t) {
  isSending = false;
  lastSentMs = millis();
}

extern "C" int tud_video_commit_cb(
    uint_fast8_t, uint_fast8_t, video_probe_and_commit_control_t const *parameters) {
  if (parameters->bFrameIndex < 1 || parameters->bFrameIndex > LAYOUT_COUNT) {
    return VIDEO_ERROR_OUT_OF_RANGE;
  }
  chosenLayout = parameters->bFrameIndex - 1;
  payloadSize = parameters->dwMaxPayloadTransferSize;
  frameIntervalUs = parameters->dwFrameInterval / INTERVAL_UNITS_PER_US;
  lastSentMs = millis();
  return VIDEO_ERROR_NONE;
}
