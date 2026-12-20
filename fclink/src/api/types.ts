// 与 Rust 后端（src-tauri/src/lib.rs）对应的数据类型

export interface DeviceEntry {
  device_id: string;
  name: string;
  host: string;
  port: number;
  os_version: string;
  build: string;
  model: string;
  proto: number;
  too_new: boolean;
  has_token: boolean;
  online: boolean;
  manual: boolean;
}

export interface Hello {
  proto: number;
  os: string;
  os_version: string;
  build: string;
  device_id: string;
  name: string;
  model: string;
  port: number;
  paired: boolean;
}

/** 后端错误：kind = network / api / protocol / local */
export interface LinkError {
  kind: "network" | "api" | "protocol" | "local";
  message: string;
  status?: number;
  code?: string;
}

export interface PairStart {
  pair_id: string;
  expires_in: number;
}

export interface Connected {
  device_id: string;
  name: string;
  host: string;
  port: number;
  hello: Hello;
  info: DeviceInfo;
}

export type LinkState = "online" | "reconnecting" | "unauthorized" | "closed";

export interface LinkStatus {
  device_id: string;
  state: LinkState;
  message: string;
  host: string;
  port: number;
}

export interface FramePayload {
  id: number;
  w: number;
  h: number;
  locked: boolean;
  app_running: boolean;
  /** base64，每像素 1 字节，0（黑）..15（白） */
  data: string;
}

/** 协议 3.3。设备取不到的字段是 null */
export interface DeviceInfo {
  os_version: string;
  build: string;
  api: string;
  idf: string;
  partition: string | null;
  ota_slots: number | null;
  uptime_s: number | null;
  reset_reason: string | null;
  rolled_back: boolean | null;
  mem: { internal_free: number | null; internal_min: number | null; psram_free: number | null; psram_min: number | null } | null;
  battery: { valid: boolean; percent: number | null; charging: boolean | null; full: boolean | null } | null;
  card: { present: boolean; mounted: boolean; total: number | null; free: number | null; apps_bytes: number | null } | null;
  net: { ssid: string | null; rssi: number | null; ip: string | null } | null;
  time: { valid: boolean; local_unix: number | null } | null;
  screen: { w: number; h: number; locked: boolean; app: string | null } | null;
  settings: Record<string, number | null> | null;
}

export interface AppRecord {
  dir: string;
  id: string;
  name: string;
  version: string;
  runnable: boolean;
  reason: string;
  has_icon: boolean;
  bytes: number;
  /** M5（固件 0.5.0 起）：连续出错 2 次被停用 */
  disabled?: boolean;
  /** M5：连续出错次数 */
  crashes?: number;
  /** M5：数据目录 /sdcard/FangCun/data/<id>/ 是否存在 */
  has_data?: boolean;
}

export interface AppsList {
  /** 正在运行的 APP 目录名，没有时为 null（协议 §3.6 起就有，旧固件也带；§3.6.1 又写了一遍“顶层多 running”） */
  running?: string | null;
  apps: AppRecord[];
}

export interface AppPackageSummary {
  dir: string;
  name: string;
  version: string;
  files: number;
  bytes: number;
}

export interface CommitResult {
  runnable: boolean;
  reason: string;
}

export interface AppProgress {
  dir: string;
  file: string;
  index: number;
  count: number;
  sent: number;
  total: number;
  stage: "upload" | "commit";
}

export interface LogLine {
  seq: number;
  ms: number;
  level: string;
  tag: string;
  text: string;
}

export interface LogsPayload {
  lines: LogLine[];
  dropped: number;
  reset: boolean;
}

export interface ImageInfo {
  version: string;
  project_name: string;
  time: string;
  date: string;
  idf_ver: string;
  elf_sha256: string;
  hash_appended: boolean;
}

export interface FirmwareSummary {
  path: string;
  file_name: string;
  size: number;
  sha256: string;
  info: ImageInfo;
  build_id: string;
}

export type OtaStage = "check" | "confirm" | "upload" | "apply" | "reboot" | "done" | "error";

export interface OtaProgress {
  stage: OtaStage;
  sent: number;
  total: number;
  message: string;
}

export interface OtaResult {
  before_version: string;
  before_build: string;
  after_version: string;
  after_build: string;
  expected_build: string;
  /** 镜像头里的版本；升级后 os_version 应等于它 */
  expected_version: string;
  /** build 变了，并且 os_version 等于镜像里的版本 */
  changed: boolean;
}
