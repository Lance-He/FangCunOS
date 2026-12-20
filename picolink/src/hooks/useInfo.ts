import { useCallback, useEffect, useState } from "react";
import { api, errText } from "../api/picolink";
import type { DeviceInfo } from "../api/types";

/** 设备信息，每 5 秒刷新 */
export function useInfo(initial: DeviceInfo | null, intervalMs = 5000) {
  const [info, setInfo] = useState<DeviceInfo | null>(initial);
  const [error, setError] = useState<string | null>(null);

  const refresh = useCallback(async () => {
    try {
      setInfo(await api.info());
      setError(null);
    } catch (e) {
      setError(errText(e));
    }
  }, []);

  useEffect(() => {
    const t = setInterval(refresh, intervalMs);
    return () => clearInterval(t);
  }, [refresh, intervalMs]);

  return { info, error, refresh };
}
