// Shows the video of the device, which is a USB camera

const unsupportedMessage = document.getElementById("unsupported");
const statusText = document.getElementById("status");
const deviceText = document.getElementById("device");
const connectButton = document.getElementById("connect");
const disconnectButton = document.getElementById("disconnect");
const cameraChoice = document.getElementById("camera-choice");
const cameraSelect = document.getElementById("camera");
const messageText = document.getElementById("message");
const screenCanvas = document.getElementById("screen");
const diagnosticsText = document.getElementById("diagnostics");

// Name of the camera of the firmware (see SPEC.md). The browser may add the VID and the PID to it
const CAMERA_NAME = "Pico Virtua Display";

const DIAGNOSTICS_INTERVAL_MS = 1000;

// After the camera is plugged in, Chrome on Windows takes about 5 seconds to list it, so the page keeps looking for it
const SEARCH_INTERVAL_MS = 1000;

const screenContext = screenCanvas.getContext("2d");

// The video is drawn on the canvas, which enlarges it without blurring the pixels
const video = document.createElement("video");
video.muted = true;
video.playsInline = true;

// Video being shown (null while not connected), and the cameras found by the last search
let stream = null;
let cameras = [];
let lastError = "";

// Search for the camera (null while not searching). It is canceled by setting another value
let search = null;

// Frames drawn since the last measurement, and the measured rate (null before the first measurement)
let frameCount = 0;
let measuredAtMs = 0;
let framesPerSecond = null;

function showMessage(text, isError = false) {
  messageText.textContent = text;
  messageText.classList.toggle("error", isError);
}

function updateDiagnostics() {
  const track = stream?.getVideoTracks()[0];
  const settings = track?.getSettings();
  const lines = [
    `カメラ: ${track?.label ?? "未接続"}`,
    `受信している映像: ${video.videoWidth} x ${video.videoHeight}`,
    `実測フレームレート: ${framesPerSecond === null ? "未測定" : `${framesPerSecond.toFixed(1)} fps`}`,
    `ブラウザの設定値: ${settings ? `${settings.width} x ${settings.height}, ${settings.frameRate} fps` : "なし"}`,
    `見つかったカメラ: ${cameras.map((camera) => camera.label).join(" / ") || "なし"}`,
    `エラー: ${lastError || "なし"}`,
    `ブラウザ: ${navigator.userAgent}`,
  ];
  diagnosticsText.textContent = lines.join("\n");
}

function updateControls() {
  const connected = stream !== null;
  const searching = search !== null;
  statusText.textContent = connected ? "接続中" : searching ? "カメラを探しています" : "未接続";
  statusText.classList.toggle("connected", connected);
  deviceText.textContent = connected ? stream.getVideoTracks()[0].label : "";
  connectButton.disabled = connected || searching;
  disconnectButton.disabled = !connected && !searching;
  screenCanvas.hidden = !connected;
  updateDiagnostics();
}

// Draw each frame of the stream until the stream is closed
function drawFrames(shownStream) {
  video.requestVideoFrameCallback(() => {
    if (stream !== shownStream) {
      return;
    }
    if (screenCanvas.width !== video.videoWidth || screenCanvas.height !== video.videoHeight) {
      screenCanvas.width = video.videoWidth;
      screenCanvas.height = video.videoHeight;
    }
    screenContext.drawImage(video, 0, 0);
    frameCount++;
    drawFrames(shownStream);
  });
}

function measureFrameRate() {
  if (stream === null) {
    return;
  }
  const nowMs = performance.now();
  framesPerSecond = (frameCount * 1000) / (nowMs - measuredAtMs);
  frameCount = 0;
  measuredAtMs = nowMs;
  updateDiagnostics();
}

function closeStream() {
  stream?.getTracks().forEach((track) => track.stop());
  stream = null;
  video.srcObject = null;
  framesPerSecond = null;
}

async function listCameras() {
  const devices = await navigator.mediaDevices.enumerateDevices();
  return devices.filter((device) => device.kind === "videoinput");
}

// Find the cameras. Their names are hidden until the use of a camera is allowed, so ask for it first if needed
async function findCameras() {
  cameras = await listCameras();
  if (cameras.length > 0 && cameras.every((camera) => camera.label === "")) {
    const anyStream = await navigator.mediaDevices.getUserMedia({ video: true });
    anyStream.getTracks().forEach((track) => track.stop());
    cameras = await listCameras();
  }
}

// Open the camera for the search, unless the search is canceled while the browser is opening it
async function openCamera(deviceId, currentSearch) {
  const opened = await navigator.mediaDevices.getUserMedia({ video: { deviceId: { exact: deviceId } } });
  if (search !== currentSearch) {
    opened.getTracks().forEach((track) => track.stop());
    return;
  }
  const track = opened.getVideoTracks()[0];
  track.addEventListener("ended", () => {
    if (stream !== opened) {
      return;
    }
    closeStream();
    const text = "カメラが切断されました。つなぎ直すと、自動で映ります。";
    showMessage(text, true);
    startSearch((camera) => camera.label === track.label, text);
  });
  stream = opened;
  search = null;
  frameCount = 0;
  measuredAtMs = performance.now();
  video.srcObject = opened;
  drawFrames(opened);
  lastError = "";
  video.play().catch((error) => {
    // Playing is interrupted when the stream is closed right after it is opened
    if (stream === opened) {
      lastError = `${error.name}: ${error.message}`;
    }
  });
  cameraChoice.hidden = true;
  showMessage("");
}

// Let the user choose a camera, keeping the choice being made while the cameras are the same
function showCameraChoice() {
  const shownIds = [...cameraSelect.options].slice(1).map((option) => option.value);
  if (cameraChoice.hidden || shownIds.join() !== cameras.map((camera) => camera.deviceId).join()) {
    cameraSelect.replaceChildren(
      new Option("選択してください", ""),
      ...cameras.map((camera) => new Option(camera.label, camera.deviceId)),
    );
  }
  cameraChoice.hidden = false;
}

// Look for the camera once. Returns whether to look for it again
async function lookForCamera(currentSearch) {
  try {
    await findCameras();
    if (search !== currentSearch) {
      return false;
    }
    const camera = cameras.find(currentSearch.isTarget);
    if (camera) {
      await openCamera(camera.deviceId, currentSearch);
    } else if (cameras.length > 0 && currentSearch.offersChoice) {
      showCameraChoice();
      showMessage(`「${CAMERA_NAME}」という名前のカメラが見つかりません。見つかると、自動で映ります。ほかのカメラを使うときは、選んでください。`, true);
    } else {
      cameraChoice.hidden = true;
      showMessage(currentSearch.notFoundText, true);
    }
  } catch (error) {
    if (search !== currentSearch) {
      return false;
    }
    lastError = `${error.name}: ${error.message}`;
    if (error.name === "NotAllowedError") {
      search = null;
      showMessage(`カメラの使用が許可されていません（${lastError}）。`, true);
    } else {
      // The camera may be starting up, or another application may be using it
      showMessage(`カメラを開けませんでした（${lastError}）。開けるまで試し直します。`, true);
    }
  }
  return search === currentSearch;
}

// Look for the camera until it is opened or the search is canceled, offering the other cameras if asked to
async function startSearch(isTarget, notFoundText, offersChoice = false) {
  const currentSearch = { isTarget, notFoundText, offersChoice };
  search = currentSearch;
  lastError = "";
  updateControls();
  while (await lookForCamera(currentSearch)) {
    updateControls();
    await new Promise((resolve) => setTimeout(resolve, SEARCH_INTERVAL_MS));
    if (search !== currentSearch) {
      return;
    }
  }
  updateControls();
}

connectButton.addEventListener("click", () => startSearch(
  (camera) => camera.label.includes(CAMERA_NAME),
  "カメラが見つかりません。USB の接続を確かめてください。見つかると、自動で映ります。",
  true,
));

cameraSelect.addEventListener("change", () => {
  const deviceId = cameraSelect.value;
  if (deviceId !== "") {
    startSearch((camera) => camera.deviceId === deviceId, "選んだカメラが見つかりません。見つかると、自動で映ります。");
  }
});

disconnectButton.addEventListener("click", () => {
  search = null;
  closeStream();
  cameraChoice.hidden = true;
  showMessage("");
  updateControls();
});

updateControls();
if (navigator.mediaDevices && "requestVideoFrameCallback" in video) {
  setInterval(measureFrameRate, DIAGNOSTICS_INTERVAL_MS);
} else {
  unsupportedMessage.hidden = false;
  connectButton.disabled = true;
}
