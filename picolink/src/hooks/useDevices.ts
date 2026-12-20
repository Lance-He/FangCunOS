import { useCallback, useEffect, useState } from "react";
import { api, errText, events } from "../api/picolink";
import type { DeviceEntry } from "../api/types";

/** 设备列表：后端每 2 秒广播扫描一次，并推送 devices 事件 */
export function useDevices(scanning: boolean) {
  const [devices, setDevices] = useState<DeviceEntry[]>([]);
  const [manualError, setManualError] = useState<string | null>(null);
  const [adding, setAdding] = useState(false);

  useEffect(() => {
    let alive = true;
    api.listDevices().then((d) => alive && setDevices(d)).catch(() => {});
    const un = events.devices((d) => setDevices(d));
    return () => {
      alive = false;
      un.then((f) => f());
    };
  }, []);

  useEffect(() => {
    api.setScanning(scanning).catch(() => {});
  }, [scanning]);

  const addManual = useCallback(async (addr: string) => {
    setAdding(true);
    setManualError(null);
    try {
      return await api.addManual(addr);
    } catch (e) {
      setManualError(errText(e));
      return null;
    } finally {
      setAdding(false);
    }
  }, []);

  const forget = useCallback(async (id: string) => {
    try {
      await api.forget(id);
    } catch {
      /* 本地令牌总会删掉 */
    }
    setDevices(await api.listDevices());
  }, []);

  return { devices, addManual, adding, manualError, forget };
}
