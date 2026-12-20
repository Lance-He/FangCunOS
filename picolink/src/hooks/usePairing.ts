import { useCallback, useEffect, useState } from "react";
import { api, errCode, errText } from "../api/picolink";

type Phase = "idle" | "requesting" | "waiting_code" | "confirming" | "done";

/** 配对流程：发起 → 设备显示 6 位码 → 输入 → 拿到令牌 */
export function usePairing(deviceId: string) {
  const [phase, setPhase] = useState<Phase>("idle");
  const [pairId, setPairId] = useState<string | null>(null);
  const [deadline, setDeadline] = useState<number>(0);
  const [now, setNow] = useState(Date.now());
  const [error, setError] = useState<string | null>(null);
  const [hostName, setHostName] = useState("");

  useEffect(() => {
    api.hostName().then(setHostName).catch(() => {});
  }, []);

  useEffect(() => {
    if (phase !== "waiting_code") return;
    const t = setInterval(() => setNow(Date.now()), 500);
    return () => clearInterval(t);
  }, [phase]);

  const start = useCallback(async () => {
    setError(null);
    setPhase("requesting");
    try {
      const r = await api.pairStart(deviceId);
      setPairId(r.pair_id);
      setDeadline(Date.now() + r.expires_in * 1000);
      setNow(Date.now());
      setPhase("waiting_code");
    } catch (e) {
      setError(errText(e));
      setPhase("idle");
    }
  }, [deviceId]);

  const confirm = useCallback(
    async (code: string) => {
      if (!pairId) return false;
      setError(null);
      setPhase("confirming");
      try {
        await api.pairFinish(deviceId, pairId, code);
        setPhase("done");
        return true;
      } catch (e) {
        const c = errCode(e);
        if (c === "declined") {
          setError("配对码不对，请看设备屏幕再输一次（连错 3 次需要重新发起）");
          setPhase("waiting_code");
        } else {
          setError(c === "expired" ? "这次配对已失效（超时、在设备上取消或错满 3 次），请重新发起" : errText(e));
          setPairId(null);
          setPhase("idle");
        }
        return false;
      }
    },
    [deviceId, pairId],
  );

  const secondsLeft = Math.max(0, Math.round((deadline - now) / 1000));
  return { phase, error, start, confirm, secondsLeft, hostName };
}
