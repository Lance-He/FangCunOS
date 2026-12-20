import { useEffect, useRef, useState } from "react";
import type { DeviceEntry } from "../api/types";
import { usePairing } from "../hooks/usePairing";
import { Icon } from "./ui/Icon";
import { Banner } from "./ui/Pixel";

interface Props {
  device: DeviceEntry;
  notice: string | null;
  onPaired: () => void;
  onBack: () => void;
  /** 是否在等输入配对码（机身屏幕区据此换提示） */
  onWaiting?: (waiting: boolean) => void;
}

/** 配对页：6 个大方格，每格一个数字，像墨水屏键盘 */
export function PairPage({ device, notice, onPaired, onBack, onWaiting }: Props) {
  const pair = usePairing(device.device_id);
  const [code, setCode] = useState("");
  const input = useRef<HTMLInputElement | null>(null);
  const waiting = pair.phase === "waiting_code" || pair.phase === "confirming";
  useEffect(() => onWaiting?.(waiting), [waiting, onWaiting]);

  const submit = async (c: string) => {
    if (c.length !== 6 || pair.phase === "confirming") return;
    if (await pair.confirm(c)) onPaired();
    else setCode("");
  };

  const press = (k: string) => {
    if (pair.phase === "confirming") return;
    if (k === "del") setCode((c) => c.slice(0, -1));
    else if (k === "ok") submit(code);
    else if (code.length < 6) setCode(code + k);
    input.current?.focus();
  };

  return (
    <div className="page pair-page">
      <div className="page-head">
        <button className="btn" onClick={onBack}>
          <Icon name="back" />
          返回
        </button>
        <h2 className="grow">配对 {device.name}</h2>
      </div>

      {notice && <Banner kind="error">{notice}</Banner>}

      <div className="card pair-card">
        {!waiting ? (
          <>
            <div className="pair-steps">
              <div className="pair-step">
                <span className="step-no">1</span>
                设备回到桌面并解锁
              </div>
              <div className="pair-step">
                <span className="step-no">2</span>
                点“开始配对”
              </div>
              <div className="pair-step">
                <span className="step-no">3</span>
                输入设备屏幕上的 6 位码
              </div>
            </div>
            <p className="mono muted">
              {device.host}:{device.port} · FangCunOS {device.os_version}
            </p>
            <p>
              这台电脑会以“<span className="mono">{pair.hostName || "…"}</span>”的名字出现在设备上。
            </p>
            <div className="row">
              <button className="btn btn-primary" onClick={pair.start} disabled={pair.phase === "requesting"}>
                <Icon name="pc" />
                {pair.phase === "requesting" ? "正在请求…" : "开始配对"}
              </button>
            </div>
          </>
        ) : (
          <>
            <p>
              请输入设备屏幕上的 6 位配对码。剩余 <span className="mono">{pair.secondsLeft}</span> 秒。
            </p>
            <label className="code-boxes" onClick={() => input.current?.focus()}>
              {Array.from({ length: 6 }, (_, i) => (
                <span key={i} className={`code-cell ${i === code.length && pair.phase !== "confirming" ? "is-cursor" : ""} ${code[i] ? "is-filled" : ""}`}>
                  {code[i] ?? ""}
                </span>
              ))}
              <input
                ref={input}
                className="code-hidden"
                autoFocus
                inputMode="numeric"
                autoComplete="off"
                maxLength={6}
                value={code}
                aria-label="6 位配对码"
                onChange={(e) => setCode(e.target.value.replace(/\D/g, "").slice(0, 6))}
                onKeyDown={(e) => e.key === "Enter" && submit(code)}
              />
            </label>
            <div className="keypad">
              {["1", "2", "3", "4", "5", "6", "7", "8", "9", "del", "0", "ok"].map((k) => (
                <button
                  key={k}
                  className={`btn keypad-key ${k === "ok" ? "btn-primary" : ""}`}
                  disabled={pair.phase === "confirming" || (k === "ok" && code.length !== 6)}
                  onClick={() => press(k)}
                >
                  {k === "del" ? <Icon name="back" /> : k === "ok" ? <Icon name="ok" /> : k}
                </button>
              ))}
            </div>
            <div className="row">
              <span className="grow muted">{pair.phase === "confirming" ? "确认中…" : "也可以直接用键盘输入，回车确认"}</span>
              <button className="btn" type="button" onClick={onBack}>
                取消
              </button>
            </div>
          </>
        )}
        {pair.error && <Banner kind="error">{pair.error}</Banner>}
      </div>
    </div>
  );
}
