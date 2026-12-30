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

const screenContext = screenCanvas.getContext("2d");

// The video is drawn on the canvas, which enlarges it without blurring the pixels
const video = document.createElement("video");
video.muted = true;
video.playsInline = true;

// Video being shown (null while not connected), and the cameras found by the last connection
let stream = null;
let cameras = [];
let lastError = "";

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
  statusText.textContent = connected ? "接続中" : "未接続";
  statusText.classList.toggle("connected", connected);
  deviceText.textContent = connected ? stream.getVideoTracks()[0].label : "";
  connectButton.disabled = connected;
  disconnectButton.disabled = !connected;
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

async function openCamera(deviceId) {
  closeStream();
  const opened = await navigator.mediaDevices.getUserMedia({ video: { deviceId: { exact: deviceId } } });
  opened.getVideoTracks()[0].addEventListener("ended", () => {
    if (stream !== opened) {
      return;
    }
    closeStream();
    updateControls();
    showMessage("カメラが切断されました。", true);
  });
  stream = opened;
  frameCount = 0;
  measuredAtMs = performance.now();
  video.srcObject = opened;
  drawFrames(opened);
  await video.play();
  showMessage("");
}

function showCameraChoice() {
  cameraSelect.replaceChildren(
    new Option("選択してください", ""),
    ...cameras.map((camera) => new Option(camera.label, camera.deviceId)),
  );
  cameraChoice.hidden = false;
}

// Run an operation of a button, showing its error
async function run(operation) {
  connectButton.disabled = true;
  lastError = "";
  try {
    await operation();
  } catch (error) {
    closeStream();
    lastError = `${error.name}: ${error.message}`;
    showMessage(`カメラを開けませんでした（${lastError}）。`, true);
  }
  updateControls();
}

connectButton.addEventListener("click", () => run(async () => {
  cameraChoice.hidden = true;
  await findCameras();
  const camera = cameras.find((found) => found.label.includes(CAMERA_NAME));
  if (camera) {
    await openCamera(camera.deviceId);
  } else if (cameras.length > 0) {
    showCameraChoice();
    showMessage(`「${CAMERA_NAME}」という名前のカメラが見つかりません。使うカメラを選んでください。`, true);
  } else {
    showMessage("カメラが見つかりません。USB の接続を確かめてください。", true);
  }
}));

cameraSelect.addEventListener("change", () => {
  if (cameraSelect.value !== "") {
    run(() => openCamera(cameraSelect.value));
  }
});

disconnectButton.addEventListener("click", () => {
  closeStream();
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
