import { useCallback, useEffect, useState } from "react";
import { api, dialogs, errText, events } from "../api/fclink";
import { beginBusy } from "../session/idle";
import type { FirmwareSummary, OtaProgress, OtaResult } from "../api/types";

/** 固件升级：选 bin → 显示版本和大小 → 设备上确认 → 上传 → apply → 等重启 → 核对版本 */
export function useFirmware() {
  const [fw, setFw] = useState<FirmwareSummary | null>(null);
  const [progress, setProgress] = useState<OtaProgress | null>(null);
  const [result, setResult] = useState<OtaResult | null>(null);
  const [error, setError] = useState<string | null>(null);
  const [running, setRunning] = useState(false);

  useEffect(() => {
    const un = events.otaProgress(setProgress);
    return () => {
      un.then((f) => f());
    };
  }, []);

  const choose = useCallback(async () => {
    setError(null);
    setResult(null);
    setProgress(null);
    const path = await dialogs.pickFile("选择 FangCunOS 固件", "固件镜像", ["bin"]);
    if (!path) return;
    try {
      setFw(await api.inspectFirmware(path));
    } catch (e) {
      setFw(null);
      setError(errText(e));
    }
  }, []);

  const start = useCallback(async () => {
    if (!fw) return;
    setRunning(true);
    setError(null);
    setResult(null);
    const endBusy = beginBusy(); // 升级期间不算空闲
    try {
      setResult(await api.otaRun(fw.path));
    } catch (e) {
      setError(errText(e));
    } finally {
      endBusy();
      setRunning(false);
    }
  }, [fw]);

  return { fw, progress, result, error, running, choose, start };
}
