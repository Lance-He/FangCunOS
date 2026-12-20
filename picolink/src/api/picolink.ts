// 后端命令和事件的薄封装。界面组件不直接调用 invoke/listen。
import { invoke } from "@tauri-apps/api/core";
import { listen, type UnlistenFn } from "@tauri-apps/api/event";
import { open, save } from "@tauri-apps/plugin-dialog";
import type {
  AppPackageSummary,
  AppProgress,
  AppsList,
  CommitResult,
  Connected,
  DeviceEntry,
  DeviceInfo,
  FirmwareSummary,
  FramePayload,
  LinkError,
  LinkStatus,
  LogsPayload,
  OtaProgress,
  OtaResult,
  PairStart,
} from "./types";

export const api = {
  listDevices: () => invoke<DeviceEntry[]>("list_devices"),
  setScanning: (on: boolean) => invoke<void>("set_scanning", { on }),
  hostName: () => invoke<string>("local_host_name"),
  addManual: (addr: string) => invoke<DeviceEntry>("add_manual", { addr }),
  pairStart: (deviceId: string) => invoke<PairStart>("pair_start", { deviceId }),
  pairFinish: (deviceId: string, pairId: string, code: string) =>
    invoke<void>("pair_finish", { deviceId, pairId, code }),
  forget: (deviceId: string) => invoke<boolean>("forget_device", { deviceId }),
  connect: (deviceId: string) => invoke<Connected>("connect", { deviceId }),
  disconnect: () => invoke<void>("disconnect"),
  info: () => invoke<DeviceInfo>("get_info"),
  key: (key: "left" | "middle" | "right", long: boolean) => invoke<void>("send_key", { key, long }),
  tap: (x: number, y: number) => invoke<void>("send_tap", { x, y }),
  reboot: () => invoke<void>("reboot_device"),
  apps: () => invoke<AppsList>("list_apps"),
  appIcon: (dir: string) => invoke<string | null>("app_icon", { dir }),
  inspectApp: (path: string) => invoke<AppPackageSummary>("inspect_app", { path }),
  installApp: (path: string) => invoke<CommitResult>("install_app", { path }),
  uninstallApp: (dir: string, withData: boolean) => invoke<void>("uninstall_app", { dir, withData }),
  launchApp: (dir: string) => invoke<void>("launch_app", { dir }),
  /** 返回是否真的停了一个 APP */
  stopApp: () => invoke<boolean>("stop_app"),
  enableApp: (dir: string) => invoke<void>("enable_app", { dir }),
  eventsLog: (old: boolean) => invoke<string>("events_log", { old }),
  saveText: (path: string, text: string) => invoke<void>("save_text_file", { path, text }),
  inspectFirmware: (path: string) => invoke<FirmwareSummary>("inspect_firmware", { path }),
  otaRun: (path: string) => invoke<OtaResult>("ota_run", { path }),
};

export const events = {
  devices: (cb: (d: DeviceEntry[]) => void) => listen<DeviceEntry[]>("devices", (e) => cb(e.payload)),
  link: (cb: (s: LinkStatus) => void) => listen<LinkStatus>("link", (e) => cb(e.payload)),
  frame: (cb: (f: FramePayload) => void) => listen<FramePayload>("frame", (e) => cb(e.payload)),
  frameError: (cb: (m: string) => void) => listen<string>("frame-error", (e) => cb(e.payload)),
  logs: (cb: (l: LogsPayload) => void) => listen<LogsPayload>("logs", (e) => cb(e.payload)),
  appProgress: (cb: (p: AppProgress) => void) => listen<AppProgress>("app-progress", (e) => cb(e.payload)),
  otaProgress: (cb: (p: OtaProgress) => void) => listen<OtaProgress>("ota-progress", (e) => cb(e.payload)),
};

export type { UnlistenFn };

/** 文件对话框 */
export const dialogs = {
  pickFolder: async (title: string) => {
    const r = await open({ directory: true, multiple: false, title });
    return typeof r === "string" ? r : null;
  },
  pickFile: async (title: string, name: string, extensions: string[]) => {
    const r = await open({ directory: false, multiple: false, title, filters: [{ name, extensions }] });
    return typeof r === "string" ? r : null;
  },
  saveFile: async (title: string, defaultPath: string) => {
    const r = await save({ title, defaultPath, filters: [{ name: "文本", extensions: ["txt", "log"] }] });
    return r ?? null;
  },
};

/** 把后端抛出的任何东西变成一句中文 */
export function errText(e: unknown): string {
  if (e && typeof e === "object" && "message" in e) return String((e as LinkError).message);
  if (typeof e === "string") return e;
  return "未知错误";
}

export function errCode(e: unknown): string | undefined {
  if (e && typeof e === "object" && "code" in e) return (e as LinkError).code;
  return undefined;
}

/** 字节数显示 */
export function fmtBytes(n: number | null | undefined): string {
  if (n == null) return "—";
  if (n < 1024) return `${n} B`;
  if (n < 1024 * 1024) return `${(n / 1024).toFixed(1)} KB`;
  if (n < 1024 * 1024 * 1024) return `${(n / 1024 / 1024).toFixed(2)} MB`;
  return `${(n / 1024 / 1024 / 1024).toFixed(2)} GB`;
}

export function fmtDuration(s: number | null | undefined): string {
  if (s == null) return "—";
  const d = Math.floor(s / 86400);
  const h = Math.floor((s % 86400) / 3600);
  const m = Math.floor((s % 3600) / 60);
  return d > 0 ? `${d} 天 ${h} 小时` : h > 0 ? `${h} 小时 ${m} 分` : `${m} 分 ${s % 60} 秒`;
}
