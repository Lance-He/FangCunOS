import { useEffect } from "react";
import { api, errText } from "../api/picolink";
import type { Connected } from "../api/types";
import { useInfo } from "../hooks/useInfo";
import { AppsTab } from "./tabs/AppsTab";
import { FirmwareTab } from "./tabs/FirmwareTab";
import { LogsTab } from "./tabs/LogsTab";
import { OverviewTab } from "./tabs/OverviewTab";
import type { IconName } from "./ui/Icon";
import { useDialog } from "./ui/Pixel";

export const TABS: { id: string; label: string; icon: IconName }[] = [
  { id: "overview", label: "概览", icon: "device" },
  { id: "apps", label: "应用", icon: "app" },
  { id: "logs", label: "日志", icon: "log" },
  { id: "firmware", label: "固件", icon: "chip" },
];

interface Props {
  conn: Connected;
  tab: string;
  /** 把设备当前的系统版本报给状态行 */
  onVersion: (v: string) => void;
}

/** 连上设备后面板里的内容：四个页面。镜像和按键在机身里（ScreenMirror） */
export function MainView({ conn, tab, onVersion }: Props) {
  const info = useInfo(conn.info);
  const dialog = useDialog();
  const version = info.info?.os_version ?? conn.hello.os_version;
  useEffect(() => onVersion(version), [version, onVersion]);

  const reboot = async () => {
    if (!(await dialog.confirm({ title: "重启设备", text: "确定重启设备？正在运行的 APP 会被关闭。", ok: "重启", danger: true }))) return;
    try {
      await api.reboot();
    } catch (e) {
      await dialog.alert("重启失败", errText(e));
    }
  };

  return (
    <>
      {/* 日志页始终挂载，切走时也继续收集 */}
      <div className="tab-body tab-body-logs" style={{ display: tab === "logs" ? "flex" : "none" }}>
        <LogsTab />
      </div>
      {tab !== "logs" && (
        <div className="tab-body">
          {tab === "overview" && <OverviewTab info={info.info} error={info.error} onReboot={reboot} />}
          {tab === "apps" && <AppsTab />}
          {tab === "firmware" && <FirmwareTab currentVersion={version} currentBuild={info.info?.build ?? conn.hello.build} />}
        </div>
      )}
    </>
  );
}
