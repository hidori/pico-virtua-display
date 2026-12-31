// Shows the video of the device, which is a USB camera, and changes its settings

import {
  PANELS, I2C_ADDRESSES, findDevice, chooseDevice, requestReconnection, readSettings, writeSettings,
} from "./settings.js";

const unsupportedMessage = document.getElementById("unsupported");
const statusText = document.getElementById("status");
const deviceText = document.getElementById("device");
const connectButton = document.getElementById("connect");
const disconnectButton = document.getElementById("disconnect");
const fullscreenButton = document.getElementById("fullscreen");
const videoSizeSelect = document.getElementById("video-size");
const cameraChoice = document.getElementById("camera-choice");
const cameraSelect = document.getElementById("camera");
const messageText = document.getElementById("message");
const screenCanvas = document.getElementById("screen");
const panelSelect = document.getElementById("panel");
const i2cAddressSelect = document.getElementById("i2c-address");
const chooseButton = document.getElementById("choose");
const saveButton = document.getElementById("save");
const settingsMessageText = document.getElementById("settings-message");
const diagnosticsText = document.getElementById("diagnostics");

// Name of the camera of the firmware (see SPEC.md). The browser may add the VID and the PID to it
const CAMERA_NAME = "Pico UVC Display";

// The VID and the PID in the label. They find the camera even if the OS still shows the name of an older firmware
const CAMERA_ID = "(239a:cafe)";

const DIAGNOSTICS_INTERVAL_MS = 1000;

// After the camera is plugged in, Chrome on Windows takes about 5 seconds to list it, so the page keeps looking for it
const SEARCH_INTERVAL_MS = 1000;

// Chrome on Windows may ignore a camera that comes back within 4 seconds. The settings HID is found even then, so when the
// camera is not found for this time after the HID, make the device disconnect for longer, up to some times
const CAMERA_TIMEOUT_MS = 8000;
const MAX_RECONNECTIONS = 3;

// Time in which the device disconnects after it is told to
const DISCONNECTION_MS = 2000;

// The device takes the video as stopped some time after the page closes it, and refuses to reconnect until then
const BUSY_TIMEOUT_MS = 4000;
const BUSY_RETRY_MS = 500;

// Frame sizes of the firmware (see SPEC.md): the panel enlarged by the scales, then the common sizes
const VIDEO_SCALES = [2, 4, 8];
const COMMON_VIDEO_SIZES = [["VGA", 640, 480], ["SVGA", 800, 600], ["XGA", 1024, 768], ["HD", 1280, 720], ["フル HD", 1920, 1080]];
const DEFAULT_VIDEO_SIZE = "8";
const VIDEO_SIZE_KEY = "videoSize";
const DEFAULT_FRAME_RATE = 30;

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

// Whether the video is that of the device, not of another camera that the user has chosen
let showsDevice = false;

// Times that the device was made to reconnect by the last search
let reconnections = 0;

// Settings of the device (null while they are unknown), and whether they are being changed
let settings = null;
let isSaving = false;

// Whether the use of the device is known to have been allowed
let isAllowed = false;

// Whether the browser is asking the user to allow the use of the device
let isChoosing = false;

// Frames drawn since the last measurement, and the measured rate (null before the first measurement)
let frameCount = 0;
let measuredAtMs = 0;
let framesPerSecond = null;

function showMessage(text, isError = false) {
  messageText.textContent = text;
  messageText.classList.toggle("error", isError);
}

function showSettingsMessage(text, isError = false) {
  settingsMessageText.textContent = text;
  settingsMessageText.classList.toggle("error", isError);
}

function sleep(ms) {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

function formatPanel([width, height]) {
  return `${width} x ${height}`;
}

function formatAddress(address) {
  return `0x${address.toString(16).toUpperCase()}`;
}

function isDeviceCamera(camera) {
  return camera.label.includes(CAMERA_NAME) || camera.label.includes(CAMERA_ID);
}

function updateDiagnostics() {
  const track = stream?.getVideoTracks()[0];
  const trackSettings = track?.getSettings();
  const lines = [
    `カメラ: ${track?.label ?? "未接続"}`,
    `受信している映像: ${video.videoWidth} x ${video.videoHeight}`,
    `実測フレームレート: ${framesPerSecond === null ? "未測定" : `${framesPerSecond.toFixed(1)} fps`}`,
    `ブラウザの設定値: ${trackSettings ? `${trackSettings.width} x ${trackSettings.height}, ${trackSettings.frameRate} fps` : "なし"}`,
    `見つかったカメラ: ${cameras.map((camera) => camera.label).join(" / ") || "なし"}`,
    `設定: ${settings ? `${formatPanel(PANELS[settings.panel])}, ${formatAddress(settings.i2cAddress)}` : "不明"}`,
    `USB のつなぎ直し: ${reconnections} 回`,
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
  connectButton.disabled = connected || searching || isChoosing || isSaving;
  disconnectButton.disabled = isSaving || (!connected && !searching);
  fullscreenButton.disabled = !connected;
  videoSizeSelect.disabled = searching || isSaving || (connected && !showsDevice);
  panelSelect.disabled = settings === null || isSaving;
  i2cAddressSelect.disabled = settings === null || isSaving;
  saveButton.disabled = settings === null || isSaving;
  saveButton.hidden = !isAllowed;
  chooseButton.disabled = isChoosing;
  chooseButton.hidden = isAllowed || !navigator.hid;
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

// Open the camera. size: [width, height] of the frames, or null for any size
function openVideo(deviceId, size) {
  const video = { deviceId: { exact: deviceId } };
  if (size !== null) {
    video.width = { exact: size[0] };
    video.height = { exact: size[1] };
    video.frameRate = { ideal: DEFAULT_FRAME_RATE };
    // Without this, the browser may make the size from another size
    video.resizeMode = { exact: "none" };
  }
  return navigator.mediaDevices.getUserMedia({ video });
}

// Open the video with the size if the camera has it (null otherwise)
async function tryOpenVideo(deviceId, size) {
  try {
    return await openVideo(deviceId, size);
  } catch (error) {
    if (error.name === "OverconstrainedError") {
      return null;
    }
    throw error;
  }
}

// Find the panel from the frame sizes of the camera, when the settings cannot be read (null if it is unknown)
async function detectPanel(deviceId) {
  const scale = VIDEO_SCALES.at(-1);
  for (const panel of PANELS) {
    const opened = await tryOpenVideo(deviceId, panel.map((length) => length * scale));
    if (opened) {
      opened.getTracks().forEach((track) => track.stop());
      return panel;
    }
  }
  return null;
}

// Open the video of the device with the chosen size
async function openDeviceVideo(deviceId) {
  let size = null;
  if (videoSizeSelect.value.includes("x")) {
    size = videoSizeSelect.value.split("x").map(Number);
  } else {
    const panel = settings ? PANELS[settings.panel] : await detectPanel(deviceId);
    size = panel?.map((length) => length * Number(videoSizeSelect.value)) ?? null;
  }
  // A camera with other sizes, such as that of an old firmware, can still be shown
  return await tryOpenVideo(deviceId, size) ?? openVideo(deviceId, null);
}

// Open the camera for the search, unless the search is canceled while the browser is opening it
async function openCamera(camera, currentSearch) {
  const isDevice = isDeviceCamera(camera);
  const opened = await (isDevice ? openDeviceVideo(camera.deviceId) : openVideo(camera.deviceId, null));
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
    startSearch({ isTarget: (found) => found.label === track.label, isForDevice: isDevice, notFoundText: text });
  });
  stream = opened;
  showsDevice = isDevice;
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

// Make the device reconnect if its settings HID has been found for long but its camera has not
async function reconnectIfNeeded(currentSearch) {
  const device = await findDevice();
  if (search !== currentSearch) {
    return;
  }
  if (device === null) {
    currentSearch.deviceFoundMs = null;
    return;
  }
  currentSearch.deviceFoundMs ??= performance.now();
  if (performance.now() - currentSearch.deviceFoundMs < CAMERA_TIMEOUT_MS || reconnections >= MAX_RECONNECTIONS) {
    return;
  }
  currentSearch.deviceFoundMs = null;
  const response = await requestReconnection(device);
  if (response.isOk) {
    reconnections++;
    showMessage("ボードは見つかりましたが、カメラが見つからないので、USB をつなぎ直しています。", true);
    updateDiagnostics();
    await sleep(DISCONNECTION_MS);
  }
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
      await openCamera(camera, currentSearch);
      return search === currentSearch;
    }
    if (cameras.length > 0 && currentSearch.offersChoice) {
      showCameraChoice();
      showMessage(`「${CAMERA_NAME}」という名前のカメラが見つかりません。見つかると、自動で映ります。ほかのカメラを使うときは、選んでください。`, true);
    } else {
      cameraChoice.hidden = true;
      showMessage(currentSearch.notFoundText, true);
    }
    if (currentSearch.isForDevice && !cameras.some(isDeviceCamera)) {
      await reconnectIfNeeded(currentSearch);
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

// Look for a camera until it is opened or the search is canceled
//   isTarget: whether a camera is the one to open    isForDevice: whether it is that of the device
//   notFoundText: message while it is not found      offersChoice: whether to offer the other cameras
async function startSearch({ isTarget, isForDevice, notFoundText, offersChoice = false }) {
  const currentSearch = { isTarget, isForDevice, notFoundText, offersChoice, deviceFoundMs: null };
  search = currentSearch;
  reconnections = 0;
  lastError = "";
  updateControls();
  while (await lookForCamera(currentSearch)) {
    updateControls();
    await sleep(SEARCH_INTERVAL_MS);
    if (search !== currentSearch) {
      return;
    }
  }
  updateControls();
}

function searchDevice(offersChoice) {
  return startSearch({
    isTarget: isDeviceCamera,
    isForDevice: true,
    notFoundText: "カメラが見つかりません。USB の接続を確かめてください。見つかると、自動で映ります。",
    offersChoice,
  });
}

function updateVideoSizeOptions() {
  const chosen = videoSizeSelect.value || localStorage.getItem(VIDEO_SIZE_KEY);
  const panel = settings ? PANELS[settings.panel] : null;
  videoSizeSelect.replaceChildren(
    ...VIDEO_SCALES.map((scale) => new Option(
      panel ? `${scale} 倍（${formatPanel(panel.map((length) => length * scale))}）` : `${scale} 倍`, scale)),
    ...COMMON_VIDEO_SIZES.map(([name, width, height]) => new Option(`${name}（${formatPanel([width, height])}）`, `${width}x${height}`)),
  );
  videoSizeSelect.value = chosen;
  if (videoSizeSelect.selectedIndex < 0) {
    videoSizeSelect.value = DEFAULT_VIDEO_SIZE;
  }
}

function setSettings(newSettings) {
  settings = newSettings;
  if (settings) {
    panelSelect.value = settings.panel;
    i2cAddressSelect.value = settings.i2cAddress;
  }
  updateVideoSizeOptions();
  updateControls();
}

// Read the settings of the device if it is connected and allowed
async function loadSettings() {
  try {
    const device = await findDevice();
    if (device === null) {
      setSettings(null);
      showSettingsMessage(isAllowed ? "ボードがつながっていません。つなぐと、設定を変えられます。"
        : `設定を変えるには、ボードを USB でつなぎ、「ボードを選択」を押して「${CAMERA_NAME}」を選んでください。`);
      return;
    }
    isAllowed = true;
    const loaded = await readSettings(device);
    if (!(loaded.panel in PANELS) || !I2C_ADDRESSES.includes(loaded.i2cAddress)) {
      throw new Error("このページが対応していない設定です");
    }
    setSettings(loaded);
    showSettingsMessage("");
  } catch (error) {
    setSettings(null);
    showSettingsMessage(`設定を読み出せませんでした（${error.name}: ${error.message}）。`, true);
  }
}

// Save the settings. The device refuses to change the panel while the video is received, so close it first
async function saveSettings() {
  const changed = { panel: Number(panelSelect.value), i2cAddress: Number(i2cAddressSelect.value) };
  const changesPanel = changed.panel !== settings.panel;
  const resumes = changesPanel && ((stream !== null && showsDevice) || search !== null);
  isSaving = true;
  if (resumes) {
    search = null;
    closeStream();
    showMessage("");
  }
  showSettingsMessage("保存しています。");
  updateControls();
  try {
    const device = await findDevice();
    if (device === null) {
      throw new Error("ボードが見つかりません");
    }
    const startedMs = performance.now();
    let response = await writeSettings(device, changed);
    while (response.isBusy && performance.now() - startedMs < BUSY_TIMEOUT_MS) {
      await sleep(BUSY_RETRY_MS);
      response = await writeSettings(device, changed);
    }
    if (response.isBusy) {
      showSettingsMessage("ほかのアプリが映像を使っているので、表示サイズを変えられません。アプリを閉じてから、保存し直してください。", true);
    } else if (!response.isOk) {
      throw new Error("ボードが設定を受け付けませんでした");
    } else {
      setSettings(changed);
      showSettingsMessage(changesPanel
        ? "保存しました。ボードが USB をつなぎ直しています。10 秒ほどかかります。" : "保存しました。");
      if (changesPanel) {
        await sleep(DISCONNECTION_MS);
      }
    }
  } catch (error) {
    showSettingsMessage(`保存できませんでした（${error.name}: ${error.message}）。`, true);
  }
  isSaving = false;
  if (resumes) {
    searchDevice(false);
  } else {
    updateControls();
  }
}

// Ask the user to allow the use of the settings HID. Once is enough, also after the device is connected again
async function allowDevice() {
  isChoosing = true;
  updateControls();
  try {
    if (navigator.hid && !isAllowed && await findDevice() === null) {
      await chooseDevice();
      await loadSettings();
    }
  } catch (error) {
    showSettingsMessage(`ボードを選択できませんでした（${error.name}: ${error.message}）。`, true);
  }
  isChoosing = false;
  updateControls();
}

connectButton.addEventListener("click", async () => {
  // The video can be shown without the settings
  await allowDevice();
  searchDevice(true);
});

chooseButton.addEventListener("click", allowDevice);

fullscreenButton.addEventListener("click", () => screenCanvas.requestFullscreen());

videoSizeSelect.addEventListener("change", () => {
  localStorage.setItem(VIDEO_SIZE_KEY, videoSizeSelect.value);
  if (stream !== null) {
    closeStream();
    searchDevice(false);
  }
});

saveButton.addEventListener("click", saveSettings);

navigator.hid?.addEventListener("connect", loadSettings);
navigator.hid?.addEventListener("disconnect", () => {
  // While saving, the device disconnects by itself
  if (!isSaving) {
    loadSettings();
  }
});

cameraSelect.addEventListener("change", () => {
  const deviceId = cameraSelect.value;
  if (deviceId !== "") {
    startSearch({
      isTarget: (camera) => camera.deviceId === deviceId,
      isForDevice: false,
      notFoundText: "選んだカメラが見つかりません。見つかると、自動で映ります。",
    });
  }
});

disconnectButton.addEventListener("click", () => {
  search = null;
  closeStream();
  cameraChoice.hidden = true;
  showMessage("");
  updateControls();
});

panelSelect.replaceChildren(...PANELS.map((panel, i) => new Option(formatPanel(panel), i)));
i2cAddressSelect.replaceChildren(...I2C_ADDRESSES.map((address) => new Option(formatAddress(address), address)));
updateVideoSizeOptions();
updateControls();
loadSettings();
if (navigator.mediaDevices && "requestVideoFrameCallback" in video) {
  setInterval(measureFrameRate, DIAGNOSTICS_INTERVAL_MS);
} else {
  unsupportedMessage.hidden = false;
  connectButton.disabled = true;
}
