// Stub of the device (the USB camera and the settings HID), for checking the web page in the browser of the Playwright MCP
// server. Loaded with --init-script before the scripts of the page. It sends the same test pattern as the firmware
// (see src/pattern/pattern.cpp), and handles the settings as SPEC.md describes.
//
// Add ?stub=<case> to the URL of the page to check another case:
//   unnamed: the camera has another name      none: the device is not connected
//   denied: the use of the camera is denied   late: the device is connected 5 seconds after the page is loaded
//   nohid: the user does not choose the settings HID
//   unplug: the device is unplugged 2 seconds after its camera is first opened, and connected again 1 second later
//   stuck: the same, but the browser ignores the camera until the device reconnects as the page asks
//   busy: another application receives the video

(() => {
  // Like real browsers, the cameras and the HIDs are available only in a secure context
  if (!window.isSecureContext) {
    return;
  }

  const PANELS = [[128, 64], [128, 32], [96, 16], [72, 40], [64, 48], [64, 32]];
  const SCALES = [2, 4, 8];
  const COMMON_SIZES = [[640, 480], [800, 600], [1024, 768], [1280, 720], [1920, 1080]];
  const FRAME_RATE = 30;
  const UNPLUG_MS = 2000;
  const REPLUG_MS = 1000;
  const LATE_MS = 5000;
  const RECONNECTION_MS = 5000;
  // Time that the browser takes to list the camera
  const LISTING_MS = 5000;
  const DEVICE_ID = "stub";

  const REPORT_ID = 2;
  const REPORT_SIZE = 63;
  const OK = 0;
  const UNKNOWN_COMMAND = 1;
  const INVALID_ARGUMENT = 2;
  const BUSY = 3;

  const stubCase = new URLSearchParams(location.search).get("stub");
  const label = stubCase === "unnamed" ? "Stub Camera" : "Pico Virtua Display (239a:cafe)";
  const settings = { panel: 0, i2cAddress: 0x3c };

  // Whether the use of the camera and of the HID has been allowed (the name of the camera is hidden until then)
  let isCameraAllowed = false;
  let isHidAllowed = false;

  // Whether the device is connected, whether the browser lists the camera, and the video being received
  let isConnected = stubCase !== "none" && stubCase !== "late";
  let isListed = isConnected;
  let openTrack = null;
  let wasUnplugged = false;

  const hid = new EventTarget();
  let hidDevice = null;

  class StubHidDevice extends EventTarget {
    vendorId = 0x239a;
    productId = 0xcafe;
    productName = "Pico Virtua Display";
    collections = [{ usagePage: 0xff00, usage: 0x01 }];
    opened = false;

    async open() {
      this.opened = true;
    }

    async sendReport(reportId, data) {
      if (!this.opened || this !== hidDevice || reportId !== REPORT_ID || data.length !== REPORT_SIZE) {
        throw new DOMException("Failed to write the report.", "NotAllowedError");
      }
      const response = new Uint8Array(REPORT_SIZE);
      response.set([data[0], runCommand(data), settings.panel, settings.i2cAddress]);
      const event = new Event("inputreport");
      Object.assign(event, { reportId: REPORT_ID, data: new DataView(response.buffer) });
      setTimeout(() => this.dispatchEvent(event));
    }
  }

  function connect(isCameraFound = true) {
    isConnected = true;
    hidDevice = new StubHidDevice();
    hid.dispatchEvent(new Event("connect"));
    if (isCameraFound) {
      setTimeout(() => {
        isListed = isConnected;
      }, LISTING_MS);
    }
  }

  function disconnect() {
    isConnected = false;
    isListed = false;
    hidDevice = null;
    const track = openTrack;
    track?.stop();
    track?.dispatchEvent(new Event("ended"));
    hid.dispatchEvent(new Event("disconnect"));
  }

  function runCommand([command, panel, i2cAddress]) {
    const isBusy = openTrack !== null || stubCase === "busy";
    const reconnect = () => setTimeout(() => {
      disconnect();
      setTimeout(connect, RECONNECTION_MS);
    }, 100);
    switch (command) {
      case 1:
        if (isBusy) {
          return BUSY;
        }
        reconnect();
        return OK;
      case 2:
        return OK;
      case 3:
        if (!(panel in PANELS) || ![0x3c, 0x3d].includes(i2cAddress)) {
          return INVALID_ARGUMENT;
        }
        if (panel !== settings.panel) {
          if (isBusy) {
            return BUSY;
          }
          reconnect();
        }
        Object.assign(settings, { panel, i2cAddress });
        return OK;
      default:
        return UNKNOWN_COMMAND;
    }
  }

  function isPixelOn(x, y, width, height, frameNumber) {
    if (x === 0 || y === 0 || x === width - 1 || y === height - 1) {
      return true;
    }
    if (y >= height - 10) {
      const barX = frameNumber % width;
      return y >= height - 9 && x >= barX && x < barX + 8;
    }
    if (x >= 2 && x < 18 && y >= 2 && y < 18) {
      return true;
    }
    return x >= width / 2 && x < width - 2 && y >= 2 && (x + y) % 2 === 0;
  }

  function openStream(frameWidth, frameHeight, isChosen) {
    const [width, height] = PANELS[settings.panel];
    const canvas = document.createElement("canvas");
    canvas.width = frameWidth;
    canvas.height = frameHeight;
    const context = canvas.getContext("2d");
    const maxScale = Math.min(frameWidth / width, frameHeight / height);
    const scale = maxScale >= 8 ? Math.floor(maxScale / 8) * 8 : Math.min(maxScale, 4);
    const left = (frameWidth - width * scale) / 2;
    const top = (frameHeight - height * scale) / 2;
    let frameNumber = 0;

    function draw() {
      context.fillStyle = "black";
      context.fillRect(0, 0, frameWidth, frameHeight);
      context.fillStyle = "white";
      for (let i = 0; i < width * height; i++) {
        const x = i % width;
        const y = Math.floor(i / width);
        if (isPixelOn(x, y, width, height, frameNumber)) {
          context.fillRect(left + x * scale, top + y * scale, scale, scale);
        }
      }
      frameNumber++;
    }

    draw();
    const stream = canvas.captureStream(FRAME_RATE);
    const track = stream.getVideoTracks()[0];
    Object.defineProperty(track, "label", { value: label });
    openTrack = track;
    const stop = track.stop.bind(track);
    track.stop = () => {
      stop();
      if (openTrack === track) {
        openTrack = null;
      }
    };
    const timer = setInterval(() => {
      if (track.readyState === "ended") {
        clearInterval(timer);
        return;
      }
      draw();
    }, 1000 / FRAME_RATE);

    // The page may first open any camera only to ask for the permission
    if ((stubCase === "unplug" || stubCase === "stuck") && isChosen && !wasUnplugged) {
      wasUnplugged = true;
      setTimeout(() => {
        disconnect();
        setTimeout(() => connect(stubCase === "unplug"), REPLUG_MS);
      }, UNPLUG_MS);
    }
    return stream;
  }

  function frameSizes() {
    return [...SCALES.map((scale) => PANELS[settings.panel].map((length) => length * scale)), ...COMMON_SIZES];
  }

  Object.assign(hid, {
    getDevices: async () => (isConnected && isHidAllowed ? [hidDevice] : []),
    requestDevice: async () => {
      isHidAllowed = isConnected && stubCase !== "nohid";
      return isHidAllowed ? [hidDevice] : [];
    },
  });
  Object.defineProperty(navigator, "hid", { value: hid });

  navigator.mediaDevices.enumerateDevices = async () => {
    if (!isListed) {
      return [];
    }
    return [{
      kind: "videoinput", deviceId: isCameraAllowed ? DEVICE_ID : "", groupId: "", label: isCameraAllowed ? label : "",
    }];
  };

  navigator.mediaDevices.getUserMedia = async (constraints) => {
    if (stubCase === "denied") {
      throw new DOMException("Permission denied", "NotAllowedError");
    }
    const { deviceId, width, height } = constraints.video;
    if (!isListed || (deviceId !== undefined && deviceId.exact !== DEVICE_ID)) {
      throw new DOMException("Requested device not found", "NotFoundError");
    }
    isCameraAllowed = true;
    const size = width === undefined
      ? [640, 480] : frameSizes().find((candidate) => candidate[0] === width.exact && candidate[1] === height.exact);
    if (size === undefined) {
      throw Object.assign(new DOMException("", "OverconstrainedError"), { constraint: "width" });
    }
    return openStream(...size, deviceId !== undefined);
  };

  if (isConnected) {
    hidDevice = new StubHidDevice();
  } else if (stubCase === "late") {
    setTimeout(connect, LATE_MS);
  }
})();
