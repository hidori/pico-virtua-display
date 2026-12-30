// Settings HID of the device (see SPEC.md)

const FILTER = { vendorId: 0x239a, productId: 0xcafe, usagePage: 0xff00, usage: 0x01 };
const REPORT_ID = 2;
const REPORT_SIZE = 63;
const RESPONSE_TIMEOUT_MS = 2000;

const RECONNECT = 0x01;
const GET_SETTINGS = 0x02;
const SET_SETTINGS = 0x03;

const OK = 0x00;
const BUSY = 0x03;

// Sizes of the panels, in the order of the setting
export const PANELS = [[128, 64], [128, 32], [96, 16], [72, 40], [64, 48], [64, 32]];

export const I2C_ADDRESSES = [0x3c, 0x3d];

function isSettingsDevice(device) {
  return device.vendorId === FILTER.vendorId && device.productId === FILTER.productId
    && device.collections.some((collection) => collection.usagePage === FILTER.usagePage && collection.usage === FILTER.usage);
}

// The connected device, if its use has been allowed (null otherwise)
export async function findDevice() {
  return (await navigator.hid?.getDevices())?.find(isSettingsDevice) ?? null;
}

// Ask the user to allow the use of the device. Call it when the user operates the page
export async function chooseDevice() {
  await navigator.hid.requestDevice({ filters: [FILTER] });
}

// Send a request and wait for its response: { isOk, isBusy, settings }
async function request(device, command, data = []) {
  if (!device.opened) {
    await device.open();
  }
  let onReport;
  let timer;
  const response = new Promise((resolve, reject) => {
    onReport = (event) => {
      if (event.reportId === REPORT_ID && event.data.getUint8(0) === command) {
        resolve(event.data);
      }
    };
    device.addEventListener("inputreport", onReport);
    timer = setTimeout(() => reject(new Error("ボードから応答がありません")), RESPONSE_TIMEOUT_MS);
  });
  try {
    const report = new Uint8Array(REPORT_SIZE);
    report.set([command, ...data]);
    const [received] = await Promise.all([response, device.sendReport(REPORT_ID, report)]);
    const result = received.getUint8(1);
    return {
      isOk: result === OK,
      isBusy: result === BUSY,
      settings: { panel: received.getUint8(2), i2cAddress: received.getUint8(3) },
    };
  } finally {
    clearTimeout(timer);
    device.removeEventListener("inputreport", onReport);
  }
}

// Ask the device to disconnect USB for a while and connect it again. It refuses while an application receives the video
export function requestReconnection(device) {
  return request(device, RECONNECT);
}

export async function readSettings(device) {
  const response = await request(device, GET_SETTINGS);
  if (!response.isOk) {
    throw new Error("設定を読み出せませんでした");
  }
  return response.settings;
}

// Save the settings in the device. When the panel changes, it reconnects as above
export function writeSettings(device, settings) {
  return request(device, SET_SETTINGS, [settings.panel, settings.i2cAddress]);
}
