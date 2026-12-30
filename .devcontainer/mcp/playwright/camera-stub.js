// Stub of the device in place of the USB cameras, for checking the web page in the browser of the Playwright MCP
// server. Loaded with --init-script before the scripts of the page. It sends the same test pattern as the firmware
// (see src/pattern/pattern.cpp).
//
// Add ?stub=<case> to the URL of the page to check another case:
//   unnamed: the camera has another name    none: there is no camera
//   denied: the use of the camera is denied  late: the camera is found 5 seconds after the page is loaded
//   unplug: the camera is unplugged 2 seconds after it is first opened, and found again 6 seconds later

(() => {
  // Like real browsers, the cameras are available only in a secure context
  if (!window.isSecureContext) {
    return;
  }

  const WIDTH = 128;
  const HEIGHT = 64;
  const FRAME_RATE = 30;
  const UNPLUG_MS = 2000;
  const REPLUG_MS = 6000;
  const LATE_MS = 5000;
  const DEVICE_ID = "stub";

  const stubCase = new URLSearchParams(location.search).get("stub");
  const label = stubCase === "unnamed" ? "Stub Camera" : "Pico Virtua Display (239a:cafe)";

  // Whether the use of the camera has been allowed (the name is hidden until then)
  let allowed = false;

  // Whether the browser finds the camera
  let present = stubCase !== "none" && stubCase !== "late";
  if (stubCase === "late") {
    setTimeout(() => {
      present = true;
    }, LATE_MS);
  }
  let unplugged = false;

  function isPixelOn(x, y, frameNumber) {
    if (x === 0 || y === 0 || x === WIDTH - 1 || y === HEIGHT - 1) {
      return true;
    }
    if (y >= HEIGHT - 10) {
      const barX = frameNumber % WIDTH;
      return y >= HEIGHT - 9 && x >= barX && x < barX + 8;
    }
    if (x >= 2 && x < 18 && y >= 2 && y < 18) {
      return true;
    }
    return x >= WIDTH / 2 && x < WIDTH - 2 && y >= 2 && (x + y) % 2 === 0;
  }

  function openStream(isChosen) {
    const canvas = document.createElement("canvas");
    canvas.width = WIDTH;
    canvas.height = HEIGHT;
    const context = canvas.getContext("2d");
    const image = context.createImageData(WIDTH, HEIGHT);
    let frameNumber = 0;

    function draw() {
      for (let i = 0; i < WIDTH * HEIGHT; i++) {
        image.data.fill(isPixelOn(i % WIDTH, Math.floor(i / WIDTH), frameNumber) ? 255 : 0, i * 4, i * 4 + 3);
        image.data[i * 4 + 3] = 255;
      }
      context.putImageData(image, 0, 0);
      frameNumber++;
    }

    draw();
    const stream = canvas.captureStream(FRAME_RATE);
    const track = stream.getVideoTracks()[0];
    Object.defineProperty(track, "label", { value: label });
    const timer = setInterval(() => {
      if (track.readyState === "ended") {
        clearInterval(timer);
        return;
      }
      draw();
    }, 1000 / FRAME_RATE);

    // The page may first open any camera only to ask for the permission
    if (stubCase === "unplug" && isChosen && !unplugged) {
      unplugged = true;
      setTimeout(() => {
        present = false;
        track.stop();
        track.dispatchEvent(new Event("ended"));
        setTimeout(() => {
          present = true;
        }, REPLUG_MS);
      }, UNPLUG_MS);
    }
    return stream;
  }

  navigator.mediaDevices.enumerateDevices = async () => {
    if (!present) {
      return [];
    }
    return [{ kind: "videoinput", deviceId: allowed ? DEVICE_ID : "", groupId: "", label: allowed ? label : "" }];
  };

  navigator.mediaDevices.getUserMedia = async (constraints) => {
    if (stubCase === "denied") {
      throw new DOMException("Permission denied", "NotAllowedError");
    }
    const deviceId = constraints.video?.deviceId?.exact;
    if (!present || (deviceId !== undefined && deviceId !== DEVICE_ID)) {
      throw new DOMException("Requested device not found", "NotFoundError");
    }
    allowed = true;
    return openStream(deviceId !== undefined);
  };
})();
